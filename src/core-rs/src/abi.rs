//! C interface declared in src/core/read_plan.h. No Rust layout crosses it.
use crate::read_plan::{chunk, full_blocks};

#[unsafe(no_mangle)]
pub extern "C" fn rb_read_plan_chunk(offset: u64, remaining: usize) -> usize {
    chunk(offset, remaining)
}

/// # Safety
/// A non-null prefix must point to an aligned, writable size_t exclusively
/// accessible for this call. The caller retains ownership.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn rb_read_full_blocks(
    offset: u64,
    length: usize,
    block_size: u32,
    prefix: *mut usize,
) -> usize {
    if prefix.is_null() {
        return 0;
    }
    let (leading, covered) = full_blocks(offset, length, block_size)
        .map_or((0, 0), |range| (range.prefix, range.length));
    // SAFETY: the non-null output slot is valid by the caller contract above.
    unsafe { prefix.write(leading) };
    covered
}

#[unsafe(no_mangle)]
pub extern "C" fn rb_read_has_full_block(offset: u64, length: usize, block_size: u32) -> i32 {
    i32::from(full_blocks(offset, length, block_size).is_some())
}
