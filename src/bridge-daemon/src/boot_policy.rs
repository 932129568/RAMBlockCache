//! Driver boundary for the standalone RB_BOOTCFG request (src/ctl/rb_bootcfg.h).
use crate::{feature_request::{fields, Value}, read_u32, json_escape, RB_BOOTCFG_SIZE};

const UNCHANGED: u32 = 0xff;
pub type Buffer = [u8; RB_BOOTCFG_SIZE];

pub fn query() -> Buffer {
    let mut buffer = [0; RB_BOOTCFG_SIZE];
    buffer[..4].copy_from_slice(&1u32.to_le_bytes());
    buffer
}

pub fn update(body: &str) -> Option<Buffer> {
    let mut values = fields(body)?;
    let mut buffer = [0; RB_BOOTCFG_SIZE];
    for (key, offset) in [("AutoAttach", 4), ("ResumeOnBoot", 8)] {
        let value = match values.remove(key) {
            Some(Value::Number(n @ 0..=1)) => n,
            None => UNCHANGED,
            _ => return None,
        };
        buffer[offset..offset + 4].copy_from_slice(&value.to_le_bytes());
    }
    values.is_empty().then_some(buffer)
}

pub fn decode(buffer: &Buffer, returned: u32) -> Option<String> {
    // Both GET and SET reuse the caller's buffer. Never echo request bytes
    // as confirmation if the device did not return the complete structure.
    if returned as usize != buffer.len() { return None; }
    let aa = read_u32(buffer, 4);
    let rb = read_u32(buffer, 8);
    if aa > 1 || rb > 1 { return None; }
    let mut units = [0u16; 32];
    for (unit, pair) in units.iter_mut().zip(buffer[16..].chunks_exact(2)) {
        *unit = u16::from_le_bytes([pair[0], pair[1]]);
    }
    let length = units.iter().position(|unit| *unit == 0)?;
    let letters = String::from_utf16(&units[..length]).ok()?;
    Some(format!(r#"{{"ok":true,"AutoAttach":{},"ResumeOnBoot":{},"ResumeLetters":"{}"}}"#,
                 aa, rb, json_escape(&letters)))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn partial_updates_preserve_the_other_field() {
        assert_eq!(read_u32(&query(), 0), 1);
        for (input, auto, resume) in [
            (r#"{"AutoAttach":1}"#, 1, UNCHANGED),
            (r#"{"ResumeOnBoot":0}"#, UNCHANGED, 0),
            (r#"{"ResumeOnBoot": 1, "AutoAttach": 0}"#, 0, 1),
        ] {
            let b = update(input).unwrap();
            assert_eq!((read_u32(&b, 0), read_u32(&b, 4), read_u32(&b, 8)), (0, auto, resume));
            assert_eq!(&b[12..], &[0; RB_BOOTCFG_SIZE - 12]);
        }
    }

    #[test]
    fn rejects_ambiguous_or_out_of_range_policies() {
        for input in ["{}", r#"{"AutoAttach":1.5}"#, r#"{"AutoAttach":2}"#,
            r#"{"ResumeOnBoot":false}"#, r#"{"AutoAttach":1,"AutoAttach":0}"#,
            r#"{"ResumeLetters":"C"}"#, r#"{"ResumeOnBoot":1,"AutoAttach":-1}"#] {
            assert!(update(input).is_none(), "{input}");
        }
    }

    #[test]
    fn only_complete_driver_values_can_be_reported() {
        let size = RB_BOOTCFG_SIZE as u32;
        let mut b = update(r#"{"AutoAttach":0,"ResumeOnBoot":1}"#).unwrap();
        for n in (0..size).chain([size + 1]) {
            assert!(decode(&b, n).is_none());
        }
        b[16] = b'D';
        assert_eq!(decode(&b, size).unwrap(),
                   r#"{"ok":true,"AutoAttach":0,"ResumeOnBoot":1,"ResumeLetters":"D"}"#);
        b[4] = 2;
        assert!(decode(&b, size).is_none());
        b[4] = 1;
        b[16..].fill(1);
        assert!(decode(&b, size).is_none());
        b[16..].fill(0);
        b[17] = 0xd8;
        assert!(decode(&b, size).is_none());
    }
}
