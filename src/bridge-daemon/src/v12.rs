//! Read-only V12/V13 minifilter telemetry, distinct from the V11 device ABI.

#[cfg(any(windows, test))]
use std::sync::RwLock;
#[cfg(any(windows, test))]
use std::time::{Duration, Instant};

const MESSAGE_SIZE: usize = 264;
const GET_STATS: u32 = 1;
const GET_CONFIG: u32 = 2;
const GET_ADMISSION: u32 = 7;

fn reply_payload(command: u32, reply: &[u8]) -> Result<&[u8], Fault> {
    if reply.len() != MESSAGE_SIZE || read_u32(reply, 0) != command {
        return Err(Fault { reason: "invalid_reply", code: 0 });
    }
    let status = read_u32(reply, 4);
    if status != 0 {
        return Err(Fault { reason: "driver_status", code: status });
    }
    Ok(&reply[8..])
}

fn read_u32(bytes: &[u8], offset: usize) -> u32 {
    u32::from_le_bytes(bytes[offset..offset + 4].try_into().unwrap())
}

fn read_u64(bytes: &[u8], index: usize) -> u64 {
    let start = index * 8;
    u64::from_le_bytes(bytes[start..start + 8].try_into().unwrap())
}

fn snapshot_json(stats: &[u8], config: &[u8], optional_reply: Option<&[u8]>) -> String {
    let version = read_u32(config, 0);
    let [major, minor, patch, build] = version.to_be_bytes();
    let mut version_text = format!("{major}.{minor}.{patch}");
    // Older images reported the shared core version and left the low byte empty.
    if build != 0 {
        version_text.push_str(&format!(".{build}"));
    }
    // Older filters may reject this optional command. Never fabricate zero counters.
    let admission = optional_reply
        .and_then(|reply| reply_payload(GET_ADMISSION, reply).ok())
        .map(|data| {
            let details = if version == 0x0c00000c || major == 13 {
                format!(concat!(
                    r#","readNoFullBlock":"{}","openMissingSections":"{}","#,
                    r#""openDataSection":"{}","openImageSection":"{}""#
                ), read_u64(data, 20), read_u64(data, 21), read_u64(data, 22), read_u64(data, 23))
            } else { String::new() };
            format!(concat!(
            r#","admission":{{"openOptions":"{}","openSections":"{}","openAdmitted":"{}","#,
            r#""readFlags":"{}","readRange":"{}","readContext":"{}","readStream":"{}","readBuffer":"{}"{}}}"#
        ), read_u64(data, 0), read_u64(data, 1), read_u64(data, 8), read_u64(data, 9),
           read_u64(data, 10), read_u64(data, 11), read_u64(data, 12), read_u64(data, 13), details)
        })
        .unwrap_or_default();
    // Keep u64 counters lossless in browsers, where JSON numbers are doubles.
    format!(concat!(
        r#"{{"state":"available","driverVersion":"{}","cacheBudgetMb":{},"blockBytes":{},"#,
        r#""readEnabled":{},"writeBackEnabled":{},"l2Enabled":{},"#,
        r#""eligibleReadRequests":"{}","readHits":"{}","readHitBytes":"{}","cacheBytes":"{}"{}}}"#
    ), version_text,
       read_u32(config, 4), read_u32(config, 8), read_u32(config, 20) != 0,
       read_u32(config, 12) != 0, read_u32(config, 16) != 0,
       read_u64(stats, 0), read_u64(stats, 1), read_u64(stats, 11), read_u64(stats, 5), admission)
}

#[derive(Debug, PartialEq, Eq)]
struct Fault {
    reason: &'static str,
    code: u32,
}

#[cfg(any(windows, test))]
const SNAPSHOT_TTL: Duration = Duration::from_millis(250);

#[cfg(any(windows, test))]
struct Snapshot {
    body: String,
    sampled_at: Instant,
}

#[cfg(any(windows, test))]
impl Snapshot {
    fn fresh_body(&self) -> Option<String> {
        (self.sampled_at.elapsed() < SNAPSHOT_TTL).then(|| self.body.clone())
    }
}

#[cfg(any(windows, test))]
struct SnapshotCache(RwLock<Option<Snapshot>>);

