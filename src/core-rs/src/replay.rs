//! Read one file once. Replay its complete 4 KiB blocks against V13 from
//! memory, with no elevated privileges, writes, filter install or app launch.
use rbc_core::lab::Replay;
use std::{env, fs::File, io::{self, Read}};

fn main() -> io::Result<()> {
    let mut args = env::args_os().skip(1);
    let path = args.next().ok_or_else(|| io::Error::other("rbc-replay FILE [MiB]"))?;
    let mib = args.next().map_or(Some(128u64), |s| s.to_str()?.parse().ok())
        .filter(|v| v.is_power_of_two() && *v <= 256)
        .ok_or_else(|| io::Error::other("budget must be a power of two in 1..=256 MiB"))?;
    if args.next().is_some() {
        return Err(io::Error::other("unexpected argument"));
    }
    let file = File::open(path)?;
    let meta = file.metadata()?;
    if !meta.is_file() || !(4096..=256 << 20).contains(&meta.len()) {
        return Err(io::Error::other("expected a regular file of 4 KiB to 256 MiB"));
    }
    let mut bytes = Vec::new();
    file.take(meta.len()).read_to_end(&mut bytes)?;
    if bytes.len() as u64 != meta.len() {
        return Err(io::Error::other("short file read"));
    }
    let mut cache = Replay::new(mib << 20).ok_or_else(|| io::Error::other("cache unavailable"))?;
    let mut scratch = [0; 4096];
    let mut tick = 0;
    let generation = cache.generation();
    let blocks = bytes.len() / 4096;
    for pass in 1..=2 {
        let mut hits = 0;
        for (index, data) in bytes.chunks_exact(4096).enumerate() {
            let off = (index * 4096) as u64;
            tick += 1;
            if cache.read(off, &mut scratch, tick) {
                if pass == 1 || scratch != data {
                    return Err(io::Error::other(format!("false hit at {off}")));
                }
                hits += 1;
            } else {
                cache.fill(off, data, generation);
            }
        }
        if pass == 2 && blocks <= (mib as usize * 256) && hits != blocks {
            return Err(io::Error::other("unexpected eviction within budget"));
        }
        if pass == 2 && blocks > mib as usize * 256 && blocks <= mib as usize * 2048 && hits == 0 {
            return Err(io::Error::other("scan displaced the entire working set"));
        }
        println!("pass={pass} blocks={blocks} verified_hits={hits} tail_bytes={}", bytes.len() % 4096);
    }
    cache.revoke();
    let end = blocks * 4096;
    cache.fill((end - 4096) as u64, &bytes[end - 4096..end], generation);
    if cache.read((end - 4096) as u64, &mut scratch, tick + 1) {
        return Err(io::Error::other("stale fill accepted"));
    }
    let released = cache.trim();
    if released != (end as u64).min(mib << 20) {
        return Err(io::Error::other("cache occupancy mismatch"));
    }
    println!("stale_fill=rejected released_bytes={released}");
    Ok(())
}
