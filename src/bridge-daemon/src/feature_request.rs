//! Strict, flat feature command payloads. Invalid values must never mean "disable".
use std::collections::BTreeMap;

#[derive(Debug, Clone, Copy)]
pub enum Value<'a> {
    Text(&'a str),
    Bool(bool),
    Number(u32),
}

fn quoted<'a>(text: &mut &'a str) -> Option<&'a str> {
    let (value, rest) = text.trim_start().strip_prefix('"')?.split_once('"')?;
    if value.contains('\\') || value.chars().any(char::is_control) { return None; }
    *text = rest;
    Some(value)
}

pub fn fields(body: &str) -> Option<BTreeMap<&str, Value<'_>>> {
    let mut text = body.trim().strip_prefix('{')?.strip_suffix('}')?;
    let mut result = BTreeMap::new();
    loop {
        let key = quoted(&mut text)?;
        text = text.trim_start().strip_prefix(':')?.trim_start();
        let value = if text.starts_with('"') {
            Value::Text(quoted(&mut text)?)
        } else {
            let end = text.find(',').unwrap_or(text.len());
            let token = text[..end].trim_end();
            text = &text[end..];
            match token {
                "true" => Value::Bool(true),
                "false" => Value::Bool(false),
                n if n.bytes().all(|b| b.is_ascii_digit()) && (n == "0" || !n.starts_with('0')) =>
                    Value::Number(n.parse().ok()?),
                _ => return None,
            }
        };
        if result.insert(key, value).is_some() || result.len() > 3 { return None; }
        text = text.trim_start();
        if text.is_empty() { return Some(result); }
        text = text.strip_prefix(',')?;
    }
}

fn switch(value: Value<'_>) -> Option<bool> {
    match value {
        Value::Bool(on) => Some(on),
        Value::Number(n @ 0..=1) => Some(n == 1),
        _ => None,
    }
}

pub fn flag(body: &str) -> Option<(&str, bool)> {
    let mut args = fields(body)?;
    let Value::Text(name) = args.remove("name")? else { return None };
    let on = switch(args.remove("on")?)?;
    args.is_empty().then_some((name, on))
}

#[derive(Debug, PartialEq)]
pub enum L2 { Disable, Enable(char, u32) }

pub fn l2(body: &str) -> Option<L2> {
    let mut args = fields(body)?;
    let enable = match (args.remove("op"), args.remove("enable")) {
        (Some(Value::Text("enable")), None) => true,
        (Some(Value::Text("disable")), None) => false,
        (None, Some(value)) => switch(value)?,
        _ => return None,
    };
    let Value::Text(letter) = args.remove("letter").unwrap_or(Value::Text("")) else { return None };
    let Value::Number(gb @ 1..=128) = args.remove("gb").unwrap_or(Value::Number(32)) else { return None };
    if !args.is_empty() { return None; }
    if !enable { return Some(L2::Disable); }
    if letter.len() != 1 || !letter.as_bytes()[0].is_ascii_alphabetic() { return None; }
    Some(L2::Enable(letter.as_bytes()[0].to_ascii_uppercase() as char, gb))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn explicit_changes_only() {
        assert_eq!(flag(r#"{"name":"HOT","on": false}"#), Some(("HOT", false)));
        assert_eq!(flag(r#"{"on":1,"name":"ETW"}"#), Some(("ETW", true)));
        for bad in [r#"{"name":"HOT"}"#, r#"{"name":"HOT","on":true,"on":false}"#, r#"{"name":"HOT","on":2}"#] {
            assert!(flag(bad).is_none());
        }
        assert_eq!(l2(r#"{"op":"enable","letter":"d","gb":128}"#), Some(L2::Enable('D', 128)));
        assert_eq!(l2(r#"{"op":"disable","letter":"","gb":32}"#), Some(L2::Disable));
        assert_eq!(l2(r#"{"enable":0}"#), Some(L2::Disable));
        for bad in ["{}", r#"{"op":"off"}"#, r#"{"op":"enable","letter":"D","gb":1.5}"#,
                    r#"{"op":"enable","letter":"D","gb":129}"#, r#"{"enable":true,"letter":"DE"}"#] {
            assert!(l2(bad).is_none());
        }
    }
}
