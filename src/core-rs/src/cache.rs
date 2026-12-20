//! Read-only FltMgr cache. Stream cleanup is ordered after the final FltMgr
//! reference (including deferred fills). Engine cleanup follows unregister.
//! No request waits for another request or takes a lock across filesystem I/O.
use core::cell::UnsafeCell;
use core::ptr::{copy_nonoverlapping, null_mut};
use core::sync::atomic::{AtomicBool, AtomicPtr, AtomicU64, AtomicU8, Ordering::*};

unsafe extern "C" {
    // Zeroed, naturally aligned nonpaged storage. The test host uses calloc.
    fn rb_pool_zero(bytes: usize) -> *mut u8;
    fn rb_pool_free(ptr: *mut u8);
}

const WAYS: usize = 4;
const GROUP: usize = 256;
const MAX_SETS: usize = 131072;
const STREAMS: usize = 64; // RB_FLT_STREAM_LIMIT in rb_flt_common.h
const SWEEP_GROUPS: usize = 4;

#[cfg(feature = "replay")]
pub mod lab;

struct Entry {
    owner: u64,
    generation: u64,
    block: u64,
    last: u64,
    data: *mut u8,
}

struct Set {
    busy: AtomicBool,
    replacements: AtomicU8,
    entries: UnsafeCell<[Entry; WAYS]>,
}

// SAFETY: entries and every buffer they own are accessed only inside with_set.
// The lock is never held by a suspended caller awaiting another cache lock.
unsafe impl Sync for Set {}

impl Set {
    // Millisecond timestamps alone tie on burst reads. Preserve local order
    // without adding a global cache-line write to every hit.
    fn next_stamp(ways: &[Entry; WAYS], clock: u64) -> u64 {
        ways.iter().fold(clock, |n, w| n.max(w.last)).saturating_add(1)
    }

    fn with_set<R>(&self, f: impl FnOnce(&mut [Entry; WAYS]) -> R) -> Option<R> {
        self.busy.compare_exchange(false, true, Acquire, Relaxed).ok()?;
        // SAFETY: the successful CAS grants exclusive access until Release.
        let result = f(unsafe { &mut *self.entries.get() });
        self.busy.store(false, Release);
        Some(result)
    }
}

struct Engine {
    shift: u32,
    sets: usize,
    groups: *mut AtomicPtr<Set>,
    next: AtomicU64,
    live: [AtomicU64; STREAMS],
    cursor: AtomicU64,
    bytes: AtomicU64,
    limit: AtomicU64,
    tick: AtomicU64,
    pressure: AtomicBool,
}

struct Stream {
    engine: *const Engine,
    owner: u64,
    generation: AtomicU64,
}

// Invariants for these private types: a stream holds its engine alive, groups
// live until engine shutdown, and all mutable fields use atomics or Set::busy.
unsafe impl Sync for Engine {}
unsafe impl Sync for Stream {}

impl Engine {
    fn live_owner(&self, id: u64) -> &AtomicU64 {
        &self.live[id as usize & (STREAMS - 1)]
    }

    fn retired(&self, id: u64) -> bool {
        self.live_owner(id).load(Acquire) != id
    }

    fn size(&self) -> usize {
        1 << self.shift
    }

    fn group(&self, n: usize, create: bool) -> *mut Set {
        if n >= self.sets.div_ceil(GROUP) {
            return null_mut();
        }
        // SAFETY: allocated once with precisely the number of groups above.
        let cell = unsafe { &*self.groups.add(n) };
        let old = cell.load(Acquire);
        if !old.is_null() || !create {
            return old;
        }
        // All fields of Set and Entry have a valid zero representation.
        let page = unsafe { rb_pool_zero(GROUP.min(self.sets) * size_of::<Set>()) }.cast::<Set>();
        if page.is_null() {
            return page;
        }
        match cell.compare_exchange(null_mut(), page, AcqRel, Acquire) {
            Ok(_) => page,
            Err(other) => {
                unsafe { rb_pool_free(page.cast()) };
                other
            }
        }
    }

    fn locate(&self, owner: u64, block: u64, fill: bool) -> Option<&Set> {
        // Stripe sequential blocks evenly. Hash the stream independently.
        let index = (block ^ owner.wrapping_mul(0x9e3779b97f4a7c15)) as usize & (self.sets - 1);
        let n = index / GROUP;
        let ptr = self.group(n, fill);
        if ptr.is_null() {
            return None;
        }
        // SAFETY: index < sets. Groups are immutable allocations after publication.
        Some(unsafe { &*ptr.add(index % GROUP) })
    }

