//! RAMBlockCache 原生桥接插件 —— 路径 B（Node 直接 DeviceIoControl）。
//!
//! 契约：`bridge/native/README.md`（与 WPF `DriverService.cs` 的 P/Invoke 逐条对齐）：
//!   - 设备路径 `\\.\RAMBlockCache`，GENERIC_READ，share=3，OPEN_EXISTING
//!   - 控制 IOCTL `0x00222000`，单缓冲 8224B（16B 信封 + 8208B union）
//!   - 信封：Type@0 / Size@4=8224 / Status@8 / Reserved@12；载荷在 p+16
//!   - 发送前载荷区必须清零（FIX C8 / 警告-6：堆垃圾会随 IOCTL 送进驱动）
//!   - 应答 Status 读偏移 8（METHOD_BUFFERED 输入输出共用 SystemBuffer，
//!     IOCTL 失败时同样可读）；非 0 即错，语义与 DriverService [P2-14] 一致
//!   - Win32 2/6/21 = 设备对象级失效：作废句柄，下次 rb_open 自动重开（FIX S7-14）
//!
//! 零第三方 Win 绑定依赖：kernel32 直接 extern 声明。

#![allow(non_snake_case)]

use std::ffi::c_void;
use std::sync::Mutex;

use napi::bindgen_prelude::Buffer;
use napi::{Error, Result, Status};
use napi_derive::napi;

const BUF_SIZE: usize = 8224;
const IOCTL_RB_REQUEST: u32 = 0x0022_2000;
const GENERIC_READ: u32 = 0x8000_0000;
const OPEN_EXISTING: u32 = 3;
/// [P0-4 2026-11-20] 句柄必须带这个标志，下面的 OVERLAPPED + 有界等待才成立。
/// 不带它的句柄上，`DeviceIoControl` 收到 `lpOverlapped` 也按同步调用处理：
/// 立即阻塞到完成再返回，事件永不置位 ⇒ `ERROR_IO_PENDING` 永不出现 ⇒
/// 整段 3s 超时/取消逻辑一次都执行不到（旧版的死代码就是这个原因）。
const FILE_FLAG_OVERLAPPED: u32 = 0x4000_0000;

/// 0 = 未打开（句柄值不可能是 0；INVALID_HANDLE_VALUE = -1 作为 usize 是巨大值）
static HANDLE: Mutex<usize> = Mutex::new(0);

/// 取 HANDLE 锁，**容错中毒**。
///
/// [P0-4 附带 2026-11-20] 旧实现六处全是 `.lock().unwrap()`：只要有一个线程在持锁
/// 期间 panic（超时取消、napi 类型转换、索引越界都可能），互斥量就**永久中毒**——
/// 此后每一次取锁都 panic，插件所有导出函数一起失效（桥接侧表现为"设备永远打不开"，
/// 只能重启 Node 进程恢复）。
/// 本互斥量保护的是**单个 usize**（一个句柄值），没有任何跨字段不变量，
/// 中毒状态下的数据依然可用：最坏情况是句柄已被先前失败的调用作废，
/// 下一次 rb_open 会重开。故用 `into_inner()` 复活，而不是让进程级联崩溃。
fn handle_lock() -> std::sync::MutexGuard<'static, usize> {
    HANDLE.lock().unwrap_or_else(|poisoned| poisoned.into_inner())
}

#[link(name = "kernel32")]
extern "system" {
    fn CreateFileW(
        lpName: *const u16,
        dwDesiredAccess: u32,
        dwShareMode: u32,
        lpSecurityAttributes: *const c_void,
        dwCreationDisposition: u32,
        dwFlagsAndAttributes: u32,
        hTemplateFile: *const c_void,
    ) -> *mut c_void;
    fn DeviceIoControl(
        hDevice: *mut c_void,
        dwIoControlCode: u32,
        lpInBuffer: *mut c_void,
        nInBufferSize: u32,
        lpOutBuffer: *mut c_void,
        nOutBufferSize: u32,
        lpBytesReturned: *mut u32,
        lpOverlapped: *mut c_void,
    ) -> i32;
    fn CloseHandle(hObject: *mut c_void) -> i32;
    fn GetLastError() -> u32;
    // —— P1-6 超时支持（2026-10-31）：OVERLAPPED 等待 + 超时取消 ——
    fn CreateEventW(
        lpEventAttributes: *const c_void,
        bManualReset: i32,
        bInitialState: i32,
        lpName: *const u16,
    ) -> *mut c_void;
    fn WaitForSingleObject(hHandle: *mut c_void, dwMilliseconds: u32) -> u32;
    fn CancelIoEx(hFile: *mut c_void, lpOverlapped: *const OVERLAPPED) -> i32;
    fn GetOverlappedResult(
        hFile: *mut c_void,
        lpOverlapped: *const OVERLAPPED,
        lpNumberOfBytesTransferred: *mut u32,
        bWait: i32,
    ) -> i32;
}

