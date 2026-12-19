/* Execute the very same COFF cache engine used by the filter, with a
 * fault-injectable allocator. Every successful read must match the backing bytes. */
#include "cache.h"
#include <stdio.h>
#include <string.h>
#include <process.h>
#define BLOCK 4096u
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #expr); return 1; } } while (0)
extern volatile LONG rb_v13_fail_after, rb_v13_allocations;
static unsigned char disk[32 * BLOCK], scratch[32 * BLOCK];
static rb_stream *shared;
static rb_engine *engine;
static LONG hits;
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
    CHECK(!used());
    shared = rb_stream_create(engine, 7);
    CHECK(shared && !rb_read_try_cache(shared, 0, scratch, BLOCK));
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
    CHECK(!used());
    rb_engine_destroy(engine);
    CHECK(!rb_v13_allocations);
    printf("PASS v13_cache events=16000 hits=%ld outstanding=0\n", hits);
    return 0;
}
