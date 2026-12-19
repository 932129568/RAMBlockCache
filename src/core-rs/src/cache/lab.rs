//! A single-threaded owning handle for the offline cache replay CLI.
//! This module and its user-mode allocator are absent from the driver.
use super::*;
use core::ptr::NonNull;

unsafe extern "C" {
    fn calloc(count: usize, size: usize) -> *mut u8;
    fn free(p: *mut u8);
}

#[unsafe(export_name = "rb_pool_zero")]
unsafe extern "C" fn allocate(bytes: usize) -> *mut u8 {
    unsafe { calloc(1, bytes) }
}

#[unsafe(export_name = "rb_pool_free")]
unsafe extern "C" fn release(ptr: *mut u8) {
    unsafe { free(ptr) }
}

pub struct Replay {
    engine: NonNull<Engine>,
    stream: NonNull<Stream>,
}

impl Replay {
    pub fn new(bytes: u64) -> Option<Self> {
        // SAFETY: the allocator above is active for this binary. All handles
        // stay private and are destroyed in the reverse order of creation.
        unsafe {
            let engine = NonNull::new(rb_v13_create(bytes, 4096))?;
            let Some(stream) = NonNull::new(rb_stream_create(engine.as_ptr(), 1)) else {
                rb_engine_destroy(engine.as_ptr());
                return None;
            };
            Some(Self { engine, stream })
        }
    }

    pub fn read(&mut self, offset: u64, scratch: &mut [u8], tick: u64) -> bool {
        // SAFETY: the unique borrow keeps both objects live. Scratch is
        // writable for the exact length passed to the filter entry point.
        unsafe {
            rb_engine_observe_time(self.engine.as_ref(), tick);
            rb_read_try_cache(self.stream.as_ref(), offset, scratch.as_mut_ptr(), scratch.len()) != 0
        }
    }

    pub fn generation(&self) -> u64 {
        unsafe { rb_stream_view_gen(self.stream.as_ref()) }
    }

    pub fn revoke(&mut self) {
        unsafe { rb_stream_view_gen_bump(self.stream.as_ref()) }
    }

    pub fn fill(&mut self, offset: u64, data: &[u8], generation: u64) {
        // SAFETY: the input slice remains live throughout the synchronous copy.
        unsafe {
            rb_read_commit_gen(self.stream.as_ref(), offset, data.as_ptr(), data.len(), generation);
        }
    }

    pub fn trim(&mut self) -> u64 {
        unsafe { rb_engine_apply_pressure(self.engine.as_ref(), 2) }
    }
}

impl Drop for Replay {
    fn drop(&mut self) {
        unsafe {
            rb_stream_destroy(self.stream.as_ptr());
            rb_engine_destroy(self.engine.as_ptr());
        }
    }
}
