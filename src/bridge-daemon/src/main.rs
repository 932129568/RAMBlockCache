//! RAMBlockCache V11.0 - Single-Process Native Rust Control & Telemetry Daemon
//! Eliminates Node >= 27.0.0-alpha runtime dependency, keeps 127.0.0.1:5199 compatibility,
//! serves static Web UI assets + real Win32 DeviceIoControl (/rb/rpc & /api/*) + Game/Memory Yield policy.

use std::env;
use std::fs;
use std::io::{Read, Write};
use std::net::{TcpListener, TcpStream};
use std::path::{Component, Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

const RB_MSG_SIZE: usize = 8224;
const RB_MSG_HEADER_SIZE: usize = 16;
const IOCTL_RB_REQUEST: u32 = (0x00000022u32 << 16) | (0x800u32 << 2);
const IOCTL_RB_EXCLUDE: u32 = (0x00000022u32 << 16) | (0x808u32 << 2);
const IOCTL_RB_BOOTCFG: u32 = (0x00000022u32 << 16) | (0x80Au32 << 2);
const RB_BOOTCFG_SIZE: usize = 80;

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

fn query_memory_mb() -> (u64, u64) {
    #[cfg(windows)]
    unsafe {
        use windows_sys::Win32::System::SystemInformation::{GlobalMemoryStatusEx, MEMORYSTATUSEX};
        let mut mem: MEMORYSTATUSEX = std::mem::zeroed();
        mem.dwLength = std::mem::size_of::<MEMORYSTATUSEX>() as u32;
        if GlobalMemoryStatusEx(&mut mem) != 0 {
            return (
                mem.ullAvailPhys / (1024 * 1024),
                mem.ullTotalPhys / (1024 * 1024),
            );
        }
    }
    (0, 0)
}

fn is_fullscreen_game_active() -> bool {
    #[cfg(windows)]
    unsafe {
        use windows_sys::Win32::UI::Shell::{
            SHQueryUserNotificationState, QUNS_BUSY, QUNS_RUNNING_D3D_FULL_SCREEN,
        };
        let mut state = 0;
        if SHQueryUserNotificationState(&mut state) == 0 {
            return state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_BUSY;
        }
    }
    false
}

fn send_rb_ioctl(method: u32, payload_init: &[u8]) -> Result<(i32, Vec<u8>), IoctlError> {
    #[cfg(windows)]
    unsafe {
        use windows_sys::Win32::Foundation::{
            CloseHandle, GetLastError, ERROR_ACCESS_DENIED, ERROR_FILE_NOT_FOUND,
            ERROR_PATH_NOT_FOUND, INVALID_HANDLE_VALUE,
        };
        use windows_sys::Win32::Storage::FileSystem::{
            CreateFileW, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, FILE_SHARE_WRITE, GENERIC_READ,
            GENERIC_WRITE, OPEN_EXISTING,
        };
        use windows_sys::Win32::System::IO::DeviceIoControl;

        let device_path: Vec<u16> = "\\\\.\\RAMBlockCache\0".encode_utf16().collect();
        let handle = CreateFileW(
            device_path.as_ptr(),
            GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            std::ptr::null(),
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            std::ptr::null_mut(),
        );
        if handle == INVALID_HANDLE_VALUE || handle.is_null() {
            let err = GetLastError();
            if err == ERROR_ACCESS_DENIED {
                return Err(IoctlError::AccessDenied(err));
            }
            if err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND {
                return Err(IoctlError::DriverAbsent(err));
            }
            return Err(IoctlError::Failed(
                err,
                format!("CreateFileW(\\\\.\\RAMBlockCache) failed with Win32={}", err),
            ));
        }

        let mut buf = vec![0u8; RB_MSG_SIZE];
        buf[0..4].copy_from_slice(&method.to_le_bytes());
        buf[4..8].copy_from_slice(&(RB_MSG_SIZE as u32).to_le_bytes());
        let copy_len = payload_init.len().min(RB_MSG_SIZE - RB_MSG_HEADER_SIZE);
        if copy_len > 0 {
            buf[RB_MSG_HEADER_SIZE..RB_MSG_HEADER_SIZE + copy_len]
                .copy_from_slice(&payload_init[..copy_len]);
        }

        let mut returned: u32 = 0;
        let ok = DeviceIoControl(
            handle,
            IOCTL_RB_REQUEST,
            buf.as_ptr() as *const _,
            RB_MSG_SIZE as u32,
            buf.as_mut_ptr() as *mut _,
            RB_MSG_SIZE as u32,
            &mut returned,
            std::ptr::null_mut(),
        );
        let err = if ok == 0 { GetLastError() } else { 0 };
        CloseHandle(handle);

        if ok == 0 {
            return Err(IoctlError::Failed(
                err,
                format!("DeviceIoControl(method={}) failed with Win32={}", method, err),
            ));
        }
        let status = i32::from_le_bytes([buf[8], buf[9], buf[10], buf[11]]);
        Ok((status, buf))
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
        use windows_sys::Win32::Foundation::{
            CloseHandle, GetLastError, ERROR_ACCESS_DENIED, ERROR_FILE_NOT_FOUND,
            ERROR_PATH_NOT_FOUND, INVALID_HANDLE_VALUE,
        };
        use windows_sys::Win32::Storage::FileSystem::{
            CreateFileW, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, FILE_SHARE_WRITE, GENERIC_READ,
            GENERIC_WRITE, OPEN_EXISTING,
        };
        use windows_sys::Win32::System::IO::DeviceIoControl;

        let device_path: Vec<u16> = "\\\\.\\RAMBlockCache\0".encode_utf16().collect();
        let handle = CreateFileW(
            device_path.as_ptr(),
            GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            std::ptr::null(),
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            std::ptr::null_mut(),
        );
        if handle == INVALID_HANDLE_VALUE || handle.is_null() {
            let err = GetLastError();
            if err == ERROR_ACCESS_DENIED {
                return Err(IoctlError::AccessDenied(err));
            }
            if err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND {
                return Err(IoctlError::DriverAbsent(err));
            }
            return Err(IoctlError::Failed(err, format!("CreateFileW failed Win32={}", err)));
        }
        let mut returned: u32 = 0;
        let ok = DeviceIoControl(
            handle,
            ioctl_code,
            in_out.as_ptr() as *const _,
            in_out.len() as u32,
            in_out.as_mut_ptr() as *mut _,
            in_out.len() as u32,
            &mut returned,
            std::ptr::null_mut(),
        );
        let err = if ok == 0 { GetLastError() } else { 0 };
        CloseHandle(handle);
        if ok == 0 {
            return Err(IoctlError::Failed(err, format!("DeviceIoControl(0x{:x}) failed Win32={}", ioctl_code, err)));
        }
        Ok(returned)
    }
    #[cfg(not(windows))]
    {
        let _ = (ioctl_code, in_out);
        Err(IoctlError::DriverAbsent(2))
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

fn decode_stats_json(data: &[u8]) -> String {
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
            r#"{{"ReadReq":{},"ReadHit":{},"ReadBytes":{},"ReadHitBytes":{},"#,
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

fn encode_config_payload(body: &str) -> [u8; 156] {
    let mut out = [0u8; 156];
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

fn send_response(mut stream: TcpStream, status: &str, content_type: &str, body: &[u8]) {
    let header = format!(
        "HTTP/1.1 {}\r\nContent-Type: {}\r\nAccess-Control-Allow-Origin: *\r\nAccess-Control-Allow-Methods: GET, POST, OPTIONS\r\nAccess-Control-Allow-Headers: Content-Type\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
        status,
        content_type,
        body.len()
    );
    let _ = stream.write_all(header.as_bytes());
    let _ = stream.write_all(body);
}

fn read_http_request(stream: &mut TcpStream) -> Option<(String, String, String)> {
    let _ = stream.set_read_timeout(Some(Duration::from_millis(1000)));
    let mut raw = Vec::with_capacity(4096);
    let mut chunk = [0u8; 4096];
    let mut header_end = None;
    let mut content_len: usize = 0;

    loop {
        match stream.read(&mut chunk) {
            Ok(0) => break,
            Ok(n) => {
                raw.extend_from_slice(&chunk[..n]);
                if raw.len() > 128 * 1024 {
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
                    if raw.len() >= hend + content_len {
                        break;
                    }
                }
            }
            Err(_) => break,
        }
    }

    let hend = header_end?;
    let hdr_str = String::from_utf8_lossy(&raw[..hend - 4]);
    let first_line = hdr_str.lines().next()?;
    let mut parts = first_line.split_whitespace();
    let method = parts.next()?.to_string();
    let raw_path = parts.next()?.to_string();
    let body_end = (hend + content_len).min(raw.len());
    let body = String::from_utf8_lossy(&raw[hend..body_end]).into_owned();
    Some((method, raw_path, body))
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
    let method = method_u64 as u32;
    let payload: Vec<u8> = match method {
        RB_MSG_SET_CONFIG => encode_config_payload(req_body).to_vec(),
        RB_MSG_SET_VOLUME => encode_volume_op_payload(req_body, false).to_vec(),
        RB_MSG_ATTACH_VOLUME => encode_volume_op_payload(req_body, true).to_vec(),
        RB_MSG_INVALIDATE_RANGE => {
            let mut p = [0u8; 24];
            if let Some(letter) = extract_json_str(req_body, "Letter") {
                if let Some(ch) = letter.chars().next() {
                    p[0..2].copy_from_slice(&(ch as u16).to_le_bytes());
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
        Ok((status, raw)) => {
            let data = &raw[RB_MSG_HEADER_SIZE..];
            let data_json = if status == 0 {
                match method {
                    RB_MSG_GET_VERSION => decode_version_json(data),
                    RB_MSG_GET_STATS => decode_stats_json(data),
                    RB_MSG_GET_CONFIG => decode_config_json(data),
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
) {
    let Some((method, raw_path, req_body)) = read_http_request(&mut stream) else {
        return;
    };
    let path_only = raw_path.split('?').next().unwrap_or("/");

    if method == "OPTIONS" {
        send_response(stream, "204 No Content", "text/plain", b"");
        return;
    }

    if method == "POST" && path_only == "/rb/rpc" {
        handle_rb_rpc(stream, &req_body);
        return;
    }

    if method == "GET" && path_only == "/rb/logs" {
        let dir = resolve_logs_dir();
        let exists = dir.is_dir();
        let mut items = Vec::new();
        if exists {
            if let Ok(rd) = fs::read_dir(&dir) {
                for ent in rd.flatten() {
                    let p = ent.path();
                    if p.is_file() {
                        if let Some(name) = p.file_name().and_then(|s| s.to_str()) {
                            let meta = ent.metadata().ok();
                            let size = meta.as_ref().map(|m| m.len()).unwrap_or(0);
                            let mtime = meta
                                .and_then(|m| m.modified().ok())
                                .and_then(|t| t.duration_since(std::time::UNIX_EPOCH).ok())
                                .map(|d| d.as_secs())
                                .unwrap_or(0);
                            items.push(format!(
                                r#"{{"name":"{}","size":{},"mtime":{}}}"#,
                                json_escape(name), size, mtime
                            ));
                        }
                    }
                }
            }
        }
        let body = format!(
            r#"{{"dir":"{}","exists":{},"files":[{}]}}"#,
            json_escape(&dir.to_string_lossy()),
            exists,
            items.join(",")
        );
        send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
        return;
    }

    if method == "POST" && path_only == "/rb/logs/open" {
        let dir = resolve_logs_dir();
        #[cfg(windows)]
        let ok = std::process::Command::new("explorer.exe").arg(&dir).spawn().is_ok();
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
        let name = path_only.trim_start_matches("/rb/logs/");
        if name.is_empty() || name.contains('/') || name.contains('\\') || name.contains("..") {
            send_response(stream, "400 Bad Request", "application/json; charset=utf-8", br#"{"ok":false,"error":"invalid_filename"}"#);
            return;
        }
        let full = resolve_logs_dir().join(name);
        match fs::read(&full) {
            Ok(bytes) => {
                const MAX_TAIL: usize = 65536;
                let truncated = bytes.len() > MAX_TAIL;
                let slice = if truncated { &bytes[bytes.len() - MAX_TAIL..] } else { &bytes[..] };
                let text = String::from_utf8_lossy(slice);
                let body = format!(
                    r#"{{"name":"{}","size":{},"truncated":{},"text":"{}"}}"#,
                    json_escape(name), bytes.len(), truncated, json_escape(&text)
                );
                send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
            }
            Err(_) => {
                send_response(stream, "404 Not Found", "application/json; charset=utf-8", br#"{"ok":false,"error":"log_not_found"}"#);
            }
        }
        return;
    }

    if path_only == "/rb/bootcfg" {
        let mut buf = [0u8; RB_BOOTCFG_SIZE];
        if method == "GET" {
            buf[0..4].copy_from_slice(&1u32.to_le_bytes()); // Get = 1
        } else if method == "POST" {
            buf[0..4].copy_from_slice(&0u32.to_le_bytes()); // Get = 0
            let aa = extract_json_u64(&req_body, "AutoAttach").unwrap_or(0xFF) as u32;
            let rb = extract_json_u64(&req_body, "ResumeOnBoot").unwrap_or(0xFF) as u32;
            buf[4..8].copy_from_slice(&aa.to_le_bytes());
            buf[8..12].copy_from_slice(&rb.to_le_bytes());
        } else {
            send_response(stream, "405 Method Not Allowed", "application/json; charset=utf-8", br#"{"ok":false}"#);
            return;
        }
        match send_raw_ioctl(IOCTL_RB_BOOTCFG, &mut buf) {
            Ok(_) => {
                let aa = read_u32(&buf, 4);
                let rb = read_u32(&buf, 8);
                let letters = read_utf16_z(&buf, 16, 32);
                let body = format!(
                    r#"{{"ok":true,"AutoAttach":{},"ResumeOnBoot":{},"ResumeLetters":"{}"}}"#,
                    aa, rb, json_escape(&letters)
                );
                send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
            }
            Err(e) => send_ioctl_err(stream, e),
        }
        return;
    }

    if path_only == "/rb/rbfeat" {
        if method == "GET" {
            let (code, out) = run_rbfeatctl(&["status"]);
            let body = format!(r#"{{"code":{},"out":"{}","l2":"{}"}}"#, code, json_escape(&out), json_escape(&out));
            send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
            return;
        }
        if method == "POST" {
            let name = extract_json_str(&req_body, "name").unwrap_or("");
            let allowed = ["PREFETCH", "HOT", "THERMAL", "ETW", "MEMGUARD", "L2"];
            if !allowed.contains(&name) {
                send_response(stream, "400 Bad Request", "application/json; charset=utf-8", br#"{"code":-1,"out":"invalid feature name"}"#);
                return;
            }
            let on = req_body.contains(""on":true") || extract_json_u64(&req_body, "on") == Some(1);
            let action = if on { "on" } else { "off" };
            let (code, out) = run_rbfeatctl(&[action, name]);
            let body = format!(r#"{{"code":{},"out":"{}"}}"#, code, json_escape(&out));
            send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
            return;
        }
    }

    if method == "POST" && path_only == "/rb/l2" {
        let letter = extract_json_str(&req_body, "letter").unwrap_or("");
        let gb = extract_json_u64(&req_body, "gb").unwrap_or(0);
        let enable = req_body.contains(""enable":true") || extract_json_u64(&req_body, "enable") == Some(1);
        let (code, out) = if enable && !letter.is_empty() && gb > 0 {
            let gb_s = gb.to_string();
            run_rbfeatctl(&["l2", "on", letter, &gb_s])
        } else {
            run_rbfeatctl(&["l2", "off"])
        };
        let body = format!(r#"{{"code":{},"out":"{}"}}"#, code, json_escape(&out));
        send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
        return;
    }

    if method == "POST" && path_only == "/rb/excl" {
        let mut req = [0u8; 32];
        if let Some(letter) = extract_json_str(&req_body, "letter").or_else(|| extract_json_str(&req_body, "Letter")) {
            if let Some(ch) = letter.chars().next() {
                req[0..4].copy_from_slice(&(ch as u32).to_le_bytes());
            }
        }
        match send_raw_ioctl(IOCTL_RB_EXCLUDE, &mut req) {
            Ok(_) => send_response(stream, "200 OK", "application/json; charset=utf-8", br#"{"ok":true,"code":0}"#),
            Err(e) => send_ioctl_err(stream, e),
        }
        return;
    }


    let cfg = cfg_lock.lock().map(|g| g.clone()).unwrap_or_default();
    let (avail_mb, total_mb) = query_memory_mb();
    let policy = PolicyState {
        game_mode_active: is_fullscreen_game_active(),
        available_ram_mb: avail_mb,
        total_ram_mb: total_mb,
        yield_threshold_mb: cfg.yield_threshold_mb,
        driver_connected: probe_kernel_driver(),
    };
    let should_yield = (policy.available_ram_mb > 0
        && policy.available_ram_mb < policy.yield_threshold_mb)
        || (cfg.game_mode_auto_yield && policy.game_mode_active);

    if method == "GET" && (path_only == "/api/health" || path_only == "/rb/health") {
        let uptime_ms = start_time.elapsed().as_millis();
        let body = format!(
            r#"{{"ok":true,"version":"11.0.0","runtime":"native-rust-v11","nodeRequired":false,"uptimeMs":{},"driverConnected":{},"gameMode":{},"availRamMb":{},"totalRamMb":{}}}"#,
            uptime_ms,
            policy.driver_connected,
            policy.game_mode_active,
            policy.available_ram_mb,
            policy.total_ram_mb
        );
        send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
        return;
    }

    if method == "GET" && path_only == "/api/policy" {
        let body = format!(
            r#"{{"gameModeActive":{},"availableRamMb":{},"totalRamMb":{},"yieldThresholdMb":{},"memoryYieldTriggered":{}}}"#,
            policy.game_mode_active,
            policy.available_ram_mb,
            policy.total_ram_mb,
            policy.yield_threshold_mb,
            should_yield
        );
        send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
        return;
    }

    if method == "GET" && (path_only == "/api/status" || path_only == "/api/stats") {
        let mode_str = if policy.driver_connected {
            "kernel-active"
        } else {
            "user-mode-standby"
        };
        let stats_json = match send_rb_ioctl(RB_MSG_GET_STATS, &[]) {
            Ok((0, raw)) => decode_stats_json(&raw[RB_MSG_HEADER_SIZE..]),
            _ => "null".to_string(),
        };
        let body = format!(
            r#"{{"ok":true,"version":"11.0.0","mode":"{}","driverConnected":{},"gameModeActive":{},"memoryYieldTriggered":{},"availableRamMb":{},"totalRamMb":{},"glassQualityTier":"{}","translucency":{:.2},"driverStats":{}}}"#,
            mode_str,
            policy.driver_connected,
            policy.game_mode_active,
            should_yield,
            policy.available_ram_mb,
            policy.total_ram_mb,
            cfg.glass_quality_tier,
            cfg.translucency,
            stats_json
        );
        send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
        return;
    }

    if method == "GET" && path_only == "/api/volumes" {
        match send_rb_ioctl(RB_MSG_GET_VOLUMES, &[]) {
            Ok((0, raw)) => {
                let vols = decode_volumes_json(&raw[RB_MSG_HEADER_SIZE..]);
                let body = format!(r#"{{"ok":true,"driverConnected":true,"data":{}}}"#, vols);
                send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
            }
            _ => {
                let body = format!(
                    r#"{{"ok":false,"driverConnected":{},"data":null}}"#,
                    policy.driver_connected
                );
                send_response(stream, "200 OK", "application/json; charset=utf-8", body.as_bytes());
            }
        }
        return;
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

    if method == "GET" {
        if let Some(rel_path) = sanitize_rel_path(path_only) {
            let full_path = web_root.join(&rel_path);
            if full_path.is_file() {
                if let Ok(bytes) = fs::read(&full_path) {
                    send_response(stream, "200 OK", content_type_for(&full_path), &bytes);
                    return;
                }
            }
            if path_only == "/" || path_only == "/index.html" {
                let fallback_html = format!(
                    r#"<!doctype html><html lang="zh-CN"><head><meta charset="utf-8"><title>RAMBlockCache V11.0</title><style>html,body{{margin:0;padding:24px;background:transparent;font-family:"Segoe UI Variable","Microsoft YaHei UI",sans-serif;color:#17233c}}.card{{padding:20px 24px;border-radius:18px;border:1px solid rgba(255,255,255,.45);max-width:680px;margin:24px auto}}h1{{margin:0 0 8px;font-size:20px}}p{{margin:6px 0;font-size:13px;opacity:.88}}</style></head><body><div class="card" data-rbc-glass="regular" data-rbc-glass-id="shell-boot"><h1>RAMBlockCache V11.0 Native Host</h1><p>Native Rust Daemon (127.0.0.1:5199) 已就绪 | 可用物理内存: {} MB / {} MB | 驱动连接: {}</p><p>将编译后的 React 前端放入安装目录 <code>web\</code> 即可自动加载完整控制面板。</p></div></body></html>"#,
                    policy.available_ram_mb, policy.total_ram_mb, policy.driver_connected
                );
                send_response(
                    stream,
                    "200 OK",
                    "text/html; charset=utf-8",
                    fallback_html.as_bytes(),
                );
                return;
            }
        }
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

fn main() {
    let start_time = Instant::now();
    let running = Arc::new(AtomicBool::new(true));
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
            eprintln!("[rbc-bridge-daemon] FATAL: unable to listen on {}: {}", addr, e);
            std::process::exit(1);
        }
    };
    if let Err(e) = listener.set_nonblocking(true) {
        eprintln!("[rbc-bridge-daemon] FATAL: set_nonblocking failed: {}", e);
        std::process::exit(1);
    }

    while running.load(Ordering::Relaxed) {
        match listener.accept() {
            Ok((stream, _)) => {
                let st = start_time;
                let wr = Arc::clone(&web_root);
                let cl = Arc::clone(&cfg_lock);
                std::thread::spawn(move || handle_client(stream, st, &wr, &cl));
            }
            Err(ref e) if e.kind() == std::io::ErrorKind::WouldBlock => {
                std::thread::sleep(Duration::from_millis(5));
            }
            Err(_) => break,
        }
    }
}
