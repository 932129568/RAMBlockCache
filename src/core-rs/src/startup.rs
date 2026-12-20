//! Offline startup planner for rbprewarm. Residency is a hint, not evidence of
//! physical I/O. Every sample must come from the same executable revision.
#![forbid(unsafe_code)]

use std::cmp::Reverse;
use std::fs::File;
use std::io::{self, Read, Seek, SeekFrom};
use std::path::Path;

const PAGE: u64 = 4096;
const BLOCK: u64 = 64 * 1024;
const MAX_SAMPLE: u64 = 12 << 20;
const USAGE: &str = "rbc-startup EXE BUDGET_MIB SAMPLE1 [SAMPLE2 ...]";

fn invalid(message: &str) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidData, message)
}

struct Span {
    rva: u64,
    raw: u64,
    len: u64,
}

struct Image {
    file_size: u64,
    image_size: u64,
    spans: Vec<Span>,
}

// Only fixed, fully read header arrays are indexed. Widen all PE offsets
// before arithmetic, including values taken from untrusted section tables.
fn word(b: &[u8], i: usize) -> u64 {
    u16::from_le_bytes([b[i], b[i + 1]]) as u64
}

fn dword(b: &[u8], i: usize) -> u64 {
    u32::from_le_bytes([b[i], b[i + 1], b[i + 2], b[i + 3]]) as u64
}

fn parse_image(mut file: impl Read + Seek) -> io::Result<Image> {
    let file_size = file.seek(SeekFrom::End(0))?;
    if file_size > u32::MAX as u64 {
        return Err(invalid("file exceeds the supported PE offset range"));
    }
    file.rewind()?;
    let mut dos = [0; 64];
    file.read_exact(&mut dos)?;
    let nt = dword(&dos, 60);
    if &dos[..2] != b"MZ" || nt < 64 || nt + 24 > file_size {
        return Err(invalid("invalid DOS header"));
    }
    file.seek(SeekFrom::Start(nt))?;
    let mut coff = [0; 24];
    file.read_exact(&mut coff)?;
    let count = word(&coff, 6);
    let optional_len = word(&coff, 20);
    if &coff[..4] != b"PE\0\0" || word(&coff, 4) != 0x8664
        || !(1..=96).contains(&count) || optional_len < 112
    {
        return Err(invalid("expected an x64 PE file"));
    }
    let mut optional = [0; 64];
    file.read_exact(&mut optional)?;
    let image_size = dword(&optional, 56);
    let headers = dword(&optional, 60);
    let table = nt + 24 + optional_len;
    if word(&optional, 0) != 0x20b || table + count * 40 > headers
        || headers > file_size.min(image_size)
    {
        return Err(invalid("invalid PE32+ header bounds"));
    }
    let mut spans = vec![Span { rva: 0, raw: 0, len: headers }];
    let mut image_end = headers;
    let mut raw_intervals = Vec::new();
    file.seek(SeekFrom::Start(table))?;
    for _ in 0..count {
        let mut section = [0; 40];
        file.read_exact(&mut section)?;
        let virtual_len = dword(&section, 8);
        let rva = dword(&section, 12);
        let raw_len = dword(&section, 16);
        let raw = dword(&section, 20);
        let virtual_len = if virtual_len == 0 { raw_len } else { virtual_len };
        if rva < image_end || rva + virtual_len > image_size {
            return Err(invalid("overlapping or out-of-image section"));
        }
        image_end = rva + virtual_len;
        if raw_len == 0 {
            continue;
        }
        if raw < headers || raw + raw_len > file_size {
            return Err(invalid("section outside file"));
        }
        raw_intervals.push((raw, raw + raw_len));
        // Never assign a file offset to zero-filled virtual tails. Conversely,
        // alignment padding on disk contributes no evidence of page use.
        spans.push(Span { rva, raw, len: raw_len.min(virtual_len) });
    }
    raw_intervals.sort_unstable();
    if raw_intervals.windows(2).any(|p| p[0].1 > p[1].0) {
        return Err(invalid("overlapping raw sections"));
    }
    Ok(Image { file_size, image_size, spans })
}

fn decimal(s: &str) -> io::Result<u64> {
    if !s.bytes().all(|c| c.is_ascii_digit()) {
        return Err(invalid("expected an unsigned decimal integer"));
    }
    s.parse().map_err(|_| invalid("missing or out-of-range integer"))
}

