//! RAMBlockCache V11.0 - Single-Process Native Rust Control & Telemetry Daemon
//! Eliminates Node >= 27.0.0-alpha runtime dependency, keeps 127.0.0.1:5199 compatibility,
//! serves static Web UI assets + real Win32 DeviceIoControl (/rb/rpc & /api/*) + Game/Memory Yield policy.

use std::env;
use std::fs;
use std::io::{Read, Write};
use std::net::{TcpListener, TcpStream};
use std::path::{Component, Path, PathBuf};
use std::sync::atomic::{AtomicBool, AtomicUsize, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

mod log_archive;
mod boot_policy;
mod feature_request;
mod process_exclusions;
mod v12;
mod workers;

const RB_MSG_SIZE: usize = 8224;
const RB_MSG_HEADER_SIZE: usize = 16;
const RB_CONFIG_SIZE: usize = 156;
// RB_CONFIG_APPLIED_REPLY in src/ctl/rb_proto.h.
const RB_CONFIG_APPLIED_REPLY: u32 = 0x52424341;
const IOCTL_RB_REQUEST: u32 = (0x00000022u32 << 16) | (0x800u32 << 2);
static FEATURE_UPDATE: Mutex<()> = Mutex::new(());
const IOCTL_RB_BOOTCFG: u32 = (0x00000022u32 << 16) | (0x80Au32 << 2);
const RB_BOOTCFG_SIZE: usize = 80;
const RB2_IOCTL_STATS: u32 = (0x00000022u32 << 16) | (0x901u32 << 2);
const RB2_IOCTL_REFRESH: u32 = (0x00000022u32 << 16) | (0x902u32 << 2);
const RB_STATS2_SIZE: usize = 128;

const RB_MSG_GET_STATS: u32 = 1;
const RB_MSG_SET_CONFIG: u32 = 2;
const RB_MSG_FLUSH: u32 = 3;
const RB_MSG_GET_CONFIG: u32 = 4;
const RB_MSG_EXIT_SAFE_MODE: u32 = 5;
const RB_MSG_SET_VOLUME: u32 = 6;
const RB_MSG_GET_VOLUMES: u32 = 7;
const RB_MSG_ATTACH_VOLUME: u32 = 8;
const RB_MSG_GET_LOG: u32 = 9;
const RB_MSG_GET_VERSION: u32 = 10;
const RB_MSG_PANIC: u32 = 11;
const RB_MSG_PANIC_CLEAR: u32 = 12;
const RB_MSG_INVALIDATE_RANGE: u32 = 13;
const RB_MSG_GET_EVENTS: u32 = 14;

#[derive(Debug, Clone)]
pub struct RuntimeConfig {
    pub yield_threshold_mb: u64,
    pub game_mode_auto_yield: bool,
    pub glass_quality_tier: String,
    pub translucency: f32,
}

impl Default for RuntimeConfig {
    fn default() -> Self {
        Self {
            yield_threshold_mb: 2048,
            game_mode_auto_yield: true,
            glass_quality_tier: "standard".to_string(),
            translucency: 0.35,
        }
    }
}

#[derive(Debug, Clone, Copy)]
pub struct PolicyState {
    pub game_mode_active: bool,
    pub available_ram_mb: u64,
    pub total_ram_mb: u64,
    pub yield_threshold_mb: u64,
    pub driver_connected: bool,
}

#[derive(Debug)]
enum IoctlError {
    DriverAbsent(u32),
    AccessDenied(u32),
    Failed(u32, String),
}

struct RbIoctlReply {
    status: i32,
    buffer: Vec<u8>,
    returned: usize,
}

#[cfg(windows)]
mod win32 {
    use core::ffi::c_void;

    pub type HANDLE = *mut c_void;
    pub const INVALID_HANDLE_VALUE: HANDLE = -1isize as HANDLE;
    pub const GENERIC_READ: u32 = 0x80000000;
    pub const GENERIC_WRITE: u32 = 0x40000000;
    pub const FILE_SHARE_READ: u32 = 0x00000001;
    pub const FILE_SHARE_WRITE: u32 = 0x00000002;
    pub const OPEN_EXISTING: u32 = 3;
    pub const FILE_ATTRIBUTE_NORMAL: u32 = 0x00000080;
    pub const ERROR_FILE_NOT_FOUND: u32 = 2;
    pub const ERROR_PATH_NOT_FOUND: u32 = 3;
    pub const ERROR_ACCESS_DENIED: u32 = 5;
    pub const QUNS_BUSY: i32 = 2;
    pub const QUNS_RUNNING_D3D_FULL_SCREEN: i32 = 3;

    #[repr(C)]
    pub struct MEMORYSTATUSEX {
        pub dw_length: u32,
        pub dw_memory_load: u32,
        pub ull_total_phys: u64,
        pub ull_avail_phys: u64,
        pub ull_total_page_file: u64,
        pub ull_avail_page_file: u64,
        pub ull_total_virtual: u64,
        pub ull_avail_virtual: u64,
        pub ull_avail_extended_virtual: u64,
    }

    #[link(name = "kernel32")]
    extern "system" {
        pub fn GlobalMemoryStatusEx(lpBuffer: *mut MEMORYSTATUSEX) -> i32;
        pub fn CreateFileW(
            lpFileName: *const u16,
            dwDesiredAccess: u32,
            dwShareMode: u32,
            lpSecurityAttributes: *const c_void,
            dwCreationDisposition: u32,
            dwFlagsAndAttributes: u32,
            hTemplateFile: HANDLE,
        ) -> HANDLE;
        pub fn DeviceIoControl(
            hDevice: HANDLE,
            dwIoControlCode: u32,
            lpInBuffer: *const c_void,
            nInBufferSize: u32,
            lpOutBuffer: *mut c_void,
            nOutBufferSize: u32,
            lpBytesReturned: *mut u32,
            lpOverlapped: *mut c_void,
        ) -> i32;
        pub fn CloseHandle(hObject: HANDLE) -> i32;
        pub fn GetLastError() -> u32;
    }

    pub type HKEY = *mut c_void;
    pub const HKEY_LOCAL_MACHINE: HKEY = 0x80000002u32 as i32 as isize as HKEY;
    pub const KEY_READ: u32 = 0x20019;
    pub const KEY_SET_VALUE: u32 = 0x0002;
    pub const REG_DWORD: u32 = 4;
    pub const REG_MULTI_SZ: u32 = 7;

    #[link(name = "shell32")]
    extern "system" {
        pub fn SHQueryUserNotificationState(pquns: *mut i32) -> i32;
    }

    #[link(name = "advapi32")]
    extern "system" {
        pub fn RegOpenKeyExW(
            hKey: HKEY,
            lpSubKey: *const u16,
            ulOptions: u32,
            samDesired: u32,
            phkResult: *mut HKEY,
        ) -> i32;
        pub fn RegCreateKeyExW(
            hKey: HKEY,
            lpSubKey: *const u16,
            Reserved: u32,
            lpClass: *const u16,
            dwOptions: u32,
            samDesired: u32,
            lpSecurityAttributes: *const c_void,
            phkResult: *mut HKEY,
            lpdwDisposition: *mut u32,
        ) -> i32;
        pub fn RegQueryValueExW(
            hKey: HKEY,
            lpValueName: *const u16,
            lpReserved: *const u32,
            lpType: *mut u32,
            lpData: *mut u8,
            lpcbData: *mut u32,
        ) -> i32;
        pub fn RegSetValueExW(
            hKey: HKEY,
            lpValueName: *const u16,
            Reserved: u32,
            dwType: u32,
            lpData: *const u8,
            cbData: u32,
        ) -> i32;
        pub fn RegDeleteValueW(hKey: HKEY, lpValueName: *const u16) -> i32;
        pub fn RegCloseKey(hKey: HKEY) -> i32;
    }
}

fn query_memory_mb() -> (u64, u64) {
    #[cfg(windows)]
    unsafe {
        let mut mem: win32::MEMORYSTATUSEX = std::mem::zeroed();
        mem.dw_length = std::mem::size_of::<win32::MEMORYSTATUSEX>() as u32;
        if win32::GlobalMemoryStatusEx(&mut mem) != 0 {
            return (
                mem.ull_avail_phys / (1024 * 1024),
                mem.ull_total_phys / (1024 * 1024),
            );
        }
    }
    (0, 0)
}

fn is_fullscreen_game_active() -> bool {
    #[cfg(windows)]
    unsafe {
        let mut state: i32 = 0;
        if win32::SHQueryUserNotificationState(&mut state) == 0 {
            return state == win32::QUNS_RUNNING_D3D_FULL_SCREEN || state == win32::QUNS_BUSY;
        }
    }
    false
}

fn open_rb_device() -> Result<win32::HANDLE, IoctlError> {
    #[cfg(windows)]
    unsafe {
        let device_path: Vec<u16> = "\\\\.\\RAMBlockCache\0".encode_utf16().collect();
        let handle = win32::CreateFileW(
            device_path.as_ptr(),
            win32::GENERIC_READ | win32::GENERIC_WRITE,
            win32::FILE_SHARE_READ | win32::FILE_SHARE_WRITE,
            std::ptr::null(),
            win32::OPEN_EXISTING,
            win32::FILE_ATTRIBUTE_NORMAL,
            std::ptr::null_mut(),
        );
        if handle == win32::INVALID_HANDLE_VALUE || handle.is_null() {
            let err = win32::GetLastError();
            if err == win32::ERROR_ACCESS_DENIED {
                return Err(IoctlError::AccessDenied(err));
            }
            if err == win32::ERROR_FILE_NOT_FOUND || err == win32::ERROR_PATH_NOT_FOUND {
                return Err(IoctlError::DriverAbsent(err));
            }
            return Err(IoctlError::Failed(
                err,
                format!("CreateFileW(\\\\.\\RAMBlockCache) failed with Win32={}", err),
            ));
        }
        Ok(handle)
    }
    #[cfg(not(windows))]
    {
        Err(IoctlError::DriverAbsent(2))
    }
}

#[cfg(not(windows))]
mod win32 {
    pub type HANDLE = *mut core::ffi::c_void;
}

fn send_rb_ioctl(method: u32, payload_init: &[u8]) -> Result<RbIoctlReply, IoctlError> {
    #[cfg(windows)]
    unsafe {
        let handle = open_rb_device()?;
        let mut buf = vec![0u8; RB_MSG_SIZE];
        buf[0..4].copy_from_slice(&method.to_le_bytes());
        buf[4..8].copy_from_slice(&(RB_MSG_SIZE as u32).to_le_bytes());
        let copy_len = payload_init.len().min(RB_MSG_SIZE - RB_MSG_HEADER_SIZE);
        if copy_len > 0 {
            buf[RB_MSG_HEADER_SIZE..RB_MSG_HEADER_SIZE + copy_len]
                .copy_from_slice(&payload_init[..copy_len]);
        }

        let mut returned: u32 = 0;
        let ok = win32::DeviceIoControl(
            handle,
            IOCTL_RB_REQUEST,
            buf.as_ptr() as *const _,
            RB_MSG_SIZE as u32,
            buf.as_mut_ptr() as *mut _,
            RB_MSG_SIZE as u32,
            &mut returned,
            std::ptr::null_mut(),
        );
        let err = if ok == 0 { win32::GetLastError() } else { 0 };
        win32::CloseHandle(handle);

        if ok == 0 {
            return Err(IoctlError::Failed(
                err,
                format!("DeviceIoControl(method={}) failed with Win32={}", method, err),
            ));
        }
        let status = i32::from_le_bytes([buf[8], buf[9], buf[10], buf[11]]);
        Ok(RbIoctlReply { status, buffer: buf, returned: returned as usize })
    }

    #[cfg(not(windows))]
    {
        let _ = (method, payload_init);
        Err(IoctlError::DriverAbsent(2))
    }
}

fn send_raw_ioctl(ioctl_code: u32, in_out: &mut [u8]) -> Result<u32, IoctlError> {
    #[cfg(windows)]
    unsafe {
        let handle = open_rb_device()?;
        let mut returned: u32 = 0;
        let ok = win32::DeviceIoControl(
            handle,
            ioctl_code,
            in_out.as_ptr() as *const _,
            in_out.len() as u32,
            in_out.as_mut_ptr() as *mut _,
            in_out.len() as u32,
            &mut returned,
            std::ptr::null_mut(),
        );
        let err = if ok == 0 { win32::GetLastError() } else { 0 };
        win32::CloseHandle(handle);
        if ok == 0 {
            return Err(IoctlError::Failed(
                err,
                format!("DeviceIoControl(0x{:x}) failed Win32={}", ioctl_code, err),
            ));
        }
        Ok(returned)
    }
    #[cfg(not(windows))]
    {
        let _ = (ioctl_code, in_out);
        Err(IoctlError::DriverAbsent(2))
    }
}


fn reg_features_subkey() -> Vec<u16> {
    "SYSTEM\\CurrentControlSet\\Services\\RAMBlockCache\\Features\0"
        .encode_utf16()
        .collect()
}

fn reg_get_dword(name: &str, default: u32) -> u32 {
    reg_read_dword(name, default).unwrap_or(default)
}

fn reg_read_dword(name: &str, default: u32) -> Option<u32> {
    #[cfg(windows)]
    unsafe {
        let sub = reg_features_subkey();
        let val_name: Vec<u16> = name.encode_utf16().chain(std::iter::once(0)).collect();
        let mut hkey: win32::HKEY = std::ptr::null_mut();
        if win32::RegOpenKeyExW(win32::HKEY_LOCAL_MACHINE, sub.as_ptr(), 0, win32::KEY_READ, &mut hkey) != 0 {
            return None;
        }
        let mut ty: u32 = 0;
        let mut data: u32 = default;
        let mut sz: u32 = 4;
        let rc = win32::RegQueryValueExW(
            hkey,
            val_name.as_ptr(),
            std::ptr::null(),
            &mut ty,
            &mut data as *mut u32 as *mut u8,
            &mut sz,
        );
        win32::RegCloseKey(hkey);
        if rc == 2 { return Some(default); }
        if rc == 0 && ty == win32::REG_DWORD && sz == 4 {
            return Some(data);
        }
    }
    #[cfg(not(windows))]
    let _ = name;
    None
}

fn reg_set_dword(name: &str, val: u32) -> Result<(), String> {
    reg_write(name, 4, &val.to_le_bytes())
}

fn reg_write(name: &str, ty: u32, data: &[u8]) -> Result<(), String> {
    #[cfg(windows)]
    unsafe {
        let sub = reg_features_subkey();
        let val_name: Vec<u16> = name.encode_utf16().chain(std::iter::once(0)).collect();
        let mut hkey: win32::HKEY = std::ptr::null_mut();
        let rc = win32::RegCreateKeyExW(
            win32::HKEY_LOCAL_MACHINE,
            sub.as_ptr(),
            0,
            std::ptr::null(),
            0,
            win32::KEY_READ | win32::KEY_SET_VALUE,
            std::ptr::null(),
            &mut hkey,
            std::ptr::null_mut(),
        );
        if rc != 0 {
            return Err(format!("RegCreateKeyExW failed: {}", rc));
        }
        let rc2 = win32::RegSetValueExW(
            hkey,
            val_name.as_ptr(),
            0,
            ty,
            data.as_ptr(),
            data.len() as u32,
        );
        win32::RegCloseKey(hkey);
        if rc2 != 0 {
            return Err(format!("RegSetValueExW({}) failed: {}", name, rc2));
        }
        return Ok(());
    }
    #[cfg(not(windows))]
    {
        let _ = (name, ty, data);
        Err("unsupported platform".to_string())
    }
}

fn reg_delete_value(name: &str) -> Result<(), String> {
    #[cfg(windows)]
    unsafe {
        let sub = reg_features_subkey();
        let val_name: Vec<u16> = name.encode_utf16().chain(std::iter::once(0)).collect();
        let mut hkey: win32::HKEY = std::ptr::null_mut();
        let rc = win32::RegOpenKeyExW(win32::HKEY_LOCAL_MACHINE, sub.as_ptr(), 0, win32::KEY_SET_VALUE, &mut hkey);
        if rc != 0 { return Err(format!("RegOpenKeyExW failed: {rc}")); }
        let rc = win32::RegDeleteValueW(hkey, val_name.as_ptr());
        win32::RegCloseKey(hkey);
        if rc == 0 || rc == 2 { return Ok(()); }
        return Err(format!("RegDeleteValueW({name}) failed: {rc}"));
    }
    #[cfg(not(windows))]
    { let _ = name; Err("unsupported platform".into()) }
}

fn reg_get_multi_sz(name: &str) -> Result<Vec<String>, String> {
    #[cfg(windows)]
    unsafe {
        let sub = reg_features_subkey();
        let value: Vec<u16> = name.encode_utf16().chain([0]).collect();
        let mut key = std::ptr::null_mut();
        let rc = win32::RegOpenKeyExW(win32::HKEY_LOCAL_MACHINE, sub.as_ptr(), 0, win32::KEY_READ, &mut key);
        if rc != 0 { return Err(format!("无法打开特性配置 ({rc})")); }
        let mut buf = vec![0u16; 8192];
        let mut size = (buf.len() * 2) as u32;
        let mut ty = 0;
        let rc = win32::RegQueryValueExW(key, value.as_ptr(), std::ptr::null(), &mut ty,
                                         buf.as_mut_ptr().cast(), &mut size);
        win32::RegCloseKey(key);
        if rc == 2 { return Ok(Vec::new()); } // ERROR_FILE_NOT_FOUND
        if rc != 0 || ty != win32::REG_MULTI_SZ || size % 2 != 0 {
            return Err(format!("无法读取进程排除名单 ({rc})"));
        }
        buf.truncate(size as usize / 2);
        if buf == [0] || buf == [0, 0] { return Ok(Vec::new()); }
        let invalid = "进程排除名单格式无效";
        let entries = buf.strip_suffix(&[0, 0]).ok_or(invalid)?;
        entries.split(|&x| x == 0).map(|part| {
            if part.is_empty() { return Err(invalid.to_string()); }
            String::from_utf16(part).map_err(|_| invalid.to_string())
        }).collect()
    }
    #[cfg(not(windows))]
    {
        let _ = name;
        Err("unsupported platform".to_string())
    }
}

fn l2_state_name(s: u32) -> &'static str {
    match s {
        0 => "off",
        1 => "opened",
        2 => "refused-multivol",
        3 => "refused-blocksize",
        4 => "refused-config",
        _ => "unknown",
    }
}