    fn trim(&self, retired_only: bool, destroy: bool) -> u64 {
        let mut freed = 0;
        let count = self.sets.div_ceil(GROUP);
        // A periodic sweep retries busy sets on its next lap. Both count
        // and SWEEP_GROUPS are powers of two. Shutdown visits every group.
        let start = if retired_only {
            self.cursor.fetch_add(SWEEP_GROUPS as u64, Relaxed) as usize & (count - 1)
        } else { 0 };
        let end = if retired_only { count.min(start + SWEEP_GROUPS) } else { count };
        for n in start..end {
            let page = self.group(n, false);
            if page.is_null() {
                continue;
            }
            for i in 0..GROUP.min(self.sets) {
                // SAFETY: sets is a power of two. Large tables have full groups.
                let set = unsafe { &*page.add(i) };
                set.with_set(|ways| {
                    for entry in ways {
                        if !entry.data.is_null() && (!retired_only || self.retired(entry.owner)) {
                            // No aliases escape the set lock.
                            unsafe { rb_pool_free(entry.data) };
                            entry.data = null_mut();
                            entry.owner = 0;
                            freed += self.size() as u64;
                        }
                    }
                });
            }
            if destroy {
                // Engine destruction requires all callbacks to have drained.
                unsafe { rb_pool_free(page.cast()) };
            }
        }
        self.bytes.fetch_sub(freed, Relaxed);
        freed
    }
}

impl Stream {
    fn cache(&self) -> &Engine {
        // SAFETY: the engine outlives all stream references.
        unsafe { &*self.engine }
    }

    fn lookup(&self, offset: u64, target: *mut u8, len: usize) -> bool {
        let e = self.cache();
        let generation = self.generation.load(Acquire);
        let mut done = 0;
        while done < len {
            let at = offset + done as u64;
            let block = at >> e.shift;
            let start = at as usize & (e.size() - 1);
            let count = (len - done).min(e.size() - start);
            let Some(set) = e.locate(self.owner, block, false) else { return false };
            if set.with_set(|ways| {
                let stamp = Set::next_stamp(ways, e.tick.load(Relaxed));
                for entry in ways {
                    if entry.owner == self.owner && entry.generation == generation && entry.block == block {
                        entry.last = stamp;
                        // SAFETY: the caller owns len scratch bytes. The entry
                        // owns one complete block for the entire copy.
                        unsafe { copy_nonoverlapping(entry.data.add(start), target.add(done), count) };
                        return true;
                    }
                }
                false
            }) != Some(true) {
                return false;
            }
            done += count;
        }
        // A miss can leave partial bytes in private scratch, never deliver them.
        self.generation.load(Acquire) == generation && !e.pressure.load(Acquire)
    }

    fn fill(&self, offset: u64, source: *const u8, len: usize, generation: u64) {
        let e = self.cache();
        let mask = e.size() - 1;
        if offset as usize & mask != 0 || len & mask != 0 {
            return;
        }
        let mut done = 0;
        while done < len {
            if generation != self.generation.load(Acquire) || e.pressure.load(Acquire) {
                return;
            }
            let block = (offset + done as u64) >> e.shift;
            let Some(set) = e.locate(self.owner, block, true) else { return };
            set.with_set(|ways| {
                if generation != self.generation.load(Acquire) || e.pressure.load(Acquire) {
                    return;
                }
                let stamp = Set::next_stamp(ways, e.tick.load(Relaxed));
                // Replace same-key entries first, then empty or revoked ways.
                let victim = ways.iter_mut().min_by_key(|w| {
                    let rank = if w.owner == self.owner && w.block == block { 0 }
                        else if w.data.is_null() { 1 }
                        else if e.retired(w.owner) || (w.owner == self.owner && w.generation != generation) { 2 }
                        else { 3 };
                    (rank, w.last)
                });
                let Some(slot) = victim else { return };
                let replacing = !slot.data.is_null() && !e.retired(slot.owner)
                    && !(slot.owner == self.owner && (slot.block == block || slot.generation != generation));
                if slot.data.is_null() {
                    let size = e.size() as u64;
                    if e.bytes.fetch_add(size, Relaxed) + size > e.limit.load(Acquire) {
                        e.bytes.fetch_sub(size, Relaxed);
                        return;
                    }
                    slot.data = unsafe { rb_pool_zero(e.size()) };
                    if slot.data.is_null() {
                        e.bytes.fetch_sub(size, Relaxed);
                        return;
                    }
                }
                // SAFETY: aligned full blocks only, destination exclusively held.
                unsafe { copy_nonoverlapping(source.add(done), slot.data, e.size()) };
                slot.owner = self.owner;
                slot.generation = generation;
                slot.block = block;
                // Bimodal insertion. A scan exceeding capacity recycles one
                // probationary way. Promote hits and one replacement in 32
                // so a changing workload can displace an old working set.
                slot.last = if replacing && set.replacements.fetch_add(1, Relaxed) & 31 != 31 {
                    0
                } else {
                    stamp
                };
            });
            done += e.size();
        }
    }
}

