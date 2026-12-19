/*
 * P1-1 验证：>128K 大块读（1MB）warm→cached。
 * 首遍下盘预热（readback 填模拟盘），二遍命中内存且字节一致。
 */
#include "cache.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

static int wb_no(void *u, rb_u64 fid, rb_u64 off, const void *d, size_t n){(void)u;(void)fid;(void)off;(void)d;(void)n;return 0;}
/* 模拟盘：readback 把盘上数据填入 buf */
static unsigned char g_disk[1024*1024];
#ifdef RB_REFILL_TEST_HOOK
static int invalidate_before_refill_lock;

void rb_refill_test_before_lock(rb_stream *stream)
{
    if (invalidate_before_refill_lock) {
        invalidate_before_refill_lock = 0;
        rb_stream_invalidate_range(stream, 0, 4096);
    }
}
#endif

static int rb_disk(void *u, rb_u64 fid, rb_u64 off, void *b, size_t n){
    (void)u;(void)fid;
    if(off+n > sizeof(g_disk)) return -1;
    memcpy(b, g_disk+off, n);
    return 0;
}

static int time_refill(rb_stream *stream, const unsigned char *source, unsigned char *result,
                       size_t length, size_t commit_bytes)
{
    const unsigned passes = 1024;
    rb_u64 generation = rb_stream_view_gen(stream);
    clock_t start = clock();
    for (unsigned pass = 0; pass < passes; ++pass) {
        for (size_t offset = 0; offset < length; offset += commit_bytes) {
            rb_read_commit_gen(stream, offset, source + offset, commit_bytes, generation);
        }
    }
    clock_t elapsed = clock() - start;
    if (elapsed <= 0 || !rb_read_try_cache(stream, 0, result, length) ||
        memcmp(result, source, length) != 0) {
        return 1;
    }
    printf("refill_bytes=%zu passes=%u elapsed_ms=%.3f\n",
           commit_bytes, passes, (double)elapsed * 1000.0 / CLOCKS_PER_SEC);
    return 0;
}

int main(int argc, char **argv){
    rb_config c; memset(&c,0,sizeof(c));
    c.max_bytes = 256ull*1024*1024;
    c.writeback = wb_no; c.readback = rb_disk; c.block_size = 4096;
    rb_engine *e = rb_engine_create(&c);
    if (!e) { fputs("FAIL: cache engine allocation failed\n", stderr); return EXIT_FAILURE; }
    rb_stream *s = rb_stream_create(e, 1);
    if (!s) { fputs("FAIL: cache stream allocation failed\n", stderr); return EXIT_FAILURE; }

    const size_t SZ = 1024*1024;   /* 1MB > 128K */
    unsigned char *wr = malloc(SZ), *rd = malloc(SZ);
    if (!wr || !rd) { fputs("FAIL: test buffers allocation failed\n", stderr); return EXIT_FAILURE; }
    for(size_t i=0;i<SZ;i++){ wr[i]=(unsigned char)((i*13+7)&0xFF); g_disk[i]=wr[i]; }

    rb_direct_range miss[64]; int mc=0;
    /* 第一遍：全 miss，手动用 readback 回调从模拟盘读入（内核由 FltReadFile 完成） */
    mc=0;
    int r = rb_read(s, 0, rd, SZ, miss, &mc, 64);
    if(r<0){ printf("FAIL: first big read r=%d\n",r); return 1; }
    for(int k=0;k<mc;k++){
        if(rb_disk(NULL, 1, miss[k].offset, rd+miss[k].offset, miss[k].len)!=0){
            printf("FAIL: readback range %d\n",k); return 1;
        }
    }
    if(mc==0){ printf("FAIL: first read should miss\n"); return 1; }
    /* 预热 commit（模拟 PostRead） */
    rb_read_commit(s, 0, rd, SZ);

    /* 校验第一遍读回字节 */
    if(memcmp(rd, wr, SZ)!=0){ printf("FAIL: first readback bytes mismatch\n"); return 1; }

    /* 第二遍：命中内存，盘上数据改为垃圾（验证不读盘） */
    memset(g_disk, 0xEE, SZ);
    mc=0; memset(rd, 0, SZ);
    r = rb_read(s, 0, rd, SZ, miss, &mc, 64);
    if(r<0){ printf("FAIL: second big read r=%d\n",r); return 1; }
    if(mc!=0){ printf("FAIL: second read should hit (mc=%d)\n",mc); return 1; }
    if(memcmp(rd, wr, SZ)!=0){ printf("FAIL: cached big read bytes mismatch\n"); return 1; }
    printf("ok: 1MB big read warm->cached, second pass in-memory, bytes match\n");

    /* Refill already-published, clean chunks and verify the lockless view. */
    for(size_t i=0;i<SZ;i++) wr[i] ^= (unsigned char)(0x5Au + (i >> 16));
    rb_read_commit_gen(s, 0, wr, SZ, rb_stream_view_gen(s));
    memset(rd, 0, SZ);
    if(!rb_read_try_cache(s, 0, rd, SZ) || memcmp(rd, wr, SZ)!=0){
        printf("FAIL: lockless read of refilled chunks did not match\n");
        return 1;
    }
    if (argc == 2 && strcmp(argv[1], "--time-refill") == 0) {
        if (time_refill(s, wr, rd, SZ, 64 * 1024) || time_refill(s, wr, rd, SZ, SZ)) {
            printf("FAIL: timed refill could not be verified\n");
            return 1;
        }
    }
#ifdef RB_REFILL_TEST_HOOK
    /* Simulate invalidation completing after the initial generation check. */
    rb_u64 generation = rb_stream_view_gen(s);
    invalidate_before_refill_lock = 1;
    rb_read_commit_gen(s, 0, wr, 4096, generation);
    if (rb_read_try_cache(s, 0, rd, 4096)) {
        printf("FAIL: invalidated generation was accepted during refill\n");
        return 1;
    }
    rb_read_commit_gen(s, 0, wr, 4096, rb_stream_view_gen(s));
    if (!rb_read_try_cache(s, 0, rd, 4096) || memcmp(wr, rd, 4096) != 0) {
        printf("FAIL: current generation could not refill after invalidation\n");
        return 1;
    }
#endif

    free(wr); free(rd);
    rb_stream_destroy(s); rb_engine_destroy(e);
    printf("test_bigread: PASS\n");
    return 0;
}
