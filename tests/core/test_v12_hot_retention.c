/* In each read-only pair, the only difference is advancing the engine clock.
 * A separate core test interleaves fills with simulated write-through I/O.
 * No file I/O, wall-clock waits or worker threads. */
#include "cache.h"
#include <stdio.h>
#include <string.h>

enum {
    BLOCK_BYTES = 4096,
    CHUNK_BYTES = 16 * BLOCK_BYTES,
    BUDGET_BYTES = 8 * 1024 * 1024,
    WARM_CHUNKS = 102, /* 102 chunks fit below 80%, 103 trigger one batch. */
    EVICT_BATCH = 64,
    HOT_CHUNKS = 16
};

static void pattern(unsigned char *bytes, unsigned chunk, unsigned length)
{
    unsigned i;
    for (i = 0; i < length; ++i)
        bytes[i] = (unsigned char)(chunk * 37u + i * 13u + (i >> 8));
}

/* Both the sparse and dense workloads charge the whole chunk. */
static void fill(rb_stream *stream, unsigned chunk, unsigned length)
{
    unsigned char bytes[CHUNK_BYTES];
    pattern(bytes, chunk, length);
    rb_read_commit_gen(stream, (rb_u64)chunk * CHUNK_BYTES, bytes, length,
                       rb_stream_view_gen(stream));
}

/* Return -1 on bad bytes so a corrupt hit can never count as a miss. */
static int probe(rb_stream *stream, rb_u64 offset, const unsigned char *expected,
                 unsigned length)
{
    unsigned char got[CHUNK_BYTES];
    if (length == 0 || length > sizeof(got)) return -1;
    memset(got, 0xa5, length);
    if (!rb_read_try_cache(stream, offset, got, length))
        return 0;
    if (memcmp(got, expected, length) != 0) {
        fprintf(stderr, "Wrong data at offset %llu\n", (unsigned long long)offset);
        return -1;
    }
    return 1;
}

static int probe_chunk(rb_stream *stream, unsigned chunk, int dense, int verify_all)
{
    /* Include both the single-block and multi-block fast paths. The last
     * range starts inside a block and ends exactly on the chunk boundary. */
    static const unsigned ranges[][2] = {
        {0, BLOCK_BYTES}, {BLOCK_BYTES + 512, 512},
        {0, CHUNK_BYTES}, {CHUNK_BYTES - BLOCK_BYTES - 512, BLOCK_BYTES + 512}
    };
    unsigned char expected[CHUNK_BYTES];
    unsigned start = 0, length = dense ? CHUNK_BYTES : BLOCK_BYTES;
    if (dense && !verify_all) {
        const unsigned *range = ranges[chunk % (sizeof(ranges) / sizeof(ranges[0]))];
        start = range[0];
        length = range[1];
    }
    pattern(expected, chunk, start + length);
    return probe(stream, (rb_u64)chunk * CHUNK_BYTES + start, expected + start, length);
}

/* Keep checks active in optimized builds with NDEBUG. */
#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "FAIL %s line %d: %s\n", mode, __LINE__, #expr); \
    goto cleanup; \
} } while (0)

static int run_case(int advance, int dense)
{
    const char *mode = advance ? "advancing" : "frozen";
    rb_config cfg = {0};
    rb_stats stats = {0};
    rb_engine *engine = NULL;
    rb_stream *stream = NULL;
    const unsigned length = dense ? CHUNK_BYTES : BLOCK_BYTES;
    const unsigned hot_count = dense ? HOT_CHUNKS : 1u;
    unsigned i, pass, survivors = 0, hot = 0, cold = 0;
    int rc = 1;

    cfg.max_bytes = BUDGET_BYTES;
    cfg.block_size = BLOCK_BYTES;
    cfg.tinylfu = 0;
    engine = rb_engine_create(&cfg);
    CHECK(engine != NULL);
    stream = rb_stream_create(engine, 1);
    CHECK(stream != NULL);
    if (advance) {
        CHECK(rb_engine_observe_time(engine, 1000) == 1000);
        CHECK(rb_engine_observe_time(engine, 1124) == 1000);
        CHECK(rb_engine_observe_time(engine, 1125) == 1125);
    }
    for (i = 0; i < WARM_CHUNKS; ++i) fill(stream, i, length);
    rb_engine_get_stats(engine, &stats);
    CHECK(stats.chunk_count == WARM_CHUNKS && stats.evict_bytes == 0);

    /* Chunk 0 is the oldest member of shard 0. With timestamps tied it
     * loses first. A gap > 1 s lets the fast hit update last_access. */
    if (advance) {
        CHECK(rb_engine_observe_time(engine, 3001) == 3001);
        CHECK(rb_engine_observe_time(engine, 800) == 3001);
    }
    for (pass = 0; pass < 8; ++pass)
        for (i = 0; i < hot_count; ++i)
            CHECK(probe_chunk(stream, i, dense, 0) == 1);
    if (advance) CHECK(rb_engine_observe_time(engine, 3002) == 3001);
    fill(stream, WARM_CHUNKS, length);
    rb_engine_get_stats(engine, &stats);
    CHECK(stats.evict_bytes == EVICT_BATCH * CHUNK_BYTES);
    CHECK(stats.chunk_count == WARM_CHUNKS + 1 - EVICT_BATCH);
    CHECK(stats.cur_bytes == stats.chunk_count * CHUNK_BYTES);
    CHECK(stats.dirty_bytes == 0 && stats.lost_dirty_bytes == 0);

    /* No refill during the census. Probe the same hot ranges, then validate
     * every resident byte, including the unrequested parts of dense chunks. */
    for (i = 0; i <= WARM_CHUNKS; ++i) {
        int hit = probe_chunk(stream, i, dense, 0);
        CHECK(hit == 0 || hit == 1);
        if (dense) CHECK(probe_chunk(stream, i, dense, 1) == hit);
        if (i == 0) CHECK(hit == advance);
        if (i < hot_count) hot += (unsigned)hit;
        else if (i < WARM_CHUNKS) cold += (unsigned)hit;
        survivors += (unsigned)hit;
    }
    CHECK(survivors == stats.chunk_count);
    CHECK(advance ? hot == hot_count : hot < hot_count);
    CHECK(cold > 0 && cold < WARM_CHUNKS - hot_count);
    printf("PASS clock=%s hot_hit=%u/%u cold_hit=%u/%u survivors=%u evicted=%u\n",
           mode, hot, hot_count, cold, WARM_CHUNKS - hot_count,
           survivors, WARM_CHUNKS + 1u - survivors);
    rc = 0;
cleanup:
    if (stream) rb_stream_destroy(stream);
    if (engine) rb_engine_destroy(engine);
    return rc;
}

