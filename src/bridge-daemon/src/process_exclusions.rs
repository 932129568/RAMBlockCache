//! V11 process names live in Features, separate from per-volume LBA ranges.
use super::{reg_read_dword, reg_get_multi_sz, reg_set_dword, reg_write, send_raw_ioctl, RB2_IOCTL_REFRESH};

const LIST: &str = "ProcessExclude";
const DEFAULTS: &str = "UseDefaultExcl";
const BUILTIN: usize = 5; // rbfeat.c s_DefExcl
const SLOTS: usize = 32;

#[derive(Debug, PartialEq, Clone, Copy)]
enum Edit<'a> {
    Defaults(bool),
    Name { add: bool, name: &'a str },
}

// Only accept the small, flat JSON shape produced by ExclManager. No lossy
// conversion: rbfeat.c stores 15 bytes and turns unsupported characters into '?'.
fn parse(body: &str) -> Option<Edit<'_>> {
    use crate::feature_request::{fields, Value};
    let mut args = fields(body)?;
    let Value::Text(op) = args.remove("op")? else { return None };
    let Value::Text(name) = args.remove("name").unwrap_or(Value::Text("")) else { return None };
    match op {
        "def" => {
            let Value::Bool(on) = args.remove("on")? else { return None };
            args.is_empty().then_some(Edit::Defaults(on))
        }
        "add" | "del" if args.is_empty() => {
            if name.trim() != name || name.is_empty() || name.len() > 15 ||
                !name.is_ascii() || name.contains(['/', ':', '<', '>', '|']) { return None; }
            Some(Edit::Name { add: op == "add", name })
        }
        _ => None,
    }
}

fn encode(names: &[String]) -> Vec<u16> {
    let mut data = Vec::new();
    for name in names {
        data.extend(name.encode_utf16());
        data.push(0);
    }
    if data.is_empty() { data.push(0); }
    data.push(0);
    data
}

fn update(mut names: Vec<String>, defaults: bool, edit: Edit<'_>) -> Result<Vec<String>, String> {
    let enabled = match edit {
        Edit::Defaults(on) => on,
        Edit::Name { name, add: false } => {
            names.retain(|item| !item.eq_ignore_ascii_case(name));
            return Ok(names);
        }
        Edit::Name { name, add: true } => {
            if !names.iter().any(|item| item.eq_ignore_ascii_case(name)) {
                names.push(name.to_owned());
            }
            defaults
        }
    };
    if names.len() + if enabled { BUILTIN } else { 0 } > SLOTS {
        return Err("排除名单超过驱动的 32 项上限，内置名单占 5 项".into());
    }
    Ok(names)
}

pub fn apply(body: &str) -> Result<(), String> {
    let edit = parse(body).ok_or("请使用 1 至 15 个 ASCII 字符的进程名或匹配模式")?;
    let defaults = reg_read_dword(DEFAULTS, 1).ok_or("无法读取内置排除配置")?;
    let names = update(reg_get_multi_sz(LIST)?, defaults != 0, edit)?;
    match edit {
        Edit::Defaults(on) => reg_set_dword(DEFAULTS, u32::from(on))?,
        Edit::Name { .. } => {
            let bytes: Vec<u8> = encode(&names).into_iter().flat_map(u16::to_le_bytes).collect();
            reg_write(LIST, 7, &bytes)?; // REG_MULTI_SZ
        }
    }
    send_raw_ioctl(RB2_IOCTL_REFRESH, &mut [])
        .map_err(|_| "名单已保存，驱动刷新失败".to_string())?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn accepts_ui_requests_and_preserves_unrelated_names() {
        let old = vec!["EXISTING.EXE".to_owned()];
        let add = parse(r#"{"op":"add","name":"test app.exe"}"#).unwrap();
        let names = update(old.clone(), true, add).unwrap();
        let same = parse(r#"{ "name": "TEST APP.EXE", "op": "add" }"#).unwrap();
        assert_eq!(update(names.clone(), true, same).unwrap(), names);
        let remove = parse(r#"{"op":"del","name":"Test App.exe"}"#).unwrap();
        assert_eq!(update(names, true, remove).unwrap(), old);
        assert_eq!(parse(r#"{"op":"def","name":"","on":false}"#), Some(Edit::Defaults(false)));
        assert_eq!(encode(&[]), vec![0, 0]);
        assert_eq!(encode(&["a".into(), "b".into()]), vec![97, 0, 98, 0, 0]);
    }

    #[test]
    fn rejects_bad_edits_and_capacity_loss() {
        for body in [r#"{"letter":"C"}"#, r#"{"op":"add","name":"中文.exe"}"#,
            r#"{"op":"add","name":"1234567890123456"}"#, r#"{"op":"def"}"#,
            r#"{"op":"add","name":"x","name":"y"}"#, r#"{"op":"def","on":false,}"#] {
            assert!(parse(body).is_none(), "{body}");
        }
        let existing = vec!["test".to_owned(); 28];
        assert!(update(existing, false, Edit::Defaults(true)).is_err());
    }
}
