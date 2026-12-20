/* Execute the very same COFF cache engine used by the filter, with a
 * fault-injectable allocator. Every successful read must match the backing bytes. */
#include "cache.h"
#include "../../src/minifilter/rb_read_delivery.h"
#include <stdio.h>
#include <string.h>
#include <process.h>
#define BLOCK 4096u
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #expr); return 1; } } while (0)

/* Run the production MDL ownership code with deterministic WDK substitutes.
 * Raised exceptions model a failed user probe without touching user pages. */
typedef struct MockMdl {
    struct MockMdl *Next;
    PVOID address;
    ULONG length;
    int locked;
} *PMDL;
static struct MockMdl allocated;
static int fail_at, allocs, locks, unlocks, frees, bad_mdl;
static PMDL mock_allocate(PVOID address, ULONG length) {
    if (fail_at == 1) return NULL;
    ++allocs;
    allocated.address = address;
    allocated.length = length;
    return &allocated;
}
static void mock_probe(PMDL m) {
    if (fail_at == 2) RaiseException(0xE0010001, 0, 0, NULL);
    if (m != &allocated || m->locked) ++bad_mdl;
    m->locked = 1;
    ++locks;
}
static void mock_unlock(PMDL m) {
    if (m != &allocated || !m->locked) ++bad_mdl;
    m->locked = 0;
    ++unlocks;
}
static void mock_free(PMDL m) {
    if (m != &allocated || m->locked) ++bad_mdl;
    ++frees;
}
#define IoAllocateMdl(p,n,s,q,i) mock_allocate(p,n)
#define MmProbeAndLockPages(m,mode,op) mock_probe(m)
#define MmGetMdlByteCount(m) ((m)->length)
#define MmGetSystemAddressForMdlSafe(m,p) (fail_at == 3 ? NULL : (m)->address)
#define MmUnlockPages(m) mock_unlock(m)
#define IoFreeMdl(m) mock_free(m)
#include "../../src/minifilter/rb_read_target.h"
#undef IoAllocateMdl
#undef MmProbeAndLockPages
#undef MmGetMdlByteCount
#undef MmGetSystemAddressForMdlSafe
#undef MmUnlockPages
#undef IoFreeMdl