/// OVERLAPPED 手工布局（winbase.h）；只用 hEvent 字段
#[repr(C)]
struct OVERLAPPED {
    Internal: usize,
    InternalHigh: usize,
    Offset: u32,
    OffsetHigh: u32,
    hEvent: *mut c_void,
}

const ERROR_IO_PENDING: u32 = 997;
const WAIT_OBJECT_0: u32 = 0;
const WAIT_TIMEOUT: u32 = 0x0000_0102;
/// 控制通道兜底超时：本会话实测 IOCTL P95 ≤ 330ms，3s 为 9 倍余量（P1-6）
const REQUEST_TIMEOUT_MS: u32 = 3000;
// [FEAT-LOGQ 2026-11-05] 日志分页 IOCTL：CTL_CODE(0x22, 0x809, METHOD_BUFFERED, ANY)
//   上下文见 src/ctl/rb_logq.h（512 条环 × 96 字符；旧 GET_LOG 仅 64×48）
const IOCTL_RB_LOGQ: u32 = (0x22u32 << 16) | (0x809u32 << 2);
// [USER-REQ 2026-11-05] 开机行为配置 IOCTL：CTL_CODE(0x22, 0x80A, BUFFERED, ANY)
const IOCTL_RB_BOOTCFG: u32 = (0x22u32 << 16) | (0x80Au32 << 2);
const BOOTCFG_SIZE: usize = 80;
const LOGQ_BATCH: usize = 32;
const LOGQ_REC_SIZE: usize = 224;
const LOGQ_RESP_SIZE: usize = 16 + LOGQ_REC_SIZE * LOGQ_BATCH;   // 7184


fn device_path() -> Vec<u16> {
    "\\\\.\\RAMBlockCache\0".encode_utf16().collect()
}

/// 句柄失效自愈（S7-14 同款）：设备对象级失效时作废句柄，下次 rb_open 重开。
fn invalidate_handle_if_device_gone(win32: u32) {
    if matches!(win32, 2 | 6 | 21) {
        let mut h = handle_lock();
        if *h != 0 {
            unsafe { CloseHandle(*h as *mut c_void) };
            *h = 0;
        }
    }
}

/// 单次控制 IOCTL：OVERLAPPED 提交 + 有界等待 + 超时取消。三个调用点共用一条路径。
///
/// 前置条件：`h` 必须是 **FILE_FLAG_OVERLAPPED** 打开的句柄（`rb_open` 保证）。
/// 之所以要抽成一个函数而不是各写一处：旧实现里只有 `rb_request` 建了
/// OVERLAPPED，`rb_boot_cfg` / `rb_log_page` 把 `lpOverlapped` 传 `null_mut()`。
/// 一旦句柄带上 OVERLAPPED 标志，那两处就变成"异步提交 + 无人等待"的非法用法
/// （缓冲立刻被复用/释放，而内核稍后才回写）。统一到这里之后，
/// 「句柄标志 / 事件 / 等待 / 取消 / 缓冲生命周期」只有一份实现、一份契约。
///
/// 超时契约：`CancelIoEx` 之后 IRP 可能仍未完成，METHOD_BUFFERED 完成时内核
/// 还会回写用户缓冲，所以**绝不能释放 buf**。用 `mem::take` 把所有权摘出来再
/// `forget`，故意泄漏一次（80B / 7184B / 8224B）；病态场景下这点代价可忽略，
/// 而 UAF 是不可接受的。
fn ioctl_bounded(h: usize, code: u32, buf: &mut Vec<u8>, size: usize) -> Result<u32> {
    // 手动复位事件：读完不自动清位，避免"信号被另一次等待消费"的时序歧义
    // （旧版传 0=自动复位，单等待者时碰巧能用；一旦重试/共享就出错）。
    let ev = unsafe { CreateEventW(std::ptr::null(), 1, 0, std::ptr::null()) };
    if ev.is_null() {
        return Err(Error::new(
            Status::GenericFailure,
            format!("CreateEvent 失败：Win32 {}", unsafe { GetLastError() }),
        ));
    }
    let mut ov = OVERLAPPED {
        Internal: 0,
        InternalHigh: 0,
        Offset: 0,
        OffsetHigh: 0,
        hEvent: ev,
    };
    let mut returned: u32 = 0;
    let ok = unsafe {
        DeviceIoControl(
            h as *mut c_void,
            code,
            buf.as_mut_ptr() as *mut c_void,
            size as u32,
            buf.as_mut_ptr() as *mut c_void,
            size as u32,
            &mut returned,
            &mut ov as *mut OVERLAPPED as *mut c_void,
        )
    };
    if ok != 0 {
        // 驱动同步完成（很常见）：事件未被使用，直接回收
        unsafe { CloseHandle(ev) };
        return Ok(returned);
    }
    let submit_err = unsafe { GetLastError() };
    if submit_err != ERROR_IO_PENDING {
        unsafe { CloseHandle(ev) };
        // 同步失败：IRP 没有入队，buf 可安全释放
        invalidate_handle_if_device_gone(submit_err);
        return Err(Error::new(
            Status::GenericFailure,
            format!("DeviceIoControl 0x{code:X} 失败：Win32 {submit_err}"),
        ));
    }
    match unsafe { WaitForSingleObject(ev, REQUEST_TIMEOUT_MS) } {
        WAIT_OBJECT_0 => {
            let mut bytes: u32 = 0;
            let done = unsafe { GetOverlappedResult(h as *mut c_void, &ov, &mut bytes, 0) };
            unsafe { CloseHandle(ev) };
            if done == 0 {
                let w = unsafe { GetLastError() };
                invalidate_handle_if_device_gone(w);
                return Err(Error::new(
                    Status::GenericFailure,
                    format!("GetOverlappedResult 0x{code:X} 失败：Win32 {w}"),
                ));
            }
            Ok(bytes)
        }
        WAIT_TIMEOUT => {
            unsafe { CancelIoEx(h as *mut c_void, &ov) };
            unsafe { CloseHandle(ev) };
            let leaked = std::mem::take(buf);
            std::mem::forget(leaked);
            Err(Error::new(
                Status::GenericFailure,
                format!("控制通道超时：IOCTL 0x{code:X} 超过 {REQUEST_TIMEOUT_MS}ms 无响应，已取消"),
            ))
        }
        _ => {
            let e = unsafe { GetLastError() };
            unsafe { CloseHandle(ev) };
            Err(Error::new(
                Status::GenericFailure,
                format!("WaitForSingleObject 失败：Win32 {e}"),
            ))
        }
    }
}