/* Model an outstanding lower read across a write completed to backing memory.
 * This validates core invalidation, not admission of writable V12 handles. */
static int test_write_invalidation(void)
{
    const char *mode = "write-invalidation";
    const rb_u64 edge = CHUNK_BYTES;
    const rb_u64 base = edge - 2 * BLOCK_BYTES;
    const rb_u64 later = ((rb_u64)1 << 32) + 750;
    unsigned char disk[4 * BLOCK_BYTES], delayed[4 * BLOCK_BYTES];
    rb_config cfg = {0};
    rb_engine *engine = NULL;
    rb_stream *stream = NULL;
    rb_stats stats = {0};
    rb_u64 before, after;
    int rc = 1;
    cfg.max_bytes = BUDGET_BYTES;
    cfg.block_size = BLOCK_BYTES;
    engine = rb_engine_create(&cfg);
    CHECK(engine != NULL);
    stream = rb_stream_create(engine, 1);
    CHECK(stream != NULL);
    CHECK(rb_engine_observe_time(engine, later - 2000) == later - 2000);
    pattern(disk, 7, sizeof(disk));
    memcpy(delayed, disk, sizeof(disk));
    before = rb_stream_view_gen(stream);
    rb_read_commit_gen(stream, base, disk, sizeof(disk), before);
    CHECK(probe(stream, base, disk, sizeof(disk)) == 1);

    /* A 1 KiB write across the boundary invalidates two entire 4 KiB
     * blocks, while the outside blocks must stay readable on both sides. */
    memset(disk + 2 * BLOCK_BYTES - 512, 0x6e, 1024);
    rb_stream_invalidate_range(stream, edge - 512, 1024);
    after = rb_stream_view_gen(stream);
    CHECK(after != before);
    CHECK(rb_engine_observe_time(engine, later) == later);
    CHECK(rb_engine_observe_time(engine, later - 2000) == later);
    CHECK(rb_engine_observe_time(engine, later + 124) == later);
    rb_read_commit_gen(stream, base, delayed, sizeof(delayed), before);
    CHECK(probe(stream, base, disk, sizeof(disk)) == 0);
    CHECK(probe(stream, base, disk, BLOCK_BYTES) == 1);
    CHECK(probe(stream, edge - BLOCK_BYTES, disk + BLOCK_BYTES, BLOCK_BYTES) == 0);
    CHECK(probe(stream, edge, disk + 2 * BLOCK_BYTES, BLOCK_BYTES) == 0);
    CHECK(probe(stream, edge + BLOCK_BYTES, disk + 3 * BLOCK_BYTES, BLOCK_BYTES) == 1);

    /* An old completion must also be harmless *after* a current refill. */
    CHECK(rb_engine_observe_time(engine, later + 125) == later + 125);
    rb_read_commit_gen(stream, edge - BLOCK_BYTES, disk + BLOCK_BYTES, 2 * BLOCK_BYTES, after);
    rb_read_commit_gen(stream, base, delayed, sizeof(delayed), before);
    CHECK(probe(stream, base, disk, sizeof(disk)) == 1);
    rb_engine_get_stats(engine, &stats);
    CHECK(stats.chunk_count == 2 && stats.dirty_bytes == 0 && stats.lost_dirty_bytes == 0);
    puts("PASS cross-chunk invalidation, delayed fills and 64-bit monotonic time");
    rc = 0;
cleanup:
    if (stream) rb_stream_destroy(stream);
    if (engine) rb_engine_destroy(engine);
    return rc;
}

int main(void)
{
    int failures = run_case(0, 0);
    failures += run_case(1, 0);
    failures += run_case(0, 1);
    failures += run_case(1, 1);
    failures += test_write_invalidation();
    return failures != 0;
}