#[cfg(any(windows, test))]
impl SnapshotCache {
    const fn new() -> Self {
        Self(RwLock::new(None))
    }

    fn read(&self, sample: impl FnOnce() -> String) -> Option<String> {
        // The minifilter has one port connection. Serve recent results across
        // clients and let requests arriving during a new sample retry later.
        let recent = self.0.try_read().ok()?.as_ref().and_then(Snapshot::fresh_body);
        if recent.is_some() {
            return recent;
        }
        let mut cached = self.0.try_write().ok()?;
        if let Some(body) = cached.as_ref().and_then(Snapshot::fresh_body) {
            return Some(body);
        }
        let body = sample();
        *cached = Some(Snapshot {
            body: body.clone(),
            sampled_at: Instant::now(),
        });
        Some(body)
    }
}

pub(crate) fn status_json() -> Option<String> {
    #[cfg(windows)]
    {
        static CACHE: SnapshotCache = SnapshotCache::new();
        CACHE.read(probe_status_json)
    }
    #[cfg(not(windows))]
    Some(r#"{"state":"inactive"}"#.to_string())
}

#[cfg(windows)]
fn probe_status_json() -> String {
    let result = match windows::active_port() {
        Ok(None) => return r#"{"state":"inactive"}"#.to_string(),
        Ok(Some(name)) => windows::sample(name).map_err(|error| ("unavailable", error)),
        Err(error) => Err(("unknown", error)),
    };
    match result {
        Ok(json) => json,
        Err((state, fault)) => format!(
            r#"{{"state":"{}","reason":"{}","code":"0x{:08X}"}}"#,
            state, fault.reason, fault.code
        ),
    }
}

#[cfg(windows)]
mod windows {
    use super::{reply_payload, snapshot_json, Fault, GET_ADMISSION, GET_CONFIG, GET_STATS, MESSAGE_SIZE};
    use crate::win32::{CloseHandle, GetLastError, HANDLE, INVALID_HANDLE_VALUE};
    use core::ffi::c_void;
    use std::ptr::null;

    const SC_MANAGER_CONNECT: u32 = 1;
    const SERVICE_QUERY_STATUS: u32 = 4;
    const SERVICE_STOPPED: u32 = 1;
    const SERVICE_RUNNING: u32 = 4;
    const ERROR_SERVICE_DOES_NOT_EXIST: u32 = 1060;

    #[repr(C)]
    struct ServiceStatus {
        service_type: u32,
        current_state: u32,
        controls_accepted: u32,
        win32_exit_code: u32,
        service_exit_code: u32,
        check_point: u32,
        wait_hint: u32,
    }

    #[link(name = "advapi32")]
    extern "system" {
        fn OpenSCManagerW(machine: *const u16, database: *const u16, access: u32) -> HANDLE;
        fn OpenServiceW(manager: HANDLE, service: *const u16, access: u32) -> HANDLE;
        fn QueryServiceStatus(service: HANDLE, status: *mut ServiceStatus) -> i32;
        fn CloseServiceHandle(handle: HANDLE) -> i32;
    }

    #[link(name = "FltLib")]
    extern "system" {
        fn FilterConnectCommunicationPort(name: *const u16, options: u32,
            context: *const c_void, context_size: u16, attributes: *const c_void,
            port: *mut HANDLE) -> i32;
        fn FilterSendMessage(port: HANDLE, input: *const c_void, input_size: u32,
            output: *mut c_void, output_size: u32, returned: *mut u32) -> i32;
    }

    struct ServiceHandle(HANDLE);
    impl Drop for ServiceHandle {
        fn drop(&mut self) { unsafe { CloseServiceHandle(self.0); } }
    }

    struct Port(HANDLE);
    impl Drop for Port {
        fn drop(&mut self) { unsafe { CloseHandle(self.0); } }
    }

    pub(super) fn active_port() -> Result<Option<&'static str>, Fault> {
        select_port(running("RAMBlockCacheFlt\0")?, running("RAMBlockCacheV13Flt\0")?)
    }

    pub(super) fn select_port(v12: bool, v13: bool) -> Result<Option<&'static str>, Fault> {
        match (v12, v13) {
            (true, true) => Err(Fault { reason: "multiple_filters", code: 0 }),
            (true, false) => Ok(Some("\\RAMBlockCacheFltPort\0")),
            (false, true) => Ok(Some("\\RAMBlockCacheV13FltPort\0")),
            _ => Ok(None),
        }
    }

    fn running(service_name: &str) -> Result<bool, Fault> {
        let name: Vec<u16> = service_name.encode_utf16().collect();
        unsafe {
            let manager = OpenSCManagerW(null(), null(), SC_MANAGER_CONNECT);
            if manager.is_null() {
                return Err(Fault { reason: "service_manager", code: GetLastError() });
            }
            let manager = ServiceHandle(manager);
            let service = OpenServiceW(manager.0, name.as_ptr(), SERVICE_QUERY_STATUS);
            if service.is_null() {
                let code = GetLastError();
                if code == ERROR_SERVICE_DOES_NOT_EXIST { return Ok(false); }
                return Err(Fault { reason: "service_open", code });
            }
            let service = ServiceHandle(service);
            let mut status = std::mem::zeroed::<ServiceStatus>();
            if QueryServiceStatus(service.0, &mut status) == 0 {
                return Err(Fault { reason: "service_status", code: GetLastError() });
            }
            match status.current_state {
                SERVICE_RUNNING => Ok(true),
                SERVICE_STOPPED => Ok(false),
                code => Err(Fault { reason: "service_transition", code }),
            }
        }
    }

    impl Port {
        fn connect(port_name: &str) -> Result<Self, Fault> {
            let name: Vec<u16> = port_name.encode_utf16().collect();
            let mut port = INVALID_HANDLE_VALUE;
            let code = unsafe {
                FilterConnectCommunicationPort(name.as_ptr(), 0, null(), 0, null(), &mut port)
            } as u32;
            if code != 0 {
                let reason = match code {
                    0x80070002 | 0x80070003 => "port_not_found",
                    0x80070005 => "port_access_denied",
                    _ => "port_connect",
                };
                return Err(Fault { reason, code });
            }
            if port.is_null() || port == INVALID_HANDLE_VALUE {
                return Err(Fault { reason: "invalid_port", code });
            }
            Ok(Self(port))
        }

        fn read(&self, command: u32) -> Result<[u8; MESSAGE_SIZE], Fault> {
            let mut request = [0u8; MESSAGE_SIZE];
            request[..4].copy_from_slice(&command.to_le_bytes());
            let mut reply = [0u8; MESSAGE_SIZE];
            let mut returned = 0;
            let code = unsafe {
                FilterSendMessage(self.0, request.as_ptr().cast(), MESSAGE_SIZE as u32,
                    reply.as_mut_ptr().cast(), MESSAGE_SIZE as u32, &mut returned)
            } as u32;
            if code != 0 { return Err(Fault { reason: "port_send", code }); }
            if returned as usize != reply.len() {
                return Err(Fault { reason: "invalid_reply", code: returned });
            }
            Ok(reply)
        }
    }

    pub(super) fn sample(port_name: &str) -> Result<String, Fault> {
        let port = Port::connect(port_name)?;
        let stats = port.read(GET_STATS)?;
        let config = port.read(GET_CONFIG)?;
        let stats = reply_payload(GET_STATS, &stats)?;
        let config = reply_payload(GET_CONFIG, &config)?;
        let extra = port.read(GET_ADMISSION).ok();
        Ok(snapshot_json(stats, config, extra.as_ref().map(|bytes| bytes.as_slice())))
    }
}