/// 打开控制设备。已打开时幂等返回（与 DriverService 懒打开一致）。
#[napi]
pub fn rb_open() -> Result<()> {
    let mut h = handle_lock();
    if *h != 0 {
        return Ok(());
    }
    let path = device_path();
    let handle = unsafe {
        CreateFileW(
            path.as_ptr(),
            GENERIC_READ,
            3, // FILE_SHARE_READ | FILE_SHARE_WRITE（与 DriverService 一致）
            std::ptr::null(),
            OPEN_EXISTING,
            FILE_FLAG_OVERLAPPED,   // [P0-4] 缺它则下方超时逻辑全部是死代码
            std::ptr::null(),
        )
    };
    if handle as isize == INVALID_HANDLE_VALUE_ISIZE {
        let w32 = unsafe { GetLastError() };
        return Err(Error::new(
            Status::GenericFailure,
            format!("无法打开 \\\\.\\RAMBlockCache（驱动未加载或未以管理员运行）：Win32 {w32}"),
        ));
    }
    *h = handle as usize;
    Ok(())
}

const INVALID_HANDLE_VALUE_ISIZE: isize = -1;

/// 单请求收发。payload 为 null 时清零整个载荷区（警告-6）；非 null 时按字节拷到 p+16。
/// [USER-REQ 2026-11-05] 读写开机行为策略（独立 IOCTL 0x80A）。
/// buf 为 80 字节 RB_BOOTCFG：Get@0 / AutoAttach@4 / ResumeOnBoot@8 /
/// Reserved@12 / ResumeLetters@16(32 wchar)。返回同尺寸应答缓冲。
#[napi]
pub fn rb_boot_cfg(buf: Buffer) -> Result<Buffer> {
    let h = { *handle_lock() };
    if h == 0 {
        return Err(Error::new(
            Status::GenericFailure,
            "设备未打开：先调用 rb_open()",
        ));
    }
    let mut io = vec![0u8; BOOTCFG_SIZE];
    let n = buf.len().min(BOOTCFG_SIZE);
    io[..n].copy_from_slice(&buf[..n]);
    /* [P0-4] 旧版此处自建 DeviceIoControl 且 lpOverlapped = null_mut()：
     * 句柄带上 OVERLAPPED 标志后这就是"异步提交 + 无人等待"，应答缓冲会被
     * 提前复用。改走统一有界路径（3s 超时 + 超时取消）。 */
    ioctl_bounded(h, IOCTL_RB_BOOTCFG, &mut io, BOOTCFG_SIZE)?;
    Ok(Buffer::from(io))
}