fn resolve_logs_dir() -> PathBuf {
    if let Ok(pd) = env::var("ProgramData") {
        let p = PathBuf::from(pd).join("RAMBlockCache").join("logs");
        if p.is_dir() {
            return p;
        }
        return p;
    }
    PathBuf::from("logs")
}

fn find_rbfeatctl_exe() -> Option<PathBuf> {
    if let Ok(exe) = env::current_exe() {
        if let Some(dir) = exe.parent() {
            let sibling = dir.join("rbfeatctl.exe");
            if sibling.is_file() {
                return Some(sibling);
            }
            let dev = dir.join("..").join("..").join("..").join("ctl").join("rbfeatctl.exe");
            if dev.is_file() {
                return Some(dev);
            }
        }
    }
    let rel = PathBuf::from("src").join("ctl").join("rbfeatctl.exe");
    if rel.is_file() {
        return Some(rel);
    }
    None
}

fn run_rbfeatctl(args: &[&str]) -> (i32, String) {
    let Some(exe) = find_rbfeatctl_exe() else {
        return (-1, "rbfeatctl.exe not found".to_string());
    };
    match std::process::Command::new(exe).args(args).output() {
        Ok(out) => {
            let code = out.status.code().unwrap_or(-1);
            let mut text = String::from_utf8_lossy(&out.stdout).into_owned();
            if !out.stderr.is_empty() {
                text.push_str(&String::from_utf8_lossy(&out.stderr));
            }
            (code, text)
        }
        Err(e) => (-1, format!("spawn rbfeatctl.exe failed: {}", e)),
    }
}