// C ABI. Only handles returned by this module may be used. Non-null input and
// output buffers are disjoint from the cache and valid for len bytes. FltMgr
// holds a stream context reference for each call, including queued completions.
#[unsafe(no_mangle)]
unsafe extern "C" fn rb_v13_create(max: u64, block: u32) -> *mut Engine {
    if !block.is_power_of_two() || !(4096..=65536).contains(&block) {
        return null_mut();
    }
    let capacity = (max >> block.trailing_zeros()) as usize / WAYS;
    if capacity == 0 || capacity > MAX_SETS || !capacity.is_power_of_two() {
        return null_mut();
    }
    let e = unsafe { rb_pool_zero(size_of::<Engine>()) }.cast::<Engine>();
    if e.is_null() {
        return e;
    }
    let groups = unsafe { rb_pool_zero(capacity.div_ceil(GROUP) * size_of::<AtomicPtr<Set>>()) };
    if groups.is_null() {
        unsafe { rb_pool_free(e.cast()) };
        return null_mut();
    }
    // All other atomic fields begin at zero before publication.
    unsafe {
        (*e).shift = block.trailing_zeros();
        (*e).sets = capacity;
        (*e).groups = groups.cast();
        (*e).limit.store(max, Relaxed);
    }
    e
}

#[unsafe(no_mangle)]
unsafe extern "C" fn rb_engine_destroy(e: *mut Engine) {
    if let Some(engine) = unsafe { e.as_ref() } {
        engine.trim(false, true);
        unsafe {
            rb_pool_free(engine.groups.cast());
            rb_pool_free(e.cast());
        }
    }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn rb_stream_create(e: *const Engine, _file: u64) -> *mut Stream {
    let Some(engine) = (unsafe { e.as_ref() }) else { return null_mut() };
    // A reused file-object address must never inherit data from a prior open.
    let mut previous = engine.next.load(Relaxed);
    loop {
        if previous >= u64::MAX / STREAMS as u64 { return null_mut() }
        let next = previous + 1;
        match engine.next.compare_exchange_weak(previous, next, Relaxed, Relaxed) {
            Ok(_) => break,
            Err(current) => previous = current,
        }
    }
    let s = unsafe { rb_pool_zero(size_of::<Stream>()) }.cast::<Stream>();
    if s.is_null() { return s }
    for (index, slot) in engine.live.iter().enumerate() {
        let owner = (previous + 1) * STREAMS as u64 + index as u64;
        if slot.compare_exchange(0, owner, AcqRel, Relaxed).is_ok() {
            unsafe {
                (*s).engine = e;
                (*s).owner = owner;
                (*s).generation.store(1, Relaxed);
            }
            return s;
        }
    }
    unsafe { rb_pool_free(s.cast()) };
    null_mut()
}

#[unsafe(no_mangle)]
unsafe extern "C" fn rb_stream_destroy(s: *mut Stream) {
    if let Some(stream) = unsafe { s.as_ref() } {
        // O(1) context cleanup. Entries contain IDs, never stream pointers.
        // The next owner of this live slot gets a distinct serial.
        stream.cache().live_owner(stream.owner).store(0, Release);
        unsafe { rb_pool_free(s.cast()) };
    }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn rb_stream_view_gen(s: &Stream) -> u64 {
    s.generation.load(Acquire)
}

#[unsafe(no_mangle)]
unsafe extern "C" fn rb_stream_view_gen_bump(s: &Stream) {
    s.generation.fetch_add(1, AcqRel);
}

#[unsafe(no_mangle)]
unsafe extern "C" fn rb_engine_block_size(e: &Engine) -> u32 {
    e.size() as u32
}

#[unsafe(no_mangle)]
unsafe extern "C" fn rb_v13_bytes(e: &Engine) -> u64 {
    e.bytes.load(Relaxed)
}

#[unsafe(no_mangle)]
unsafe extern "C" fn rb_engine_observe_time(e: &Engine, now: u64) -> u64 {
    e.tick.fetch_max(now, Relaxed).max(now)
}

#[unsafe(no_mangle)]
unsafe extern "C" fn rb_engine_set_dynamic_limit(e: &Engine, bytes: u64) {
    let max = (e.sets * WAYS * e.size()) as u64;
    e.limit.store(if bytes == 0 { max } else { max.min(bytes) }, Release);
}

#[unsafe(no_mangle)]
unsafe extern "C" fn rb_engine_apply_pressure(e: &Engine, level: i32) -> u64 {
    e.pressure.store(level >= 2, Release);
    if level >= 2 { e.trim(false, false) } else { 0 }
}

#[unsafe(no_mangle)]
unsafe extern "C" fn rb_v13_reclaim(e: &Engine) -> u64 {
    if e.bytes.load(Relaxed) == 0 { return 0 }
    e.trim(true, false)
}

#[unsafe(no_mangle)]
unsafe extern "C" fn rb_read_try_cache(s: &Stream, offset: u64, buf: *mut u8, len: usize) -> i32 {
    if buf.is_null() || len == 0 || offset.checked_add(len as u64).is_none() {
        return 0;
    }
    i32::from(s.lookup(offset, buf, len))
}

#[unsafe(no_mangle)]
unsafe extern "C" fn rb_read_commit_gen(s: &Stream, offset: u64, buf: *const u8, len: usize, gen_id: u64) {
    if !buf.is_null() && len != 0 && offset.checked_add(len as u64).is_some() {
        s.fill(offset, buf, len, gen_id);
    }
}
