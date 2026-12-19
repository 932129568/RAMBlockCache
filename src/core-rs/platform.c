/* V13 read-only filter. Keep WDK allocation, cfg and stats layout in C. */
#ifdef RB_KERNEL_BUILD
#include <fltKernel.h>
#else
#include <stdlib.h>
#endif
#include "../core/cache.h"

rb_engine *rb_v13_create(rb_u64 max_bytes, rb_u32 block_size);
rb_u64 rb_v13_bytes(const rb_engine *engine);

#ifdef RB_KERNEL_BUILD
void *rb_pool_zero(size_t bytes) {
    return ExAllocatePool2(POOL_FLAG_NON_PAGED, bytes, '31bR');
}
void rb_pool_free(void *ptr) {
    ExFreePoolWithTag(ptr, '31bR');
}
#else
/* User-mode fault injection and leak accounting for the same Rust object. */
volatile LONG rb_v13_fail_after = -1;
volatile LONG rb_v13_allocations = 0;
void *rb_pool_zero(size_t bytes) {
    void *p;
    if (rb_v13_fail_after >= 0 && InterlockedDecrement(&rb_v13_fail_after) < 0) return NULL;
    p = calloc(1, bytes);
    if (p) InterlockedIncrement(&rb_v13_allocations);
    return p;
}
void rb_pool_free(void *ptr) {
    InterlockedDecrement(&rb_v13_allocations);
    free(ptr);
}
#endif

rb_engine *rb_engine_create(const rb_config *cfg) {
    return cfg ? rb_v13_create(cfg->max_bytes, cfg->block_size) : NULL;
}
void rb_engine_get_stats(rb_engine *e, rb_stats *stats) {
    /* Port aggregates read traffic separately from per-CPU filter slots. */
    rb_stats empty = {0};
    *stats = empty;
    stats->cur_bytes = rb_v13_bytes(e);
}

/* There is no dirty state. Writes always pass through after revocation.
   The only mutation transition of an admitted V13 stream is permanent. */
size_t rb_engine_flush(rb_engine *e, int force) { (void)e; (void)force; return 0; }
size_t rb_stream_flush(rb_stream *s, int force) { (void)s; (void)force; return 0; }
int rb_stream_has_dirty_range(rb_stream *s, rb_u64 offset, size_t len) {
    (void)s; (void)offset; (void)len;
    return 0;
}
LONG rb_stream_view_mutating(rb_stream *s) { return rb_stream_view_gen(s) != 1; }