/// [FEAT-LOGQ 2026-11-05] 分页读取驱动日志（独立 IOCTL 0x809，不进 RB_MSG 信封）。
///
/// 解决的问题：旧 GET_LOG 受 8224B 信封限制，只能一次返回 64 条 × 48 字符——
/// 故障复盘时历史 8 秒即被覆盖、61 处文案被截断。本接口按 Seq 游标增量拉取
/// 512 条环内完整文本（96 字符），桥接可据此落盘为持久日志。
///
/// 参数：fromSeq=上次返回的 lastSeq（0=从头）；maxCount<=32。
/// 返回：原始应答缓冲（16B 头 + n×224B 记录），由 JS 侧按 ABI 解析。
#[napi]
pub fn rb_log_page(from_seq: i64, max_count: u32) -> Result<Buffer> {
    let h = { *handle_lock() };
    if h == 0 {
        return Err(Error::new(
            Status::GenericFailure,
            "设备未打开：先调用 rb_open()",
        ));
    }
    let mut buf = vec![0u8; LOGQ_RESP_SIZE];
    // 请求：FromSeq@0(u64) / MaxCount@8(u32) / Reserved@12
    buf[0..8].copy_from_slice(&(from_seq as u64).to_le_bytes());
    let mc = if max_count == 0 || max_count > LOGQ_BATCH as u32 { LOGQ_BATCH as u32 } else { max_count };
    buf[8..12].copy_from_slice(&mc.to_le_bytes());

    /* [P0-4] 同 rb_boot_cfg：不再传 null overlapped，走统一有界路径。
     * 日志拉取每 2s 一次，是这三个调用点里最容易撞上"驱动挂住"的，
     * 有界等待在这里收益最大（旧版会卡死桥接的定时器回调）。 */
    ioctl_bounded(h, IOCTL_RB_LOGQ, &mut buf, LOGQ_RESP_SIZE)?;
    Ok(Buffer::from(buf))
}

/// 单请求收发。payload 为 null 时清零整个载荷区（警告-6）；非 null 时按字节拷到 p+16。
/// 返回完整 8224B 应答缓冲（信封 + 载荷），由调用方按 rb_proto.h 解码。
#[napi]
pub fn rb_request(r#type: u32, payload: Option<Buffer>) -> Result<Buffer> {
    let mt = r#type; // 内联格式化捕获不能写 {type}（关键字）
    let h = { *handle_lock() };
    if h == 0 {
        return Err(Error::new(
            Status::GenericFailure,
            "设备未打开：先调用 rb_open()",
        ));
    }

    let mut buf = vec![0u8; BUF_SIZE];
    buf[0..4].copy_from_slice(&mt.to_le_bytes()); // Type@0
    buf[4..8].copy_from_slice(&(BUF_SIZE as u32).to_le_bytes()); // Size@4
    // Status@8 / Reserved@12 随 vec![] 清零
    if let Some(p) = &payload {
        let n = p.len().min(BUF_SIZE - 16);
        buf[16..16 + n].copy_from_slice(&p[..n]);
    }

    // [P0-4] OVERLAPPED 异步提交 + 有界等待 + 超时取消，统一走 ioctl_bounded。
    // 旧版自带一份同样的逻辑，但句柄没开 FILE_FLAG_OVERLAPPED ⇒ 永远走同步分支，
    // 3s 超时、CancelIoEx、forget 一个都执行不到（"看起来有超时，实际没有"）。
    let outcome = ioctl_bounded(h, IOCTL_RB_REQUEST, &mut buf, BUF_SIZE);

    // [P2-14] 非 0 即错；先看驱动 NTSTATUS（更精确），再看 Win32。
    // 超时路径 buf 已被 ioctl_bounded take（长度变 0），此时没有可信应答可读，
    // 直接返回超时错误——绝不能拿一个可能正被内核回写的缓冲去解 NTSTATUS。
    if buf.len() >= 12 {
        let status = u32::from_le_bytes(buf[8..12].try_into().unwrap());
        if status != 0 {
            return Err(Error::new(
                Status::GenericFailure,
                format!("驱动返回错误 0x{status:08X}（消息 {mt}）"),
            ));
        }
    }
    outcome?;
    Ok(Buffer::from(buf))
}

/// 关闭句柄。进程退出不依赖本调用（内核回收），但供桥接层有序排空。
#[napi]
pub fn rb_close() -> Result<()> {
    let mut h = handle_lock();
    if *h != 0 {
        unsafe { CloseHandle(*h as *mut c_void) };
        *h = 0;
    }
    Ok(())
}
