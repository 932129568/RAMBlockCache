/* Compare the V13 Rust exports and the renamed C reference in one process.
 * No driver, volume or elevated privileges are required. */
#include "read_plan.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

#if defined(rb_read_plan_chunk) || defined(rb_read_full_blocks) || defined(rb_read_has_full_block)
#error Rename the C reference object only. This host requires both symbol sets.
#endif

size_t rb_c_read_plan_chunk(uint64_t offset, size_t remaining);
size_t rb_c_read_full_blocks(uint64_t offset, size_t length, uint32_t block_size, size_t *prefix);
int rb_c_read_has_full_block(uint64_t offset, size_t length, uint32_t block_size);

#define COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))
#define SEED UINT64_C(0x135a7e192f40db61)

static uint64_t samples;

static uint64_t next_random(uint64_t *state)
{
    uint64_t x = *state;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    *state = x;
    return x;
}

static void compare_plan(uint64_t offset, size_t length, uint32_t block)
{
    /* Different sentinels catch either implementation skipping the output
     * on a rejected request, including when length and prefix should be zero. */
    size_t c_prefix = SIZE_MAX;
    size_t rust_prefix = SIZE_MAX - 1;
    const size_t c_chunk = rb_c_read_plan_chunk(offset, length);
    const size_t rust_chunk = rb_read_plan_chunk(offset, length);
    const size_t c_full = rb_c_read_full_blocks(offset, length, block, &c_prefix);
    const size_t rust_full = rb_read_full_blocks(offset, length, block, &rust_prefix);
    const int c_has = rb_c_read_has_full_block(offset, length, block);
    const int rust_has = rb_read_has_full_block(offset, length, block);

    /* A maximal slice fits in 32 sub-blocks including the partial first one.
     * Bound the distance before adding to the offset, even at UINT64_MAX. */
    const uint64_t room = UINT64_MAX - offset;
    const uint64_t window = RB_READ_PLAN_MAX_BYTES - offset % RB_READ_PLAN_SUB_SIZE;
    uint64_t expected_chunk = room < window ? room : window;
    size_t expected_prefix = 0;
    size_t expected_full = 0;
    if (expected_chunk > length) expected_chunk = length;

    /* Derive the independent oracle from whole block indices in [start,end).
     * Unlike the C implementation this never aligns by masking byte lengths. */
    if (block && !(block & (block - 1u)) && length <= room) {
        const uint64_t first = offset / block + (offset % block != 0);
        const uint64_t end = (offset + length) / block;
        if (first < end) {
            expected_prefix = (size_t)(first * block - offset);
            expected_full = (size_t)((end - first) * block);
        }
    }

    ++samples;
    if (c_chunk != rust_chunk || rust_chunk != expected_chunk ||
        c_prefix != rust_prefix || rust_prefix != expected_prefix ||
        c_full != rust_full || rust_full != expected_full ||
        c_has != rust_has || rust_has != (expected_full != 0)) {
        fprintf(stderr,
                "FAIL sample=%" PRIu64 " offset=%" PRIu64 " length=%zu block=%" PRIu32 "\n"
                "                 chunk prefix full has\n"
                "C                %zu %zu %zu %d\n"
                "Rust             %zu %zu %zu %d\n"
                "expected         %" PRIu64 " %zu %zu %d\n",
                samples, offset, length, block,
                c_chunk, c_prefix, c_full, c_has,
                rust_chunk, rust_prefix, rust_full, rust_has,
                expected_chunk, expected_prefix, expected_full, expected_full != 0);
        exit(EXIT_FAILURE);
    }
}

int main(void)
{
    /* These exercise the arithmetic API, including non-production geometries.
     * The driver's configuration whitelist is independent. */
    static const uint32_t blocks[] = {
        0, 1, 2, 3, 512, 4095, 4096, 4097, 8192, 12288, 16384, 32768, 65536,
        UINT32_C(0x80000000), UINT32_MAX
    };
    static const size_t edges[] = {
        0, 1, 511, 512, 4095, 4096, 4097, 65535, 65536, 65537,
        RB_READ_PLAN_MAX_BYTES - 1, RB_READ_PLAN_MAX_BYTES, RB_READ_PLAN_MAX_BYTES + 1,
        UINT32_MAX - 1, UINT32_MAX, SIZE_MAX - 1, SIZE_MAX
    };
    uint64_t state = SEED;

    for (size_t i = 0; i < COUNT_OF(blocks); ++i) {
        for (size_t j = 0; j < COUNT_OF(edges); ++j) {
            for (size_t k = 0; k < COUNT_OF(edges); ++k) {
                compare_plan(edges[j], edges[k], blocks[i]);
                compare_plan(UINT64_MAX - edges[j], edges[k], blocks[i]);
            }
        }
    }

    /* Sweep every leading misalignment at each supported cache geometry.
     * Check the exact point where the first complete block fits. */
    for (uint32_t block = 4096; block <= 65536; block *= 2) {
        for (uint32_t skip = 0; skip < block; ++skip) {
            const uint64_t offset = (UINT64_C(1) << 32) + skip;
            const size_t threshold = skip ? 2u * block - skip : block;
            compare_plan(offset, threshold - 1, block);
            compare_plan(offset, threshold, block);
            compare_plan(offset, threshold + 1, block);
        }
    }

    for (size_t i = 0; i < 250000; ++i) {
        const uint64_t offset = next_random(&state);
        const size_t length = (size_t)next_random(&state);
        const uint32_t block = blocks[next_random(&state) % COUNT_OF(blocks)];
        compare_plan(offset, length, block);
        compare_plan(offset, length % (2 * RB_READ_PLAN_MAX_BYTES), block);
    }
    printf("PASS v13_plan_diff samples=%" PRIu64 " seed=0x%" PRIx64 "\n", samples, SEED);
    return EXIT_SUCCESS;
}
