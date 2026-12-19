//! The diagnostics view needs metadata and a bounded UTF-8 tail, never the full archive.
use crate::json_escape;
use std::fs;
use std::io::{self, Read, Seek, SeekFrom};
use std::path::Path;

const TAIL_BYTES: usize = 64 * 1024;

// Match encodeURIComponent in the UI and validate the decoded leaf before joining.
pub fn filename(encoded: &str) -> Option<String> {
    let mut bytes = Vec::with_capacity(encoded.len());
    let mut chars = encoded.bytes();
    while let Some(b) = chars.next() {
        if b == b'%' {
            let hi = (chars.next()? as char).to_digit(16)?;
            let lo = (chars.next()? as char).to_digit(16)?;
            bytes.push((hi * 16 + lo) as u8);
        } else {
            bytes.push(b);
        }
    }
    let name = String::from_utf8(bytes).ok()?;
    if name.is_empty() || name.contains("..") || name.ends_with(['.', ' '])
        || name.contains(['/', '\\', ':', '\0']) {
        return None;
    }
    Some(name)
}

pub fn list(dir: &Path) -> io::Result<String> {
    let entries = match fs::read_dir(dir) {
        Ok(entries) => Some(entries),
        Err(e) if e.kind() == io::ErrorKind::NotFound => None,
        Err(e) => return Err(e),
    };
    let exists = entries.is_some();
    let mut items = Vec::new();
    for entry in entries.into_iter().flatten() {
        let entry = entry?;
        let meta = match entry.metadata() {
            Ok(meta) => meta,
            Err(e) if e.kind() == io::ErrorKind::NotFound => continue, // log rotation
            Err(e) => return Err(e),
        };
        if !meta.is_file() {
            continue;
        }
        let name = entry.file_name();
        let Some(name) = name.to_str() else { continue };
        let mtime = meta.modified().ok()
            .and_then(|t| t.duration_since(std::time::UNIX_EPOCH).ok())
            .map(|d| d.as_secs()).unwrap_or(0);
        items.push(format!(
            r#"{{"name":"{}","size":{},"mtime":{}}}"#,
            json_escape(name), meta.len(), mtime
        ));
    }
    Ok(format!(
        r#"{{"dir":"{}","exists":{},"files":[{}]}}"#,
        json_escape(&dir.to_string_lossy()), exists, items.join(",")
    ))
}

fn tail(mut input: impl Read + Seek, len: u64) -> io::Result<Vec<u8>> {
    let offset = len.saturating_sub(TAIL_BYTES as u64);
    if offset > 0 {
        input.seek(SeekFrom::Start(offset))?;
    }
    // Snapshot the length once. Concurrent appends belong to the next refresh.
    let mut bytes = vec![0; (len - offset) as usize];
    input.read_exact(&mut bytes)?;
    Ok(bytes)
}

pub fn read(dir: &Path, name: &str) -> io::Result<String> {
    let file = fs::File::open(dir.join(name))?;
    let size = file.metadata()?.len();
    let bytes = tail(file, size)?;
    let truncated = size > TAIL_BYTES as u64;
    let start = if truncated {
        bytes.iter().take_while(|&&b| b & 0xc0 == 0x80).count()
    } else {
        0
    };
    let text = String::from_utf8_lossy(&bytes[start..]);
    Ok(format!(
        r#"{{"name":"{}","size":{},"truncated":{},"text":"{}"}}"#,
        json_escape(name), size, truncated, json_escape(&text)
    ))
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Cursor;

    #[test]
    fn log_names_round_trip_as_one_component() {
        assert_eq!(filename("%E6%B5%8B%20%25.log").as_deref(), Some("测 %.log"));
        for bad in ["", ".", "%2e%2E", "a%2fb", "a%5Cb", "C%3Ax", "%00", "%ff", "%0"] {
            assert!(filename(bad).is_none());
        }
    }

    #[test]
    fn tail_respects_snapshot_and_rejects_a_short_read() {
        assert!(tail(Cursor::new(b""), 0).unwrap().is_empty());
        assert_eq!(tail(Cursor::new(b"ab"), 1).unwrap(), b"a");
        assert_eq!(tail(Cursor::new(b"a"), 2).unwrap_err().kind(), io::ErrorKind::UnexpectedEof);
        let mut bytes = vec![b'x'; TAIL_BYTES + 3];
        bytes[3] = b'y';
        assert_eq!(tail(Cursor::new(&bytes), TAIL_BYTES as u64).unwrap(), bytes[..TAIL_BYTES]);
        assert_eq!(tail(Cursor::new(&bytes), bytes.len() as u64).unwrap(), bytes[3..]);
    }

    #[test]
    fn archive_handles_missing_dir_and_split_utf8() {
        let now = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).unwrap();
        let dir = std::env::temp_dir().join(format!("rbc-archive-{}-{}", std::process::id(), now.as_nanos()));
        assert!(list(&dir).unwrap().contains(r#""exists":false"#));
        fs::create_dir(&dir).unwrap();
        let path = dir.join("sample.log");
        let value = "测".to_string() + &"x".repeat(TAIL_BYTES - 2);
        fs::write(&path, &value).unwrap();
        let body = read(&dir, "sample.log").unwrap();
        let listing = list(&dir).unwrap();
        let bad_dir = list(&path);
        fs::remove_file(path).unwrap();
        fs::remove_dir(dir).unwrap();
        assert!(bad_dir.is_err());
        assert!(listing.contains(r#""name":"sample.log","size":65537"#));
        assert!(body.contains(r#""size":65537,"truncated":true,"text":"xxx"#));
        assert!(!body.contains('\u{fffd}'));
    }
}
