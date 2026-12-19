//! Read geometry shared by the volume filter and the file minifilter.
#![forbid(unsafe_code)]

const SUB_BLOCK: usize = 4096;
const MAX_SUB_BLOCKS: usize = 32;

/// Clip to the window starting at the previous 4 KiB boundary. The end
/// offset must remain representable, including for the final u64 window.
#[inline]
pub fn chunk(offset: u64, remaining: usize) -> usize {
    let within = offset as usize & (SUB_BLOCK - 1);
    let window = MAX_SUB_BLOCKS * SUB_BLOCK - within;
    let available = u64::MAX - offset;
    (remaining.min(window) as u64).min(available) as usize
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Interior {
    pub prefix: usize,
    pub length: usize,
}

/// The fully covered, aligned interior of a read. Geometry validation at
/// this level is mathematical. The driver enforces the cache block list.
#[inline]
pub fn full_blocks(offset: u64, length: usize, block_size: u32) -> Option<Interior> {
    if !block_size.is_power_of_two() || offset.checked_add(length as u64).is_none() {
        return None;
    }
    let mask = (block_size - 1) as usize;
    let prefix = offset.wrapping_neg() as usize & mask;
    let length = length.checked_sub(prefix)? & !mask;
    (length != 0).then_some(Interior { prefix, length })
}