static int check_target(void) {
    unsigned char user[BLOCK], stage[BLOCK];
    struct MockMdl original = { NULL, user, BLOCK, 1 };
    volatile LONG pins = 0;
    RB_READ_TARGET target;
    CHECK(!RbAcquireReadTarget(&target, NULL, user, BLOCK, FALSE, &pins));
    CHECK(!RbAcquireReadTarget(&target, &original, user, BLOCK + 1, TRUE, &pins));
    original.Next = &original;
    CHECK(!RbAcquireReadTarget(&target, &original, user, BLOCK, TRUE, &pins));
    original.Next = NULL;
    CHECK(RbAcquireReadTarget(&target, &original, user, BLOCK, FALSE, &pins));
    RbReleaseReadTarget(&target, &pins);
    CHECK(!allocs && !unlocks && !frees && original.locked);
    for (fail_at = 1; fail_at <= 3; ++fail_at) {
        CHECK(!RbAcquireReadTarget(&target, NULL, user, BLOCK, TRUE, &pins));
        CHECK(!target.Mapping && !target.Owned && !pins);
        CHECK(locks == unlocks && allocs == frees && !bad_mdl);
    }
    CHECK(allocs == 2 && locks == 1);
    fail_at = 0;
    memset(stage, 0x42, BLOCK);
    for (int i = 0; i < 1200; ++i) {
        CHECK(RbAcquireReadTarget(&target, NULL, user, BLOCK, TRUE, &pins));
        CHECK(pins == 1 && target.Mapping == user);
        /* Drain, cancel, partial completion, and successful completion. */
        if (i % 4 != 0)
            RbDeliverPrivateRead(target.Mapping, stage, BLOCK, i % 4 == 2 ? 1 : BLOCK, i % 4 != 1, 0);
        RbReleaseReadTarget(&target, &pins);
        CHECK(!target.Mapping && !target.Owned && !pins);
        RbReleaseReadTarget(&target, &pins); /* final fill cleanup */
        CHECK(locks == unlocks && allocs == frees && !bad_mdl && !pins);
    }
    CHECK(locks == 1201 && allocs == 1202);
    puts("PASS V13 read targets: borrowed, probe faults, map failure, 1200 completions");
    return 0;
}
extern volatile LONG rb_v13_fail_after, rb_v13_allocations;
extern rb_u64 rb_v13_reclaim(rb_engine *);
static unsigned char disk[32 * BLOCK], scratch[32 * BLOCK];
static rb_stream *shared;
static rb_engine *engine;
static LONG hits;
static unsigned __stdcall close_replay(void *arg) {
    unsigned char expected[BLOCK], result[BLOCK];
    memset(expected, (int)(uintptr_t)arg, BLOCK);
    for (int round = 0; round < 512; ++round) {
        rb_stream *s = rb_stream_create(engine, 9);
        CHECK(s);
        /* All threads reuse one file ID; their buffer contents differ. */
        CHECK(!rb_read_try_cache(s, 0, result, BLOCK));
        rb_read_commit_gen(s, 0, expected, BLOCK, rb_stream_view_gen(s));
        if (rb_read_try_cache(s, 0, result, BLOCK)) CHECK(!memcmp(expected, result, BLOCK));
        rb_stream_destroy(s);
        if ((round & 7) == 0) rb_v13_reclaim(engine);
    }
    return 0;
}
static int check_delivery(void) {
    unsigned char user[BLOCK + 2], private_data[BLOCK];
    memset(user, 0x77, sizeof user);
    memset(private_data, 0x11, BLOCK);
    CHECK(RbDeliverPrivateRead(user + 1, private_data, BLOCK, 5, 1, 0) == RbDeliveryNoFill);
    CHECK(user[0] == 0x77 && user[1] == 0x11 && user[5] == 0x11 && user[6] == 0x77);
    CHECK(RbDeliverPrivateRead(user + 1, private_data, BLOCK, BLOCK + 1, 1, 0) == RbDeliveryInvalid);
    CHECK(RbDeliverPrivateRead(user + 1, private_data, BLOCK, BLOCK, 0, 0) == RbDeliveryNoFill);
    CHECK(user[6] == 0x77);
    CHECK(RbDeliverPrivateRead(user + 1, private_data, BLOCK, 7, 0, 1) == RbDeliveryNoFill);
    CHECK(user[7] == 0x11 && user[8] == 0x77);
    CHECK(RbDeliverPrivateRead(user + 1, private_data, BLOCK, BLOCK, 1, 0) == RbDeliveryCanFill);
    CHECK(!memcmp(user + 1, private_data, BLOCK) && user[0] == 0x77 && user[BLOCK + 1] == 0x77);
    memset(user + 1, 0x44, BLOCK);
    rb_read_commit_gen(shared, 0, private_data, BLOCK, rb_stream_view_gen(shared));
    CHECK(rb_read_try_cache(shared, 0, scratch, BLOCK));
    CHECK(!memcmp(scratch, private_data, BLOCK));
    return 0;
}
static unsigned __stdcall replay(void *arg) {
    unsigned char buf[2 * BLOCK];
    unsigned seed = (unsigned)(uintptr_t)arg;
    for (unsigned i = 0; i < 4000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        unsigned offset = ((seed >> 16) % 30) * BLOCK;
        unsigned prefix = seed % BLOCK;
        rb_engine_observe_time(engine, i);
        rb_read_commit_gen(shared, offset, disk + offset, 2 * BLOCK, rb_stream_view_gen(shared));
        if (rb_read_try_cache(shared, offset + prefix, buf, BLOCK + 1)) {
            CHECK(memcmp(buf, disk + offset + prefix, BLOCK + 1) == 0);
            InterlockedIncrement(&hits);
        }
        if ((i % 251) == 0) rb_stream_view_gen_bump(shared);
        if ((i % 613) == 0) {
            rb_engine_apply_pressure(engine, RB_PRESSURE_HIGH);
            rb_engine_apply_pressure(engine, RB_PRESSURE_NONE);
        }
    }
    return 0;
}
static rb_u64 used(void) {
    rb_stats stats;
    rb_engine_get_stats(engine, &stats);
    return stats.cur_bytes;
}
int main(void) {
    CHECK(check_target() == 0);
    rb_config cfg = {0};
    HANDLE threads[4];
    DWORD code;
    for (unsigned i = 0; i < sizeof disk; ++i) disk[i] = (unsigned char)(i * 17 + (i / BLOCK) * 31);
    cfg.block_size = BLOCK;
    cfg.max_bytes = 16 * BLOCK;
    for (int i = 0; i < 2; ++i) {
        rb_v13_fail_after = i;
        CHECK(!rb_engine_create(&cfg) && !rb_v13_allocations);
    }
    rb_v13_fail_after = -1;
    engine = rb_engine_create(&cfg);
    CHECK(engine && rb_engine_block_size(engine) == BLOCK);
    rb_v13_fail_after = 0;
    CHECK(!rb_stream_create(engine, 7));
    shared = rb_stream_create(engine, 7);
    CHECK(shared);
    rb_u64 gen = rb_stream_view_gen(shared);
    for (int i = 0; i < 2; ++i) {
        rb_v13_fail_after = i;
        rb_read_commit_gen(shared, 0, disk, BLOCK, gen);
        CHECK(!used() && !rb_read_try_cache(shared, 0, scratch, BLOCK));
    }
    rb_read_commit_gen(shared, UINT64_MAX - 15, disk, BLOCK, gen);
    rb_read_commit_gen(shared, 1, disk, BLOCK, gen);
    rb_read_commit_gen(shared, 0, disk, BLOCK - 1, gen);
    CHECK(!used());
    rb_engine_set_dynamic_limit(engine, 2 * BLOCK);
    rb_read_commit_gen(shared, 0, disk, sizeof disk, gen);
    CHECK(used() == 2 * BLOCK);
    rb_engine_set_dynamic_limit(engine, 0);
    CHECK(rb_engine_apply_pressure(engine, RB_PRESSURE_HIGH) == 2 * BLOCK);
    rb_read_commit_gen(shared, 0, disk, BLOCK, gen);
    CHECK(!used());
    rb_engine_apply_pressure(engine, RB_PRESSURE_NONE);
    rb_read_commit_gen(shared, 0, disk, 16 * BLOCK, gen);
    CHECK(used() == cfg.max_bytes);
    CHECK(rb_read_try_cache(shared, 63, scratch, 16 * BLOCK - 63));
    CHECK(!memcmp(scratch, disk + 63, 16 * BLOCK - 63));
    CHECK(!rb_read_try_cache(shared, 1, scratch, 16 * BLOCK));
    CHECK(!rb_read_try_cache(shared, UINT64_MAX, scratch, BLOCK));
    rb_engine_observe_time(engine, 10);
    CHECK(rb_read_try_cache(shared, 0, scratch, BLOCK));
    rb_read_commit_gen(shared, 16 * BLOCK, disk + 16 * BLOCK, BLOCK, gen);
    CHECK(rb_read_try_cache(shared, 0, scratch, BLOCK));
    CHECK(!rb_read_try_cache(shared, 4 * BLOCK, scratch, BLOCK));
    CHECK(rb_read_try_cache(shared, 16 * BLOCK, scratch, BLOCK));
    CHECK(!memcmp(scratch, disk + 16 * BLOCK, BLOCK));
    /* A long scan recycling the same set must not evict every hot block. */
    for (unsigned i = 20; i < 100; i += 4)
        rb_read_commit_gen(shared, i * BLOCK, disk, BLOCK, gen);
    CHECK(rb_read_try_cache(shared, 0, scratch, BLOCK));
    CHECK(!memcmp(scratch, disk, BLOCK));
    for (unsigned i = 100; i < 700; i += 4)
        rb_read_commit_gen(shared, i * BLOCK, disk, BLOCK, gen);
    CHECK(!rb_read_try_cache(shared, 0, scratch, BLOCK));
    rb_stream_view_gen_bump(shared);
    CHECK(!rb_read_try_cache(shared, 0, scratch, BLOCK));
    rb_read_commit_gen(shared, 0, disk, BLOCK, gen);
    CHECK(!rb_read_try_cache(shared, 0, scratch, BLOCK));
    rb_stream_destroy(shared);
    CHECK(used() == cfg.max_bytes);
    shared = rb_stream_create(engine, 7);
    CHECK(shared && !rb_read_try_cache(shared, 0, scratch, BLOCK));
    CHECK(rb_v13_reclaim(engine) == cfg.max_bytes && !used());
    CHECK(check_delivery() == 0);
    CHECK(rb_v13_reclaim(engine) == 0 && used() == BLOCK);
    rb_stream_view_gen_bump(shared);
    for (uintptr_t i = 0; i < 4; ++i) {
        threads[i] = (HANDLE)_beginthreadex(NULL, 0, replay, (void *)(i + 1), 0, NULL);
        CHECK(threads[i]);
    }
    for (int i = 0; i < 4; ++i) {
        CHECK(WaitForSingleObject(threads[i], 30000) == WAIT_OBJECT_0);
        CHECK(GetExitCodeThread(threads[i], &code) && !code);
        CloseHandle(threads[i]);
    }
    CHECK(hits > 0 && used() <= cfg.max_bytes);
    rb_stream_destroy(shared);
    for (unsigned i = 0; i < 4; ++i) {
        threads[i] = (HANDLE)_beginthreadex(NULL, 0, close_replay, (void *)(uintptr_t)(i + 1), 0, NULL);
        CHECK(threads[i]);
    }
    for (int i = 0; i < 4; ++i) {
        CHECK(WaitForSingleObject(threads[i], 30000) == WAIT_OBJECT_0);
        CHECK(GetExitCodeThread(threads[i], &code) && !code);
        CloseHandle(threads[i]);
    }
    rb_v13_reclaim(engine);
    CHECK(!used());
    rb_stream *owners[64];
    for (int i = 0; i < 64; ++i) CHECK((owners[i] = rb_stream_create(engine, 1)) != NULL);
    CHECK(!rb_stream_create(engine, 1));
    for (int i = 0; i < 64; ++i) rb_stream_destroy(owners[i]);
    rb_engine_destroy(engine);
    CHECK(!rb_v13_allocations);
    /* Exercise the entire 512-group address range without filling 2 GiB. */
    cfg.max_bytes = 2048ULL << 20;
    engine = rb_engine_create(&cfg);
    CHECK(engine);
    shared = rb_stream_create(engine, 9);
    CHECK(shared);
    for (unsigned i = 0; i < 512; i += 17) {
        rb_u64 off = (rb_u64)i << 20;
        rb_read_commit_gen(shared, off, disk, BLOCK, rb_stream_view_gen(shared));
        CHECK(rb_read_try_cache(shared, off, scratch, BLOCK));
        CHECK(!memcmp(scratch, disk, BLOCK));
    }
    rb_stream_destroy(shared);
    CHECK(used() > 0);
    for (int i = 0; i < 128; ++i) rb_v13_reclaim(engine);
    CHECK(!used());
    rb_engine_destroy(engine);
    CHECK(!rb_v13_allocations);
    printf("PASS v13_cache events=16000 closes=2048 delivery=ok hits=%ld outstanding=0\n", hits);
    return 0;
}