// ASCII: SizeOfImage in bytes, then one line of ascending 4 KiB page indices.
fn observe(text: &str, size: u64, counts: &mut [u8]) -> io::Result<()> {
    let mut lines = text.lines();
    if !text.is_ascii() || decimal(lines.next().unwrap_or(""))? != size {
        return Err(invalid("invalid sample or mismatched SizeOfImage"));
    }
    let pages = lines.next().ok_or_else(|| invalid("missing page list"))?;
    if lines.next().is_some() {
        return Err(invalid("unexpected extra sample lines"));
    }
    let mut next = 0;
    for value in pages.split_ascii_whitespace() {
        let page = decimal(value)?;
        if page < next || page >= counts.len() as u64 {
            return Err(invalid("pages must be sorted, unique and inside the image"));
        }
        counts[page as usize] += 1; // one vote per sample, at most 64
        next = page + 1;
    }
    Ok(())
}

fn scores(image: &Image, counts: &[u8]) -> Vec<u64> {
    let mut weights = vec![0; image.file_size.div_ceil(BLOCK) as usize];
    for span in &image.spans {
        let mut pos = 0;
        while pos < span.len {
            let rva = span.rva + pos;
            let raw = span.raw + pos;
            // A 4 KiB image page may straddle two 64 KiB file blocks.
            let bytes = (span.len - pos).min(PAGE - rva % PAGE).min(BLOCK - raw % BLOCK);
            let votes = counts[(rva / PAGE) as usize] as u64;
            // Count only the overlapping bytes. Repeated observations of the
            // same page outweigh equal coverage scattered across runs.
            weights[(raw / BLOCK) as usize] += bytes * votes * votes;
            pos += bytes;
        }
    }
    weights
}

fn merge(blocks: &mut [u64], end: u64) -> Vec<(u64, u64)> {
    blocks.sort_unstable();
    let mut ranges: Vec<(u64, u64)> = Vec::new();
    for &offset in blocks.iter() {
        let bytes = BLOCK.min(end - offset);
        if let Some((start, len)) = ranges.last_mut() {
            if *start + *len == offset {
                *len += bytes;
                continue;
            }
        }
        ranges.push((offset, bytes));
    }
    ranges
}

fn plan(image: &Image, counts: &[u8], budget: u64, max_ranges: usize) -> io::Result<Vec<(u64, u64)>> {
    let mut ranked: Vec<_> = scores(image, counts).into_iter().enumerate()
        .filter(|&(_, weight)| weight > 0)
        .map(|(block, weight)| (Reverse(weight), block as u64 * BLOCK))
        .collect();
    ranked.sort_unstable();
    ranked.truncate((budget / BLOCK) as usize);
    if ranked.is_empty() || max_ranges == 0 {
        return Err(invalid("no usable file-backed pages or insufficient request space"));
    }
    let end = image.spans.iter().map(|s| s.raw + s.len).max().unwrap_or(0);
    loop {
        let mut chosen: Vec<_> = ranked.iter().map(|&(_, offset)| offset).collect();
        let ranges = merge(&mut chosen, end);
        if ranges.len() <= max_ranges {
            return Ok(ranges);
        }
        // Removing one block can eliminate at most one range. Drop the
        // lowest-scoring candidates without bridging unsampled holes.
        ranked.truncate(ranked.len() - (ranges.len() - max_ranges));
    }
}

fn regular(path: &Path) -> io::Result<File> {
    let file = File::open(path)?;
    if !file.metadata()?.is_file() {
        return Err(invalid("expected a regular file"));
    }
    Ok(file)
}