fn send_ioctl_err(stream: TcpStream, e: IoctlError) {
    match e {
        IoctlError::AccessDenied(w) => {
            let resp = format!(r#"{{"ok":false,"status":-1,"win32":{},"message":"权限不足，需要管理员权限"}}"#, w);
            send_response(stream, "403 Forbidden", "application/json; charset=utf-8", resp.as_bytes());
        }
        IoctlError::DriverAbsent(w) => {
            let resp = format!(r#"{{"ok":false,"status":-1,"win32":{},"message":"驱动未加载或桥接未以管理员运行"}}"#, w);
            send_response(stream, "503 Service Unavailable", "application/json; charset=utf-8", resp.as_bytes());
        }
        IoctlError::Failed(w, msg) => {
            let resp = format!(r#"{{"ok":false,"status":-1,"win32":{},"message":"{}"}}"#, w, json_escape(&msg));
            send_response(stream, "500 Internal Server Error", "application/json; charset=utf-8", resp.as_bytes());
        }
    }
}

fn probe_kernel_driver() -> bool {
    send_rb_ioctl(RB_MSG_GET_VERSION, &[]).is_ok()
}

#[inline]
fn read_u32(b: &[u8], off: usize) -> u32 {
    if off + 4 > b.len() {
        return 0;
    }
    u32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}

#[inline]
fn read_i32(b: &[u8], off: usize) -> i32 {
    if off + 4 > b.len() {
        return 0;
    }
    i32::from_le_bytes([b[off], b[off + 1], b[off + 2], b[off + 3]])
}

#[inline]
fn read_u64(b: &[u8], off: usize) -> u64 {
    if off + 8 > b.len() {
        return 0;
    }
    u64::from_le_bytes([
        b[off],
        b[off + 1],
        b[off + 2],
        b[off + 3],
        b[off + 4],
        b[off + 5],
        b[off + 6],
        b[off + 7],
    ])
}

fn read_utf16_z(b: &[u8], off: usize, max_wchars: usize) -> String {
    let mut units = Vec::with_capacity(max_wchars);
    for i in 0..max_wchars {
        let p = off + i * 2;
        if p + 2 > b.len() {
            break;
        }
        let u = u16::from_le_bytes([b[p], b[p + 1]]);
        if u == 0 {
            break;
        }
        units.push(u);
    }
    String::from_utf16_lossy(&units)
}

fn json_escape(s: &str) -> String {
    let mut out = String::with_capacity(s.len() + 4);
    for ch in s.chars() {
        match ch {
            '"' => out.push_str("\\\""),
            '\\' => out.push_str("\\\\"),
            '\n' => out.push_str("\\n"),
            '\r' => out.push_str("\\r"),
            '\t' => out.push_str("\\t"),
            c if (c as u32) < 0x20 => out.push(' '),
            c => out.push(c),
        }
    }
    out
}

fn extract_json_u64(json: &str, key: &str) -> Option<u64> {
    let pat = format!("\"{}\"", key);
    let idx = json.find(&pat)?;
    let rest = &json[idx + pat.len()..];
    let colon = rest.find(':')?;
    let val_str = rest[colon + 1..].trim_start();
    let end = val_str
        .find(|c: char| !c.is_ascii_digit())
        .unwrap_or(val_str.len());
    if end == 0 {
        return None;
    }
    val_str[..end].parse::<u64>().ok()
}

fn extract_json_str<'a>(json: &'a str, key: &str) -> Option<&'a str> {
    let pat = format!("\"{}\"", key);
    let idx = json.find(&pat)?;
    let rest = &json[idx + pat.len()..];
    let colon = rest.find(':')?;
    let after = rest[colon + 1..].trim_start();
    if !after.starts_with('"') {
        return None;
    }
    let inner = &after[1..];
    let end = inner.find('"')?;
    Some(&inner[..end])
}

fn decode_version_json(data: &[u8]) -> String {
    let proto = read_u32(data, 0);
    let major = read_u32(data, 4);
    let minor = read_u32(data, 8);
    let build = read_u32(data, 12);
    let is_blk = read_u32(data, 16);
    let rsvd = read_u32(data, 20);
    let flags = read_u64(data, 24);
    let name = json_escape(&read_utf16_z(data, 32, 16));
    let test_signed = read_u32(data, 64);
    let rsvd2 = read_u32(data, 68);
    let signer = json_escape(&read_utf16_z(data, 72, 32));
    format!(
        r#"{{"ProtocolVersion":{},"Major":{},"Minor":{},"Build":{},"IsBlockFilter":{},"Reserved":{},"DriverFlags":{},"Name":"{}","TestSigned":{},"Reserved2":{},"Signer":"{}"}}"#,
        proto, major, minor, build, is_blk, rsvd, flags, name, test_signed, rsvd2, signer
    )
}

// Only decode returned bytes. The allocation is sized for every RPC and its
// zeroed tail is not evidence that the driver provided a statistics sample.
fn stats_reply_json(reply: &RbIoctlReply) -> Option<String> {
    let received = reply.buffer.get(..reply.returned)?;
    let data = received.get(RB_MSG_HEADER_SIZE..)?;
    if reply.status != 0 || read_u32(received, 0) != RB_MSG_GET_STATS
        || read_u32(received, 4) as usize != RB_MSG_SIZE
        // Failsafe, B-12 and U1 predate geometry. Older bridges also
        // accept the four complete u32 prefixes of the geometry extension.
        || !(matches!(data.len(), 1248 | 1256 | 1280 | 1284 | 1288 | 1292 | 1296)
             || (data.len() >= 1304 && data.len() % 8 == 0)) {
        return None;
    }
    Some(decode_stats_json(data))
}

#[cfg(test)]
mod stats_reply_tests {
    use super::*;

    #[test]
    fn rejects_partial_statistics_and_never_reads_unreturned_geometry() {
        let mut reply = RbIoctlReply { status: 0, buffer: vec![0; RB_MSG_SIZE], returned: 0 };
        reply.buffer[..4].copy_from_slice(&RB_MSG_GET_STATS.to_le_bytes());
        reply.buffer[4..8].copy_from_slice(&(RB_MSG_SIZE as u32).to_le_bytes());
        let geometry = RB_MSG_HEADER_SIZE + 1280;
        reply.buffer[geometry..geometry+4].copy_from_slice(&65536u32.to_le_bytes());
        for bad in [0, 15, 16, geometry-33, geometry-25, geometry-1, geometry+1,
                    geometry+23, geometry+25, RB_MSG_SIZE+1] {
            reply.returned = bad;
            assert!(stats_reply_json(&reply).is_none());
        }
        reply.buffer[geometry-24..geometry-20].copy_from_slice(&123u32.to_le_bytes());
        for old in [1248, 1256] {
            reply.returned = RB_MSG_HEADER_SIZE + old;
            let json = stats_reply_json(&reply).unwrap();
            assert!(json.contains(r#""CacheReadLatP50Us":0,"#));
            assert!(json.contains(r#""EngineBlockSize":0,"#));
        }
        for extra in [0, 4, 8, 12, 16, 24, 32] {
            reply.returned = geometry + extra;
            let json = stats_reply_json(&reply).unwrap();
            assert!(json.contains(if extra == 0 { r#""EngineBlockSize":0,"# } else { r#""EngineBlockSize":65536,"# }));
            assert!(json.contains(r#""BridgeClockId":""#));
            assert!(json.contains(r#""BridgeSampleUs":"#));
        }
        reply.status = -1;
        assert!(stats_reply_json(&reply).is_none());
        reply.status = 0;
        reply.buffer[0] = 0;
        assert!(stats_reply_json(&reply).is_none());
    }
}

fn decode_stats_json(data: &[u8]) -> String {
    // Add metadata only to the JSON view. A new daemon starts a new clock.
    static CLOCK: std::sync::OnceLock<(Instant, u128)> = std::sync::OnceLock::new();
    let (origin, clock_id) = CLOCK.get_or_init(|| (Instant::now(),
        std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap_or_default().as_nanos()));
    let sampled_us = origin.elapsed().as_micros();
    let mut stripe_read = String::from("[");
    let mut stripe_write = String::from("[");
    for i in 0..64 {
        if i > 0 {
            stripe_read.push(',');
            stripe_write.push(',');
        }
        stripe_read.push_str(&read_u64(data, 152 + i * 8).to_string());
        stripe_write.push_str(&read_u64(data, 664 + i * 8).to_string());
    }
    stripe_read.push(']');
    stripe_write.push(']');

    format!(
        concat!(
            r#"{{"BridgeClockId":"{}","BridgeSampleUs":{},"#,
            r#""ReadReq":{},"ReadHit":{},"ReadBytes":{},"ReadHitBytes":{},"#,
            r#""WriteReq":{},"WriteBytes":{},"WriteCached":{},"WbFlush":{},"WbBytes":{},"#,
            r#""EvictBytes":{},"CurBytes":{},"DirtyBytes":{},"ChunkCount":{},"#,
            r#""InstanceCount":{},"CacheSizeMB":{},"EffectiveCacheMB":{},"WriteBackMode":{},"#,
            r#""Enabled":{},"SafeMode":{},"RmwReads":{},"TrimCount":{},"#,
            r#""IdleReclaimBytes":{},"LostDirtyBytes":{},"#,
            r#""StripeRead":{},"StripeWrite":{},"StripeCount":{},"PressureLevel":{},"#,
            r#""DynamicLimitMB":{},"AvailablePhysMB":{},"PeakBytes":{},"#,
            r#""ReadaheadBytes":{},"ReadaheadHitBytes":{},"PressureShrinkBytes":{},"ReadaheadActive":{},"#,
            r#""PanicActive":{},"BootFails":{},"DirtySnapshotMB":{},"#,
            r#""CacheReadLatencyUs":{},"DiskReadLatencyUs":{},"#,
            r#""CacheReadLatP50Us":{},"CacheReadLatP95Us":{},"CacheReadLatP99Us":{},"#,
            r#""DiskReadLatP50Us":{},"DiskReadLatP95Us":{},"DiskReadLatP99Us":{},"#,
            r#""EngineBlockSize":{},"GeometryRebuildCount":{},"GeometryRebuildLastStatus":{},"GeometryRebuildInProgress":{},"LastGeometryRebuildUtc":{}}}"#
        ),
        clock_id, sampled_us,
        read_u64(data, 0),
        read_u64(data, 8),
        read_u64(data, 16),
        read_u64(data, 24),
        read_u64(data, 32),
        read_u64(data, 40),
        read_u64(data, 48),
        read_u64(data, 56),
        read_u64(data, 64),
        read_u64(data, 72),
        read_u64(data, 80),
        read_u64(data, 88),
        read_u64(data, 96),
        read_u32(data, 104),
        read_u32(data, 108),
        read_u32(data, 112),
        read_u32(data, 116),
        read_u32(data, 120),
        read_u32(data, 124),
        read_u32(data, 128),
        read_u32(data, 132),
        read_u64(data, 136),
        read_u64(data, 144),
        stripe_read,
        stripe_write,
        read_u32(data, 1176),
        read_u32(data, 1180),
        read_u32(data, 1184),
        read_u64(data, 1192),
        read_u64(data, 1200),
        read_u64(data, 1208),
        read_u64(data, 1216),
        read_u64(data, 1224),
        read_u32(data, 1232),
        read_u32(data, 1236),
        read_u32(data, 1240),
        read_u32(data, 1244),
        read_u32(data, 1248),
        read_u32(data, 1252),
        read_u32(data, 1256),
        read_u32(data, 1260),
        read_u32(data, 1264),
        read_u32(data, 1268),
        read_u32(data, 1272),
        read_u32(data, 1276),
        read_u32(data, 1280),
        read_u32(data, 1284),
        read_u32(data, 1288),
        read_u32(data, 1292),
        read_u64(data, 1296),
    )
}

fn decode_config_json(data: &[u8]) -> String {
    let mut vols = Vec::new();
    for i in 0..8 {
        let s = read_utf16_z(data, 64 + i * 8, 4);
        if !s.is_empty() {
            vols.push(format!("\"{}\"", json_escape(&s)));
        }
    }
    format!(
        concat!(
            r#"{{"Enabled":{},"ReadCacheEnabled":{},"WriteCacheEnabled":{},"WriteBack":{},"#,
            r#""CacheSizeMB":{},"FlushIntervalMs":{},"DirtyHighPct":{},"DirtyLowPct":{},"#,
            r#""SystemVolumeCached":{},"IdleReclaimEnabled":{},"IdleReclaimSec":{},"ParallelFlush":{},"#,
            r#""CachePagingIo":{},"WriteRelease":{},"Frozen":{},"IdleFlush":{},"#,
            r#""VolumeFilter":[{}],"ReadaheadEnabled":{},"ReadaheadWindowKB":{},"#,
            r#""AutoMemory":{},"MemReserveMB":{},"AutoUsePct":{},"BlockSize":{},"TinyLFU":{}}}"#
        ),
        read_u32(data, 0),
        read_u32(data, 4),
        read_u32(data, 8),
        read_u32(data, 12),
        read_u32(data, 16),
        read_u32(data, 20),
        read_u32(data, 24),
        read_u32(data, 28),
        read_u32(data, 32),
        read_u32(data, 36),
        read_u32(data, 40),
        read_u32(data, 44),
        read_u32(data, 48),
        read_u32(data, 52),
        read_u32(data, 56),
        read_u32(data, 60),
        vols.join(","),
        read_u32(data, 128),
        read_u32(data, 132),
        read_u32(data, 136),
        read_u32(data, 140),
        read_u32(data, 144),
        read_u32(data, 148),
        read_u32(data, 152),
    )
}

fn decode_applied_config(reply: &RbIoctlReply) -> Option<String> {
    let received = reply.buffer.get(..reply.returned)?;
    if reply.status != 0
        || received.len() != RB_MSG_HEADER_SIZE + RB_CONFIG_SIZE
        || read_u32(received, 0) != RB_MSG_SET_CONFIG
        || read_u32(received, 4) as usize != RB_MSG_SIZE
        || read_u32(received, 12) != RB_CONFIG_APPLIED_REPLY
    {
        return None;
    }
    Some(decode_config_json(&received[RB_MSG_HEADER_SIZE..]))
}

#[cfg(test)]
mod config_reply_tests {
    use super::*;

    #[test]
    fn requires_a_complete_marked_success_reply_for_set_config() {
        let mut reply = RbIoctlReply {
            status: 0,
            buffer: vec![0; RB_MSG_SIZE],
            returned: RB_MSG_HEADER_SIZE + RB_CONFIG_SIZE,
        };
        reply.buffer[0..4].copy_from_slice(&RB_MSG_SET_CONFIG.to_le_bytes());
        reply.buffer[4..8].copy_from_slice(&(RB_MSG_SIZE as u32).to_le_bytes());
        reply.buffer[12..16].copy_from_slice(&RB_CONFIG_APPLIED_REPLY.to_le_bytes());
        reply.buffer[RB_MSG_HEADER_SIZE..RB_MSG_HEADER_SIZE + 4].copy_from_slice(&1u32.to_le_bytes());
        let complete = reply.returned;
        let decoded = decode_applied_config(&reply).unwrap();
        assert!(decoded.starts_with(r#"{"Enabled":1,"#));

        for returned in [0, RB_MSG_HEADER_SIZE, complete - 1, complete + 1, RB_MSG_SIZE + 1] {
            reply.returned = returned;
            assert!(decode_applied_config(&reply).is_none());
        }
        reply.returned = complete;
        reply.status = -1;
        assert!(decode_applied_config(&reply).is_none());
        reply.status = 0;
        reply.buffer[0..4].copy_from_slice(&RB_MSG_GET_CONFIG.to_le_bytes());
        assert!(decode_applied_config(&reply).is_none());
        reply.buffer[0..4].copy_from_slice(&RB_MSG_SET_CONFIG.to_le_bytes());
        reply.buffer[12..16].fill(0);
        assert!(decode_applied_config(&reply).is_none());
    }
}

fn decode_volumes_json(data: &[u8]) -> String {
    let count = read_u32(data, 0).min(8) as usize;
    let mut items = Vec::with_capacity(count);
    for i in 0..count {
        let base = 8 + i * 56;
        let letter = read_utf16_z(data, base, 1);
        items.push(format!(
            r#"{{"Letter":"{}","Attached":{},"ReadEnabled":{},"WriteEnabled":{},"IsSystem":{},"CapacityMB":{},"FreeMB":{},"Bound":{},"WriteMode":{},"LogicalSectorBytes":{},"PhysicalSectorBytes":{}}}"#,
            json_escape(&letter),
            read_u32(data, base + 4),
            read_u32(data, base + 8),
            read_u32(data, base + 12),
            read_u32(data, base + 16),
            read_u64(data, base + 24),
            read_u64(data, base + 32),
            read_u32(data, base + 40),
            read_u32(data, base + 44),
            read_u32(data, base + 48),
            read_u32(data, base + 52),
        ));
    }
    format!(r#"{{"Count":{},"Items":[{}]}}"#, count, items.join(","))
}

fn decode_logs_json(data: &[u8]) -> String {
    let count = read_u32(data, 0).min(64) as usize;
    let cursor = read_u32(data, 4);
    let mut items = Vec::with_capacity(count);
    for i in 0..count {
        let base = 8 + i * 120;
        let ticks = read_u64(data, base);
        let level = read_u32(data, base + 8);
        let src = read_u32(data, base + 12);
        let status = read_i32(data, base + 16);
        let text = json_escape(&read_utf16_z(data, base + 20, 48));
        items.push(format!(
            r#"{{"Ticks":{},"Level":{},"Src":{},"Status":{},"Text":"{}"}}"#,
            ticks, level, src, status, text
        ));
    }
    format!(r#"{{"Count":{},"Cursor":{},"Items":[{}]}}"#, count, cursor, items.join(","))
}

fn decode_events_json(data: &[u8]) -> String {
    let cursor = read_u64(data, 0);
    let count = read_u32(data, 8).min(64) as usize;
    let rsvd = read_u32(data, 12);
    let mut items = Vec::with_capacity(count);
    for i in 0..count {
        let base = 16 + i * 128;
        let seq = read_u64(data, base);
        let op_type = read_u32(data, base + 8);
        let percent = read_u32(data, base + 12);
        let cancelable = read_u32(data, base + 16);
        let phase = read_u32(data, base + 20);
        let recovered = read_u64(data, base + 24);
        let stage = json_escape(&read_utf16_z(data, base + 32, 48));
        items.push(format!(
            r#"{{"Seq":{},"OpType":{},"Percent":{},"Cancelable":{},"Phase":{},"RecoveredBytes":{},"StageText":"{}"}}"#,
            seq, op_type, percent, cancelable, phase, recovered, stage
        ));
    }
    format!(
        r#"{{"Cursor":{},"Count":{},"Reserved":{},"Items":[{}]}}"#,
        cursor,
        count,
        rsvd,
        items.join(",")
    )
}

fn encode_config_payload(body: &str) -> [u8; RB_CONFIG_SIZE] {
    let mut out = [0u8; RB_CONFIG_SIZE];
    let mut got_existing = false;
    if let Ok(RbIoctlReply { status: 0, buffer, .. }) = send_rb_ioctl(RB_MSG_GET_CONFIG, &[]) {
        if buffer.len() >= RB_MSG_HEADER_SIZE + RB_CONFIG_SIZE {
            out.copy_from_slice(&buffer[RB_MSG_HEADER_SIZE..RB_MSG_HEADER_SIZE + RB_CONFIG_SIZE]);
            got_existing = true;
        }
    }
    if !got_existing {
        out[0..4].copy_from_slice(&1u32.to_le_bytes());
        out[4..8].copy_from_slice(&1u32.to_le_bytes());
        out[8..12].copy_from_slice(&1u32.to_le_bytes());
        out[16..20].copy_from_slice(&2048u32.to_le_bytes());
        out[48..52].copy_from_slice(&2u32.to_le_bytes());
        out[136..140].copy_from_slice(&1u32.to_le_bytes());
    }
    let fields: [(&str, usize); 22] = [
        ("Enabled", 0),
        ("ReadCacheEnabled", 4),
        ("WriteCacheEnabled", 8),
        ("WriteBack", 12),
        ("CacheSizeMB", 16),
        ("FlushIntervalMs", 20),
        ("DirtyHighPct", 24),
        ("DirtyLowPct", 28),
        ("SystemVolumeCached", 32),
        ("IdleReclaimEnabled", 36),
        ("IdleReclaimSec", 40),
        ("ParallelFlush", 44),
        ("CachePagingIo", 48),
        ("WriteRelease", 52),
        ("Frozen", 56),
        ("IdleFlush", 60),
        ("ReadaheadEnabled", 128),
        ("ReadaheadWindowKB", 132),
        ("AutoMemory", 136),
        ("MemReserveMB", 140),
        ("AutoUsePct", 144),
        ("BlockSize", 148),
    ];
    for (k, off) in fields {
        if let Some(v) = extract_json_u64(body, k) {
            out[off..off + 4].copy_from_slice(&(v as u32).to_le_bytes());
        }
    }
    if let Some(v) = extract_json_u64(body, "TinyLFU") {
        out[152..156].copy_from_slice(&(v as u32).to_le_bytes());
    }
    out
}

fn encode_volume_op_payload(body: &str, attach_mode: bool) -> [u8; 20] {
    let mut out = [0u8; 20];
    if let Some(letter) = extract_json_str(body, "Letter") {
        if let Some(ch) = letter.chars().next() {
            let u = ch as u16;
            out[0..2].copy_from_slice(&u.to_le_bytes());
        }
    }
    let key2 = if attach_mode { "Attach" } else { "ReadEnabled" };
    if let Some(v) = extract_json_u64(body, key2) {
        out[4..8].copy_from_slice(&(v as u32).to_le_bytes());
    }
    let key3 = if attach_mode { "ReadEnabled" } else { "WriteEnabled" };
    if let Some(v) = extract_json_u64(body, key3) {
        out[8..12].copy_from_slice(&(v as u32).to_le_bytes());
    }
    let key4 = if attach_mode { "WriteEnabled" } else { "WriteMode" };
    if let Some(v) = extract_json_u64(body, key4) {
        out[12..16].copy_from_slice(&(v as u32).to_le_bytes());
    }
    if attach_mode {
        if let Some(v) = extract_json_u64(body, "WriteMode") {
            out[16..20].copy_from_slice(&(v as u32).to_le_bytes());
        }
    }
    out
}

fn resolve_web_root() -> PathBuf {
    if let Ok(explicit) = env::var("RBC_WEB_ROOT") {
        let p = PathBuf::from(explicit);
        if p.is_dir() {
            return p;
        }
    }
    if let Ok(exe) = env::current_exe() {
        if let Some(dir) = exe.parent() {
            let candidate = dir.join("web");
            if candidate.is_dir() {
                return candidate;
            }
            let dev_candidate = dir.join("..").join("..").join("src").join("ui").join("web").join("dist");
            if dev_candidate.is_dir() {
                return dev_candidate;
            }
            let release_dev = dir.join("..").join("..").join("..").join("ui").join("web").join("dist");
            if release_dev.is_dir() {
                return release_dev;
            }
        }
    }
    PathBuf::from("web")
}

fn content_type_for(path: &Path) -> &'static str {
    match path.extension().and_then(|s| s.to_str()).unwrap_or("") {
        "html" => "text/html; charset=utf-8",
        "js" | "mjs" => "application/javascript; charset=utf-8",
        "css" => "text/css; charset=utf-8",
        "json" => "application/json; charset=utf-8",
        "svg" => "image/svg+xml",
        "png" => "image/png",
        "ico" => "image/x-icon",
        "woff2" => "font/woff2",
        _ => "application/octet-stream",
    }
}

fn sanitize_rel_path(url_path: &str) -> Option<PathBuf> {
    let trimmed = url_path.split('?').next().unwrap_or("/").trim_start_matches('/');
    let rel = if trimmed.is_empty() { "index.html" } else { trimmed };
    let mut out = PathBuf::new();
    for comp in Path::new(rel).components() {
        match comp {
            Component::Normal(c) => out.push(c),
            Component::CurDir => {}
            _ => return None,
        }
    }
    Some(out)
}

fn send_response_with_headers(mut stream: TcpStream, status: &str, content_type: &str,
                              cache_control: &str, extra_headers: &'static str, body: &[u8]) {
    let header = format!(
        "HTTP/1.1 {}\r\nContent-Type: {}\r\nCache-Control: {}\r\nX-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\nAccess-Control-Allow-Origin: http://127.0.0.1:5199\r\nAccess-Control-Allow-Methods: GET, POST, OPTIONS\r\nAccess-Control-Allow-Headers: Content-Type\r\n{}Content-Length: {}\r\nConnection: close\r\n\r\n",
        status,
        content_type,
        cache_control,
        extra_headers,
        body.len()
    );
    if let Err(error) = write_http_parts(&mut stream, header, body) {
        // Navigation commonly cancels a pending response. Do not retry a
        // partially written response or send the body after a header failure.
        if !matches!(error.kind(), std::io::ErrorKind::BrokenPipe |
            std::io::ErrorKind::ConnectionAborted | std::io::ErrorKind::ConnectionReset) {
            eprintln!("[rbc-bridge-daemon] response write failed: {error}");
        }
    }
}

fn write_http_parts(out: &mut impl Write, header: String, body: &[u8]) -> std::io::Result<()> {
    // Send short status replies together, without copying large asset bodies.
    if body.len() <= 4096 {
        let mut combined = header.into_bytes();
        combined.extend_from_slice(body);
        out.write_all(&combined)
    } else {
        out.write_all(header.as_bytes())?;
        out.write_all(body)
    }
}

fn send_response_cached(stream: TcpStream, status: &str, content_type: &str,
                        cache_control: &str, body: &[u8]) {
    send_response_with_headers(stream, status, content_type, cache_control, "", body);
}

fn send_response(stream: TcpStream, status: &str, content_type: &str, body: &[u8]) {
    send_response_cached(stream, status, content_type, "no-cache", body);
}

#[derive(Default)]
struct AcceptedEncoding {
    brotli: Option<f32>,
    gzip: Option<f32>,
    identity: Option<f32>,
    wildcard: Option<f32>,
}

impl AcceptedEncoding {
    fn parse(headers: &str) -> Self {
        let mut accepted = Self::default();
        for line in headers.lines().skip(1) {
            let Some((name, value)) = line.split_once(':') else { continue };
            if !name.trim().eq_ignore_ascii_case("accept-encoding") { continue; }
            for entry in value.split(',') {
                let mut parts = entry.split(';');
                let encoding = parts.next().unwrap_or("").trim();
                let slot = if encoding.eq_ignore_ascii_case("br") {
                    &mut accepted.brotli
                } else if encoding.eq_ignore_ascii_case("gzip") {
                    &mut accepted.gzip
                } else if encoding.eq_ignore_ascii_case("identity") {
                    &mut accepted.identity
                } else if encoding == "*" {
                    &mut accepted.wildcard
                } else {
                    continue;
                };
                let quality = parts.find_map(|parameter| {
                    let (key, value) = parameter.split_once('=')?;
                    key.trim().eq_ignore_ascii_case("q").then(|| {
                        value.trim().parse::<f32>().ok()
                            .filter(|weight| (0.0..=1.0).contains(weight)).unwrap_or(0.0)
                    })
                }).unwrap_or(1.0);
                *slot = Some(slot.map_or(quality, |existing| existing.min(quality)));
            }
        }
        accepted
    }

    fn identity_quality(&self) -> f32 {
        self.identity.unwrap_or(if self.wildcard == Some(0.0) { 0.0 } else { 1.0 })
    }

    fn compressed_candidates(&self) -> impl Iterator<Item = &'static str> {
        let score = |explicit: Option<f32>| explicit.or(self.wildcard).unwrap_or(0.0);
        let br = ("br", score(self.brotli));
        let gz = ("gzip", score(self.gzip));
        let ordered = if br.1 >= gz.1 { [br, gz] } else { [gz, br] };
        let identity = self.identity_quality();
        ordered.into_iter().filter(move |(_, quality)| *quality > 0.0 && *quality >= identity)
            .map(|(coding, _)| coding)
    }
}

fn has_compressed_asset_name(path: &Path) -> bool {
    if !matches!(path.extension().and_then(|value| value.to_str()), Some("js" | "css")) {
        return false;
    }
    let Some(stem) = path.file_stem().and_then(|value| value.to_str()) else { return false };
    let Some(prefix_end) = stem.len().checked_sub(9) else { return false };
    let suffix = &stem.as_bytes()[prefix_end..];
    suffix[0] == b'-' && suffix[1..].iter().all(|byte| {
        byte.is_ascii_alphanumeric() || matches!(*byte, b'-' | b'_')
    })
}

#[cfg(test)]
mod encoding_tests {
    use super::*;

    #[test]
    fn response_boundaries_and_short_writes() {
        #[derive(Default)]
        struct Sink { calls: usize, limit: usize, bytes: Vec<u8> }
        impl Write for Sink {
            fn write(&mut self, bytes: &[u8]) -> std::io::Result<usize> {
                self.calls += 1;
                let n = bytes.len().min(self.limit);
                self.bytes.extend_from_slice(&bytes[..n]);
                Ok(n)
            }
            fn flush(&mut self) -> std::io::Result<()> { Ok(()) }
        }
        for len in [0, 1, 4096, 4097] {
            let payload = vec![0xff; len];
            for limit in [31, usize::MAX] {
                let mut sink = Sink { limit, ..Sink::default() };
                write_http_parts(&mut sink, "header".into(), &payload).unwrap();
                assert_eq!(&sink.bytes[..6], b"header");
                assert_eq!(&sink.bytes[6..], &payload);
                if limit == usize::MAX { assert_eq!(sink.calls, if len <= 4096 { 1 } else { 2 }); }
            }
            let mut closed = Sink::default();
            assert!(write_http_parts(&mut closed, "header".into(), &payload).is_err());
            assert_eq!(closed.calls, 1);
        }
    }

    #[test]
    fn respects_encoding_weights_and_explicit_rejection() {
        let base = "GET /assets/index-DeadBeef.js HTTP/1.1";
        let candidates = |header: &str| AcceptedEncoding::parse(&format!("{base}\n{header}"))
            .compressed_candidates().collect::<Vec<_>>();
        assert!(candidates("").is_empty());
        assert_eq!(candidates("Accept-Encoding: br, GZip"), ["br", "gzip"]);
        assert_eq!(candidates("Accept-Encoding: *"), ["br", "gzip"]);
        assert_eq!(candidates("Accept-Encoding: br;q=0, gzip, *"), ["gzip"]);
        assert_eq!(candidates("Accept-Encoding: br;q=0.8, gzip;q=1, identity;q=0.5"), ["gzip", "br"]);
        assert!(candidates("Accept-Encoding: br;q=0.2, gzip;q=0.2, identity;q=0.8").is_empty());
        let restricted = AcceptedEncoding::parse(&format!(
            "{base}\nAccept-Encoding: *;q=0\nAccept-Encoding: gzip;q=0, identity;q=0"
        ));
        assert!(restricted.compressed_candidates().next().is_none());
        assert_eq!(restricted.identity_quality(), 0.0);
    }

    #[test]
    fn negotiates_only_hash_named_build_assets() {
        assert!(has_compressed_asset_name(Path::new("assets/router-D-eF12_0.js")));
        assert!(has_compressed_asset_name(Path::new("assets/index-Abc123_-.css")));
        assert!(!has_compressed_asset_name(Path::new("index.html")));
        assert!(!has_compressed_asset_name(Path::new("assets/runtime.js")));
        assert!(!has_compressed_asset_name(Path::new("assets/router-D-eF12_0.js.gz")));
    }
}

fn is_loopback_host_or_origin(hdr_str: &str) -> bool {
    for line in hdr_str.lines().skip(1) {
        if let Some((k, v)) = line.split_once(':') {
            let kl = k.trim();
            let vl = v.trim();
            if kl.eq_ignore_ascii_case("host") {
                let host_only = vl.split(':').next().unwrap_or("");
                if !host_only.eq_ignore_ascii_case("127.0.0.1")
                    && !host_only.eq_ignore_ascii_case("localhost")
                    && host_only != "[::1]"
                {
                    return false;
                }
            } else if kl.eq_ignore_ascii_case("origin") {
                if !vl.starts_with("http://127.0.0.1")
                    && !vl.starts_with("http://localhost")
                    && !vl.starts_with("https://127.0.0.1")
                    && !vl.starts_with("https://localhost")
                    && vl != "null"
                {
                    return false;
                }
            }
        }
    }
    true
}

fn read_http_request(stream: &mut TcpStream) -> Option<(String, String, String, AcceptedEncoding)> {
    stream.set_read_timeout(Some(Duration::from_secs(5))).ok()?;
    stream.set_write_timeout(Some(Duration::from_secs(5))).ok()?;
    let mut raw = Vec::with_capacity(4096);
    let mut chunk = [0u8; 4096];
    let mut header_end = None;
    let mut content_len: usize = 0;

    loop {
        match stream.read(&mut chunk) {
            Ok(0) => break,
            Ok(n) => {
                raw.extend_from_slice(&chunk[..n]);
                if raw.len() > 136 * 1024 {
                    return None;
                }
                if header_end.is_none() {
                    if let Some(pos) = raw.windows(4).position(|w| w == b"\r\n\r\n") {
                        header_end = Some(pos + 4);
                        let hdr_str = String::from_utf8_lossy(&raw[..pos]);
                        for line in hdr_str.lines() {
                            if let Some((k, v)) = line.split_once(':') {
                                if k.trim().eq_ignore_ascii_case("content-length") {
                                    content_len = v.trim().parse::<usize>().unwrap_or(0).min(128 * 1024);
                                }
                            }
                        }
                    }
                }
                if let Some(hend) = header_end {
                    if raw.len() >= hend.saturating_add(content_len) {
                        break;
                    }
                }
            }
            Err(ref e) if e.kind() == std::io::ErrorKind::Interrupted => continue,
            Err(_) => break,
        }
    }

    let hend = header_end?;
    let need_end = hend.saturating_add(content_len);
    if raw.len() < need_end {
        return None;
    }
    let hdr_str = String::from_utf8_lossy(&raw[..hend - 4]);
    if !is_loopback_host_or_origin(&hdr_str) {
        return None;
    }
    let first_line = hdr_str.lines().next()?;
    let mut parts = first_line.split_whitespace();
    let method = parts.next()?.to_string();
    let raw_path = parts.next()?.to_string();
    let body = String::from_utf8_lossy(&raw[hend..need_end]).into_owned();
    let encoding = if method == "GET" && raw_path.starts_with("/assets/") {
        AcceptedEncoding::parse(&hdr_str)
    } else {
        AcceptedEncoding::default()
    };
    Some((method, raw_path, body, encoding))
}

fn handle_rb_rpc(stream: TcpStream, req_body: &str) {
    let Some(method_u64) = extract_json_u64(req_body, "method") else {
        send_response(
            stream,
            "400 Bad Request",
            "application/json; charset=utf-8",
            br#"{"status":-1,"message":"missing method"}"#,
        );
        return;
    };
    let Ok(method) = u32::try_from(method_u64) else {
        send_response(stream, "400 Bad Request", "application/json; charset=utf-8", br#"{"status":-1,"message":"invalid method"}"#);
        return;
    };
    let payload: Vec<u8> = match method {
        RB_MSG_SET_CONFIG => encode_config_payload(req_body).to_vec(),
        RB_MSG_SET_VOLUME => encode_volume_op_payload(req_body, false).to_vec(),
        RB_MSG_ATTACH_VOLUME => encode_volume_op_payload(req_body, true).to_vec(),
        RB_MSG_INVALIDATE_RANGE => {
            let mut p = [0u8; 24];
            if let Some(letter) = extract_json_str(req_body, "Letter") {
                if let Some(ch) = letter.chars().next().filter(|c| c.is_ascii_alphabetic()) {
                    p[0..2].copy_from_slice(&(ch.to_ascii_uppercase() as u16).to_le_bytes());
                }
            }
            if let Some(off) = extract_json_u64(req_body, "Offset") {
                p[8..16].copy_from_slice(&off.to_le_bytes());
            }
            if let Some(len) = extract_json_u64(req_body, "Length") {
                p[16..24].copy_from_slice(&len.to_le_bytes());
            }
            p.to_vec()
        }
        RB_MSG_GET_EVENTS => {
            let mut p = [0u8; 16];
            let cursor = extract_json_u64(req_body, "Cursor").unwrap_or(0);
            let max_c = extract_json_u64(req_body, "MaxCount").unwrap_or(64).min(64) as u32;
            p[0..8].copy_from_slice(&cursor.to_le_bytes());
            p[8..12].copy_from_slice(&max_c.to_le_bytes());
            p.to_vec()
        }
        _ => Vec::new(),
    };

    match send_rb_ioctl(method, &payload) {
        Ok(reply) => {
            let status = reply.status;
            let data = &reply.buffer[RB_MSG_HEADER_SIZE..];
            let data_json = if status == 0 {
                match method {
                    RB_MSG_GET_VERSION => decode_version_json(data),
                    RB_MSG_GET_STATS => match stats_reply_json(&reply) {
                        Some(json) => json,
                        None => {
                            send_response(stream, "200 OK", "application/json; charset=utf-8",
                                br#"{"status":-1,"message":"invalid driver statistics reply"}"#);
                            return;
                        }
                    },
                    RB_MSG_GET_CONFIG => decode_config_json(data),
                    RB_MSG_SET_CONFIG => decode_applied_config(&reply).unwrap_or_else(|| "null".to_string()),
                    RB_MSG_GET_VOLUMES => decode_volumes_json(data),
                    RB_MSG_GET_LOG => decode_logs_json(data),
                    RB_MSG_GET_EVENTS => decode_events_json(data),
                    _ => "null".to_string(),
                }
            } else {
                "null".to_string()
            };
            let resp = format!(r#"{{"status":{},"data":{}}}"#, status, data_json);
            send_response(stream, "200 OK", "application/json; charset=utf-8", resp.as_bytes());
        }
        Err(IoctlError::AccessDenied(w)) => {
            let resp = format!(
                r#"{{"status":-1,"win32":{},"message":"权限不足，需要管理员权限"}}"#,
                w
            );
            send_response(stream, "403 Forbidden", "application/json; charset=utf-8", resp.as_bytes());
        }
        Err(IoctlError::DriverAbsent(w)) => {
            let resp = format!(
                r#"{{"status":-1,"win32":{},"message":"驱动未加载或桥接未以管理员运行"}}"#,
                w
            );
            send_response(
                stream,
                "503 Service Unavailable",
                "application/json; charset=utf-8",
                resp.as_bytes(),
            );
        }
        Err(IoctlError::Failed(w, msg)) => {
            let resp = format!(
                r#"{{"status":-1,"win32":{},"message":"{}"}}"#,
                w,
                json_escape(&msg)
            );
            send_response(
                stream,
                "500 Internal Server Error",
                "application/json; charset=utf-8",
                resp.as_bytes(),
            );
        }
    }
}

fn handle_client(
    mut stream: TcpStream,
    start_time: Instant,
    web_root: &Path,
    cfg_lock: &Arc<Mutex<RuntimeConfig>>,
    running: &Arc<AtomicBool>,
) {
    let Some((method, raw_path, req_body, accepted_encoding)) = read_http_request(&mut stream) else {
        return;
    };
    let path_only = raw_path.split('?').next().unwrap_or("/");

    if method == "OPTIONS" {
        send_response(stream, "204 No Content", "text/plain", b"");
        return;
    }

    if method == "GET" && path_only == "/api/ready" {
        send_response_cached(stream, "200 OK", "application/json; charset=utf-8",
            "no-store", br#"{"ready":true}"#);
        return;
    }

    if method == "POST" && path_only == "/api/shutdown" {
        let listener_addr = stream.local_addr().ok();
        send_response(stream, "200 OK", "application/json; charset=utf-8", br#"{"ok":true,"shuttingDown":true}"#);
        running.store(false, Ordering::Release);
        // Wake the blocking accept after the shutdown reply has been sent.
        if let Some(addr) = listener_addr {
            let _ = TcpStream::connect_timeout(&addr, Duration::from_millis(200));
        }
        return;
    }

    if method == "POST" && path_only == "/rb/rpc" {
        handle_rb_rpc(stream, &req_body);
        return;
    }

    if method == "GET" && path_only == "/rb/v12/status" {
        if let Some(body) = v12::status_json() {
            send_response_cached(stream, "200 OK", "application/json; charset=utf-8", "no-store", body.as_bytes());
        } else {
            send_response_cached(stream, "503 Service Unavailable", "application/json; charset=utf-8",
                "no-store", br#"{"error":"v12_sample_busy"}"#);
        }
        return;
    }

    if method == "GET" && path_only == "/rb/log" {
        handle_rb_rpc(stream, r#"{"method":9}"#);
        return;
    }

    if method == "GET" && path_only == "/rb/logs" {
        match log_archive::list(&resolve_logs_dir()) {
            Ok(body) => send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes()),
            Err(_) => send_response(stream, "500 Internal Server Error", "application/json; charset=utf-8", br#"{"ok":false,"error":"log_list_failed"}"#),
        }
        return;
    }

    if method == "POST" && path_only == "/rb/logs/open" {
        let dir = resolve_logs_dir();
        #[cfg(windows)]
        let ok = dir.is_dir() && std::process::Command::new("explorer.exe").arg(&dir).spawn().is_ok();
        #[cfg(not(windows))]
        let ok = dir.is_dir();
        let body = if ok {
            r#"{"ok":true}"#.to_string()
        } else {
            r#"{"ok":false,"error":"unable to open log directory"}"#.to_string()
        };
        send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
        return;
    }

    if method == "GET" && path_only.starts_with("/rb/logs/") {
        let name = path_only.strip_prefix("/rb/logs/").unwrap_or("");
        let Some(name) = log_archive::filename(name) else {
            send_response(stream, "400 Bad Request", "application/json; charset=utf-8", br#"{"ok":false,"error":"invalid_filename"}"#);
            return;
        };
        match log_archive::read(&resolve_logs_dir(), &name) {
            Ok(body) => send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes()),
            Err(e) if e.kind() == std::io::ErrorKind::NotFound =>
                send_response(stream, "404 Not Found", "application/json; charset=utf-8", br#"{"ok":false,"error":"log_not_found"}"#),
            Err(_) => send_response(stream, "500 Internal Server Error", "application/json; charset=utf-8", br#"{"ok":false,"error":"log_read_failed"}"#),
        }
        return;
    }

    if path_only == "/rb/bootcfg" {
        let mut buf = if method == "GET" {
            boot_policy::query()
        } else if method == "POST" {
            let Some(update) = boot_policy::update(&req_body) else {
                send_response(stream, "400 Bad Request", "application/json; charset=utf-8",
                              br#"{"ok":false,"error":"invalid_boot_policy"}"#);
                return;
            };
            update
        } else {
            send_response(stream, "405 Method Not Allowed", "application/json; charset=utf-8", br#"{"ok":false}"#);
            return;
        };
        match send_raw_ioctl(IOCTL_RB_BOOTCFG, &mut buf) {
            Ok(returned) => match boot_policy::decode(&buf, returned) {
                Some(body) => send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes()),
                None => send_response(stream, "502 Bad Gateway", "application/json; charset=utf-8",
                                      br#"{"ok":false,"error":"invalid_boot_policy_reply"}"#),
            },
            Err(e) => send_ioctl_err(stream, e),
        }
        return;
    }

    // Registry updates share a refresh and must see the previous write.
    let _update = (method == "POST" && matches!(path_only, "/rb/rbfeat" | "/rb/l2" | "/rb/excl"))
        .then(|| FEATURE_UPDATE.lock().unwrap_or_else(|e| e.into_inner()));
    let current_flags = if _update.is_some() {
        let mut stats = [0; RB_STATS2_SIZE];
        if send_raw_ioctl(RB2_IOCTL_STATS, &mut stats).ok() != Some(RB_STATS2_SIZE as u32) {
            send_response(stream, "503 Service Unavailable", "application/json; charset=utf-8", br#"{"code":1,"out":"V11 features unavailable"}"#);
            return;
        }
        let Some(flags) = reg_read_dword("Flags", 0) else {
            send_response(stream, "500 Internal Server Error", "application/json; charset=utf-8", br#"{"code":1,"out":"cannot read feature settings"}"#);
            return;
        };
        if flags & 8 != 0 && feature_request::flag(&req_body) != Some(("WBCOAL", false)) {
            send_response(stream, "409 Conflict", "application/json; charset=utf-8", br#"{"code":4,"out":"disable WBCOAL before refresh"}"#);
            return;
        }
        flags
    } else { 0 };
    if path_only == "/rb/rbfeat" {
        if method == "GET" {
            let mut stats_buf = [0u8; RB_STATS2_SIZE];
            let ioctl_ok = send_raw_ioctl(RB2_IOCTL_STATS, &mut stats_buf).ok() == Some(RB_STATS2_SIZE as u32);
            let flags = if ioctl_ok { read_u32(&stats_buf, 4) } else { reg_get_dword("Flags", 0) };
            let cpu_groups = read_u32(&stats_buf, 8);
            let workers = read_u32(&stats_buf, 12);
            let hits = read_u64(&stats_buf, 16);
            let misses = read_u64(&stats_buf, 24);
            let bytes_hit = read_u64(&stats_buf, 32);
            let bytes_miss = read_u64(&stats_buf, 40);
            let pref_issued = read_u64(&stats_buf, 48);
            let pref_fill_ok = read_u64(&stats_buf, 56);
            let wb_queued = read_u64(&stats_buf, 64);
            let wb_done = read_u64(&stats_buf, 72);
            let wb_throttled = read_u64(&stats_buf, 80);
            let l2_stores = read_u64(&stats_buf, 88);
            let l2_hits = read_u64(&stats_buf, 96);
            let l2_miss = read_u64(&stats_buf, 104);
            let hot_zones = read_u32(&stats_buf, 112);
            let l2_state = read_u32(&stats_buf, 116);
            let thermal_stops = read_u32(&stats_buf, 120);
            let admit_rejects = read_u32(&stats_buf, 124);

            let l2_letter_dw = reg_get_dword("L2Letter", 0);
            let l2_letter = char::from_u32(l2_letter_dw).filter(|c| c.is_ascii_alphabetic()).unwrap_or('-');
            let l2_gb = reg_get_dword("L2SizeGB", 32);
            let l2_text = format!(
                "L2 config: letter={} sizeGB={} flagsL2={}\r\nL2 state : {} (L2State={})\r\nL2 counters: stores={} hits={} miss={}",
                l2_letter,
                l2_gb,
                if (flags & 4) != 0 { "on" } else { "off" },
                l2_state_name(l2_state),
                l2_state,
                l2_stores,
                l2_hits,
                l2_miss
            );
            let use_def_excl = reg_get_dword("UseDefaultExcl", 1);
            let excl_entries = reg_get_multi_sz("ProcessExclude");
            let mut excl_text = String::new();
            if let Ok(entries) = excl_entries {
                excl_text = format!("UseDefaultExcl={}", use_def_excl);
                for e in entries {
                    excl_text.push_str("\r\n  ");
                    excl_text.push_str(&e);
                }
            }
            let stats_json = if ioctl_ok {
                format!(
                    r#"{{"Version":{},"Flags":{},"CpuGroups":{},"Workers":{},"Hits":{},"Misses":{},"BytesHit":{},"BytesMiss":{},"PrefIssued":{},"PrefFillOk":{},"WbQueued":{},"WbDone":{},"WbThrottled":{},"L2Stores":{},"L2Hits":{},"L2Miss":{},"HotZones":{},"L2State":{},"ThermalStops":{},"AdmitRejects":{}}}"#,
                    read_u32(&stats_buf, 0), flags, cpu_groups, workers, hits, misses, bytes_hit, bytes_miss,
                    pref_issued, pref_fill_ok, wb_queued, wb_done, wb_throttled, l2_stores, l2_hits, l2_miss,
                    hot_zones, l2_state, thermal_stops, admit_rejects
                )
            } else {
                "null".to_string()
            };
            let body = format!(
                r#"{{"code":0,"exe":"found","transport":"ioctl-native","stats":{},"l2":"{}","excl":"{}","out":"Flags=0x{:X}"}}"#,
                stats_json, json_escape(&l2_text), json_escape(&excl_text), flags
            );
            send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
            return;
        }
        if method == "POST" {
            let Some((name, on)) = feature_request::flag(&req_body) else {
                send_response(stream, "400 Bad Request", "application/json; charset=utf-8", br#"{"code":2,"out":"invalid feature command"}"#);
                return;
            };
            let bit: u32 = match name {
                "PREFETCH" => 1,
                "HOT" => 2,
                "L2" => 4,
                "WBCOAL" => 8,
                "MEMGUARD" => 16,
                "ETW" => 32,
                "THERMAL" => 64,
                _ => {
                    send_response(stream, "400 Bad Request", "application/json; charset=utf-8", br#"{"code":-1,"out":"invalid feature name"}"#);
                    return;
                }
            };
            if on && bit == 16 {
                send_response(stream, "400 Bad Request", "application/json; charset=utf-8", br#"{"code":2,"out":"MEMGUARD unsupported by driver"}"#);
                return;
            }
            if on && bit == 8 {
                send_response(stream, "403 Forbidden", "application/json; charset=utf-8", br#"{"code":4,"out":"WBCOAL red line (R4): never enabled via control surface"}"#);
                return;
            }
            let cur = current_flags;
            if on && bit == 4 && (cur & 8) != 0 {
                send_response(stream, "409 Conflict", "application/json; charset=utf-8", br#"{"code":4,"out":"WBCOAL is ON: L2 and WBCOAL must not both be 1"}"#);
                return;
            }
            let next = if on { cur | bit } else { cur & !bit };
            if let Err(e) = reg_set_dword("Flags", next) {
                let body = format!(r#"{{"code":1,"out":"{}"}}"#, json_escape(&e));
                send_response(stream, "500 Internal Server Error", "application/json; charset=utf-8", body.as_bytes());
                return;
            }
            let mut empty = [];
            let (code, msg) = match send_raw_ioctl(RB2_IOCTL_REFRESH, &mut empty) {
                Ok(_) => (0, format!("Flags=0x{:X} refresh sent (ioctl)", next)),
                Err(e) => (1, format!("Flags=0x{:X} saved, refresh failed: {:?}", next, e)),
            };
            let body = format!(r#"{{"code":{},"out":"{}"}}"#, code, json_escape(&msg));
            send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
            return;
        }
    }

    if method == "POST" && path_only == "/rb/l2" {
        let Some(action) = feature_request::l2(&req_body) else {
            send_response(stream, "400 Bad Request", "application/json; charset=utf-8", br#"{"code":2,"out":"invalid L2 command"}"#);
            return;
        };
        let cur = current_flags;
        if let feature_request::L2::Enable(ch, gb) = action {
            if (cur & 8) != 0 {
                send_response(stream, "409 Conflict", "application/json; charset=utf-8", br#"{"code":4,"out":"WBCOAL is ON: L2 and WBCOAL must not both be 1"}"#);
                return;
            }
            if let Err(e) = reg_set_dword("L2Letter", ch as u32).and_then(|_| reg_set_dword("L2SizeGB", gb)).and_then(|_| reg_set_dword("Flags", cur | 4)) {
                let body = format!(r#"{{"code":1,"out":"{}"}}"#, json_escape(&e));
                send_response(stream, "500 Internal Server Error", "application/json; charset=utf-8", body.as_bytes());
                return;
            }
        } else {
            if let Err(e) = reg_set_dword("Flags", cur & !4)
                .and_then(|_| reg_delete_value("L2Letter"))
                .and_then(|_| reg_delete_value("L2SizeGB")) {
                let body = format!(r#"{{"code":1,"out":"{}"}}"#, json_escape(&e));
                send_response(stream, "500 Internal Server Error", "application/json; charset=utf-8", body.as_bytes());
                return;
            }
        }
        let mut empty = [];
        let (code, msg) = match send_raw_ioctl(RB2_IOCTL_REFRESH, &mut empty) {
            Ok(_) => (0, "L2 refreshed via IOCTL".to_string()),
            Err(e) => (1, format!("L2 config saved, refresh failed: {:?}", e)),
        };
        let body = format!(r#"{{"code":{},"out":"{}"}}"#, code, json_escape(&msg));
        send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
        return;
    }

    if method == "POST" && path_only == "/rb/excl" {
        let body = match process_exclusions::apply(&req_body) {
            Ok(()) => r#"{"ok":true,"code":0}"#.to_string(),
            Err(e) => format!(r#"{{"ok":false,"code":1,"out":"{}"}}"#, json_escape(&e)),
        };
        send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
        return;
    }


    // Fast-path: serve static UI assets without probing kernel driver or memory status
    if method == "GET" && !path_only.starts_with("/api/") && !path_only.starts_with("/rb/") {
        if let Some(rel_path) = sanitize_rel_path(path_only) {
            let full_path = web_root.join(&rel_path);
            if full_path.is_file() {
                let immutable = path_only.starts_with("/assets/");
                let cc = if immutable { "public, max-age=31536000, immutable" } else { "no-cache" };
                let negotiate = immutable && has_compressed_asset_name(&full_path);
                let vary = if negotiate { "Vary: Accept-Encoding\r\n" } else { "" };
                if negotiate {
                    for coding in accepted_encoding.compressed_candidates() {
                        let mut compressed = full_path.as_os_str().to_os_string();
                        let (suffix, headers) = if coding == "br" {
                            (".br", "Vary: Accept-Encoding\r\nContent-Encoding: br\r\n")
                        } else {
                            (".gz", "Vary: Accept-Encoding\r\nContent-Encoding: gzip\r\n")
                        };
                        compressed.push(suffix);
                        if let Ok(bytes) = fs::read(PathBuf::from(compressed)) {
                            send_response_with_headers(stream, "200 OK", content_type_for(&full_path), cc,
                                headers, &bytes);
                            return;
                        }
                    }
                }
                if negotiate && accepted_encoding.identity_quality() == 0.0 {
                    send_response_with_headers(stream, "406 Not Acceptable", "text/plain; charset=utf-8",
                        "no-cache", vary, b"No acceptable asset encoding");
                    return;
                }
                if let Ok(bytes) = fs::read(&full_path) {
                    send_response_with_headers(stream, "200 OK", content_type_for(&full_path), cc, vary, &bytes);
                    return;
                }
            }
        }
    }

    if path_only == "/api/config" {
        if method == "POST" {
            if let Ok(mut guard) = cfg_lock.lock() {
                if let Some(tier) = extract_json_str(&req_body, "glassQualityTier") {
                    if matches!(tier, "minimal" | "standard" | "premium") {
                        guard.glass_quality_tier = tier.to_string();
                    }
                }
                if let Some(thr) = extract_json_u64(&req_body, "yieldThresholdMb") {
                    guard.yield_threshold_mb = thr.clamp(256, 65536);
                }
            }
        }
        let updated = cfg_lock.lock().map(|g| g.clone()).unwrap_or_default();
        let body = format!(
            r#"{{"ok":true,"yieldThresholdMb":{},"gameModeAutoYield":{},"glassQualityTier":"{}","translucency":{:.2}}}"#,
            updated.yield_threshold_mb,
            updated.game_mode_auto_yield,
            updated.glass_quality_tier,
            updated.translucency
        );
        send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
        return;
    }

    let cfg = cfg_lock.lock().map(|g| g.clone()).unwrap_or_default();
    let (avail_mb, total_mb) = query_memory_mb();
    let game_mode_active = is_fullscreen_game_active();
    let should_yield = (avail_mb > 0 && avail_mb < cfg.yield_threshold_mb)
        || (cfg.game_mode_auto_yield && game_mode_active);

    if method == "GET" && (path_only == "/api/health" || path_only == "/rb/health") {
        let driver_connected = probe_kernel_driver();
        let uptime_ms = start_time.elapsed().as_millis();
        let body = format!(
            r#"{{"ok":true,"version":"11.0.300","runtime":"native-rust-v11","nodeRequired":false,"uptimeMs":{},"driverConnected":{},"gameMode":{},"availRamMb":{},"totalRamMb":{}}}"#,
            uptime_ms,
            driver_connected,
            game_mode_active,
            avail_mb,
            total_mb
        );
        send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
        return;
    }

    if method == "GET" && path_only == "/api/metrics" {
        let mut stats_buf = [0u8; RB_STATS2_SIZE];
        let ioctl_ok = send_raw_ioctl(RB2_IOCTL_STATS, &mut stats_buf).is_ok();
        let hits = if ioctl_ok { read_u64(&stats_buf, 16) } else { 0 };
        let misses = if ioctl_ok { read_u64(&stats_buf, 24) } else { 0 };
        let l2_stores = if ioctl_ok { read_u64(&stats_buf, 88) } else { 0 };
        let l2_hits = if ioctl_ok { read_u64(&stats_buf, 96) } else { 0 };
        let uptime_s = start_time.elapsed().as_secs_f64();
        let body = format!(
            "# HELP rbc_uptime_seconds Daemon uptime in seconds\n# TYPE rbc_uptime_seconds gauge\nrbc_uptime_seconds {:.3}\n# HELP rbc_driver_connected Kernel driver availability (1=connected)\n# TYPE rbc_driver_connected gauge\nrbc_driver_connected {}\n# HELP rbc_avail_ram_mb Available physical RAM in MB\n# TYPE rbc_avail_ram_mb gauge\nrbc_avail_ram_mb {}\n# HELP rbc_cache_hits_total L1 cache hits\n# TYPE rbc_cache_hits_total counter\nrbc_cache_hits_total {}\n# HELP rbc_cache_misses_total L1 cache misses\n# TYPE rbc_cache_misses_total counter\nrbc_cache_misses_total {}\n# HELP rbc_l2_hits_total L2 cache hits\n# TYPE rbc_l2_hits_total counter\nrbc_l2_hits_total {}\n# HELP rbc_l2_stores_total L2 cache stores\n# TYPE rbc_l2_stores_total counter\nrbc_l2_stores_total {}\n",
            uptime_s,
            if ioctl_ok { 1 } else { 0 },
            avail_mb,
            hits,
            misses,
            l2_hits,
            l2_stores
        );
        send_response(stream, "200 OK", "text/plain; version=0.0.4; charset=utf-8", body.as_bytes());
        return;
    }

    if method == "GET" && path_only == "/api/policy" {
        let body = format!(
            r#"{{"gameModeActive":{},"availableRamMb":{},"totalRamMb":{},"yieldThresholdMb":{},"memoryYieldTriggered":{}}}"#,
            game_mode_active,
            avail_mb,
            total_mb,
            cfg.yield_threshold_mb,
            should_yield
        );
        send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
        return;
    }

    if method == "GET" && (path_only == "/api/status" || path_only == "/api/stats") {
        let (driver_connected, stats_json) = match send_rb_ioctl(RB_MSG_GET_STATS, &[]) {
            Ok(reply) => (true, stats_reply_json(&reply).unwrap_or_else(|| "null".to_string())),
            Err(_) => (false, "null".to_string()),
        };
        let mode_str = if driver_connected {
            "kernel-active"
        } else {
            "user-mode-standby"
        };
        let body = format!(
            r#"{{"ok":true,"version":"11.0.300","mode":"{}","driverConnected":{},"gameModeActive":{},"memoryYieldTriggered":{},"availableRamMb":{},"totalRamMb":{},"glassQualityTier":"{}","translucency":{:.2},"driverStats":{}}}"#,
            mode_str,
            driver_connected,
            game_mode_active,
            should_yield,
            avail_mb,
            total_mb,
            cfg.glass_quality_tier,
            cfg.translucency,
            stats_json
        );
        send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
        return;
    }

    if method == "GET" && path_only == "/api/volumes" {
        match send_rb_ioctl(RB_MSG_GET_VOLUMES, &[]) {
            Ok(RbIoctlReply { status: 0, buffer, .. }) => {
                let vols = decode_volumes_json(&buffer[RB_MSG_HEADER_SIZE..]);
                let body = format!(r#"{{"ok":true,"driverConnected":true,"data":{}}}"#, vols);
                send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
            }
            Ok(_) => {
                send_response(stream, "200 OK", "application/json; charset=utf-8", br#"{"ok":false,"driverConnected":true,"data":null}"#);
            }
            Err(_) => {
                send_response(stream, "200 OK", "application/json; charset=utf-8", br#"{"ok":false,"driverConnected":false,"data":null}"#);
            }
        }
        return;
    }

    if method == "GET" && (path_only == "/" || path_only == "/index.html") {
        let driver_connected = probe_kernel_driver();
        let fallback_html = format!(
            r#"<!doctype html><html lang="zh-CN"><head><meta charset="utf-8"><title>RAMBlockCache V11.0</title><style>html,body{{margin:0;padding:24px;background:transparent;font-family:"Segoe UI Variable","Microsoft YaHei UI",sans-serif;color:#17233c}}.card{{padding:20px 24px;border-radius:18px;border:1px solid rgba(255,255,255,.45);max-width:680px;margin:24px auto}}h1{{margin:0 0 8px;font-size:20px}}p{{margin:6px 0;font-size:13px;opacity:.88}}</style></head><body><div class="card" data-rbc-glass="regular" data-rbc-glass-id="shell-boot"><h1>RAMBlockCache V11.0 Native Host</h1><p>Native Rust Daemon (127.0.0.1:5199) 已就绪 | 可用物理内存: {} MB / {} MB | 驱动连接: {}</p><p>将编译后的 React 前端放入安装目录 <code>web\</code> 即可自动加载完整控制面板。</p></div></body></html>"#,
            avail_mb, total_mb, driver_connected
        );
        send_response(
            stream,
            "200 OK",
            "text/html; charset=utf-8",
            fallback_html.as_bytes(),
        );
        return;
    }

    send_response(
        stream,
        "404 Not Found",
        "application/json; charset=utf-8",
        br#"{"ok":false,"error":"not_found"}"#,
    );
}

fn bind_with_retry(addr: &str, max_attempts: u32) -> Result<TcpListener, std::io::Error> {
    let mut last_err = None;
    for attempt in 1..=max_attempts {
        match TcpListener::bind(addr) {
            Ok(l) => return Ok(l),
            Err(e) => {
                eprintln!(
                    "[rbc-bridge-daemon] bind {} attempt {}/{} failed: {}",
                    addr, attempt, max_attempts, e
                );
                last_err = Some(e);
                std::thread::sleep(Duration::from_millis(200 * u64::from(attempt)));
            }
        }
    }
    Err(last_err.unwrap_or_else(|| std::io::Error::new(std::io::ErrorKind::Other, "bind failed")))
}

const MAX_CONCURRENT_CONNS: usize = 64;

struct ConnGuard(Arc<AtomicUsize>);
impl Drop for ConnGuard {
    fn drop(&mut self) {
        self.0.fetch_sub(1, Ordering::AcqRel);
    }
}

fn log_daemon_event(msg: &str) {
    use std::io::Write;
    let base = env::var("ProgramData").unwrap_or_else(|_| "C:\\ProgramData".to_string());
    let dir = std::path::PathBuf::from(base).join("RAMBlockCache").join("logs");
    let _ = std::fs::create_dir_all(&dir);
    if let Ok(mut f) = std::fs::OpenOptions::new().create(true).append(true).open(dir.join("daemon.log")) {
        let secs = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .map(|d| d.as_secs())
            .unwrap_or(0);
        let _ = writeln!(f, "[{}] {}", secs, msg);
    }
}

fn main() {
    let start_time = Instant::now();
    log_daemon_event("rbc-bridge-daemon starting");
    let running = Arc::new(AtomicBool::new(true));
    let active_conns = Arc::new(AtomicUsize::new(0));
    let web_root = Arc::new(resolve_web_root());
    let cfg_lock = Arc::new(Mutex::new(RuntimeConfig::default()));

    let port: u16 = env::var("RBC_BRIDGE_PORT")
        .ok()
        .and_then(|s| s.parse().ok())
        .unwrap_or(5199);
    let addr = format!("127.0.0.1:{}", port);

    let listener = match bind_with_retry(&addr, 5) {
        Ok(l) => l,
        Err(e) => {
            let msg = format!("FATAL: unable to listen on {}: {}", addr, e);
            eprintln!("[rbc-bridge-daemon] {}", msg);
            log_daemon_event(&msg);
            std::process::exit(1);
        }
    };
    let serve = {
        let run_flag = Arc::clone(&running);
        move |(stream, _guard): (TcpStream, ConnGuard)| {
            handle_client(stream, start_time, &web_root, &cfg_lock, &run_flag);
        }
    };
    let workers = workers::Workers::new(serve);

    while running.load(Ordering::Acquire) {
        match listener.accept() {
            Ok((stream, _)) => {
                if !running.load(Ordering::Acquire) {
                    break;
                }
                if active_conns.load(Ordering::Acquire) >= MAX_CONCURRENT_CONNS {
                    send_response(stream, "503 Service Unavailable", "application/json; charset=utf-8", br#"{"ok":false,"error":"too_many_connections"}"#);
                    continue;
                }
                let _ = stream.set_nodelay(true);
                active_conns.fetch_add(1, Ordering::AcqRel);
                let guard = ConnGuard(Arc::clone(&active_conns));
                if let Err(err) = workers.dispatch((stream, guard)) {
                    eprintln!("[rbc-bridge-daemon] cannot start connection worker: {err}");
                }
            }
            Err(ref e) if e.kind() == std::io::ErrorKind::Interrupted => continue,
            Err(_) => break,
        }
    }
}