#[cfg(test)]
mod tests {
    #[cfg(windows)]
    #[test]
    fn selects_exactly_one_running_filter() {
        use super::windows::select_port;
        assert!(matches!(select_port(false, false), Ok(None)));
        assert!(matches!(select_port(true, false), Ok(Some("\\RAMBlockCacheFltPort\0"))));
        assert!(matches!(select_port(false, true), Ok(Some("\\RAMBlockCacheV13FltPort\0"))));
        assert!(select_port(true, true).is_err());
    }
    use super::*;

    #[test]
    fn rejects_wrong_command_short_reply_and_kernel_status() {
        let mut reply = [0u8; MESSAGE_SIZE];
        reply[..4].copy_from_slice(&GET_CONFIG.to_le_bytes());
        assert_eq!(reply_payload(GET_STATS, &reply).unwrap_err().reason, "invalid_reply");
        assert_eq!(reply_payload(GET_CONFIG, &reply[..16]).unwrap_err().reason, "invalid_reply");
        reply[4..8].copy_from_slice(&0xC00000BBu32.to_le_bytes());
        assert_eq!(reply_payload(GET_CONFIG, &reply).unwrap_err().code, 0xC00000BB);
    }

    #[test]
    fn v12_fields_are_decoded_without_number_precision_loss() {
        let mut stats = [0; 96];
        stats[88..96].copy_from_slice(&u64::MAX.to_le_bytes());
        let mut config = [0; 36];
        config[..4].copy_from_slice(&0x0C020300u32.to_le_bytes());
        config[20..24].copy_from_slice(&1u32.to_le_bytes());
        let json = snapshot_json(&stats, &config, None);
        assert!(json.contains(r#""driverVersion":"12.2.3""#));
        assert!(json.contains(r#""readEnabled":true"#));
        assert!(json.contains(r#""readHitBytes":"18446744073709551615""#));
    }

    #[test]
    fn admission_is_optional_and_preserves_counter_offsets_and_package_build() {
        let mut config = [0; 36];
        config[..4].copy_from_slice(&0x0c00000bu32.to_le_bytes());
        let mut reply = [0; MESSAGE_SIZE];
        reply[..4].copy_from_slice(&GET_ADMISSION.to_le_bytes());
        for index in 0..24 {
            reply[8 + index*8..16 + index*8].copy_from_slice(&(index as u64 + 1).to_le_bytes());
        }
        let json = snapshot_json(&[0; 96], &config, Some(&reply));
        assert!(json.contains(r#""driverVersion":"12.0.0.11""#));
        assert!(json.ends_with(r#","admission":{"openOptions":"1","openSections":"2","openAdmitted":"9","readFlags":"10","readRange":"11","readContext":"12","readStream":"13","readBuffer":"14"}}"#));
        for version in [0x0c00000cu32, 0x0d000002] {
            config[..4].copy_from_slice(&version.to_le_bytes());
            let json = snapshot_json(&[0; 96], &config, Some(&reply));
            assert!(json.ends_with(r#""readNoFullBlock":"21","openMissingSections":"22","openDataSection":"23","openImageSection":"24"}}"#));
        }
        reply[4] = 1;
        for bad in [&reply[..], &reply[..12]] {
            assert_eq!(snapshot_json(&[0; 96], &config, Some(bad)), snapshot_json(&[0; 96], &config, None));
        }
    }

    #[test]
    fn shares_a_recent_snapshot_and_resamples_after_expiry() {
        let cache = SnapshotCache::new();
        assert_eq!(cache.read(|| "first".to_string()).as_deref(), Some("first"));
        assert_eq!(cache.read(|| panic!("sample was still fresh")).as_deref(), Some("first"));

        cache.0.write().unwrap().as_mut().unwrap().sampled_at = Instant::now() - SNAPSHOT_TTL;
        assert_eq!(cache.read(|| "second".to_string()).as_deref(), Some("second"));
    }

    #[test]
    fn concurrent_requests_do_not_queue_behind_a_driver_sample() {
        let cache = SnapshotCache::new();
        std::thread::scope(|scope| {
            let (started, entered) = std::sync::mpsc::channel();
            let (release, released) = std::sync::mpsc::channel();
            let cache_ref = &cache;
            let worker = scope.spawn(move || {
                cache_ref.read(|| {
                    started.send(()).unwrap();
                    released.recv().unwrap();
                    "first".to_string()
                })
            });
            entered.recv().unwrap();
            let concurrent = cache.read(|| panic!("second sample started"));
            release.send(()).unwrap();
            assert!(concurrent.is_none());
            assert_eq!(worker.join().unwrap().as_deref(), Some("first"));
        });
    }
}