fn main() -> io::Result<()> {
    let mut args = std::env::args_os().skip(1);
    let exe = args.next().ok_or_else(|| invalid(USAGE))?;
    let mib = args.next().and_then(|s| s.into_string().ok()).ok_or_else(|| invalid(USAGE))?;
    let mib = decimal(&mib)?;
    let samples = args.len();
    if !(1..=64).contains(&mib) || !(1..=64).contains(&samples) {
        return Err(invalid("expected 1..64 MiB and 1..64 samples"));
    }
    let path = std::path::absolute(&exe)?;
    let image = parse_image(regular(&path)?)?;
    let mut counts = vec![0; image.image_size.div_ceil(PAGE) as usize];
    for sample in args {
        let mut text = String::new();
        regular(Path::new(&sample))?.take(MAX_SAMPLE + 1).read_to_string(&mut text)?;
        if text.len() as u64 > MAX_SAMPLE {
            return Err(invalid("oversized page sample"));
        }
        observe(&text, image.image_size, &mut counts)?;
    }
    // Allow six bytes per UTF-16 unit for an escaped absolute path, 128
    // bytes for worker envelope and 28 per pair including separators.
    let path_len = path.to_string_lossy().encode_utf16().count();
    let max_ranges = (16384usize - 128).saturating_sub(path_len.saturating_mul(6)) / 28;
    let ranges = plan(&image, &counts, mib << 20, max_ranges)?;
    let requested: u64 = ranges.iter().map(|&(_, len)| len).sum();
    let pairs = ranges.iter().map(|(off, len)| format!("[{off},{len}]"))
        .collect::<Vec<_>>().join(",");
    println!(r#"{{"pack_length":{},"ranges":[{}],"requested_bytes":{},"sample_count":{}}}"#,
        image.file_size, pairs, requested, samples);
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::Cursor;

    fn fixture() -> Vec<u8> {
        let mut bytes = vec![0; 0x21000];
        bytes[..2].copy_from_slice(b"MZ");
        bytes[60] = 64;
        bytes[64..68].copy_from_slice(b"PE\0\0");
        bytes[68..70].copy_from_slice(&0x8664u16.to_le_bytes());
        bytes[70] = 1;
        bytes[84] = 240;
        bytes[88..90].copy_from_slice(&0x20bu16.to_le_bytes());
        for (at, value) in [(144, 0x40000u32), (148, 512), (336, 0x30000),
                            (340, 0x1000), (344, 0x20000), (348, 512)] {
            bytes[at..at + 4].copy_from_slice(&value.to_le_bytes());
        }
        bytes
    }

    #[test]
    fn maps_section_offsets_and_excludes_zero_fill_and_overlay() {
        let image = parse_image(Cursor::new(fixture())).unwrap();
        let mut counts = [0; 64];
        observe("262144\r\n16 33 34\r\n", image.image_size, &mut counts).unwrap();
        assert_eq!(scores(&image, &counts), vec![3584, 512, 0]);
        assert_eq!(plan(&image, &counts, BLOCK, 1).unwrap(), vec![(0, BLOCK)]);
        counts[32] = 1;
        assert_eq!(plan(&image, &counts, 3 * BLOCK, 1).unwrap(), vec![(0, 2 * BLOCK + 512)]);
    }

    #[test]
    fn repeated_pages_win_and_request_limit_preserves_priority() {
        let image = Image { file_size: 5 * BLOCK, image_size: 5 * BLOCK,
            spans: vec![Span { rva: 0, raw: 0, len: 5 * BLOCK }] };
        let mut counts = [0; 80];
        for sample in ["327680\n0 1 32 64", "327680\n32 64", "327680\n64"] {
            observe(sample, image.image_size, &mut counts).unwrap();
        }
        assert_eq!(plan(&image, &counts, 3 * BLOCK, 1).unwrap(), vec![(4 * BLOCK, BLOCK)]);
        assert_eq!(plan(&image, &counts, 2 * BLOCK, 4).unwrap(),
            vec![(2 * BLOCK, BLOCK), (4 * BLOCK, BLOCK)]);
        assert!(plan(&image, &[0; 80], BLOCK, 1).is_err());
    }

    #[test]
    fn rejects_invalid_samples_and_header_offsets() {
        for sample in ["0\n1", "8192\n2", "8192\n1 0", "8192\n0 0", "8192\n-1",
                       "8192\n1\n2", "8192\n99999999999999999999999"] {
            assert!(observe(sample, 8192, &mut [0; 2]).is_err());
        }
        for field in [60, 144, 148, 336, 340, 344, 348] {
            let mut bad = fixture();
            bad[field..field + 4].fill(0xff);
            if field == 144 {
                bad[144..148].fill(0);
            }
            assert!(parse_image(Cursor::new(bad)).is_err());
        }
        assert!(parse_image(Cursor::new(&fixture()[..180])).is_err());
    }
}
