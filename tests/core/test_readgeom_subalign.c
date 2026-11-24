/* [P0-1 只读回归 2026-11-20] rb_read_try_cache 子块掩码的非对齐几何缺陷
 *
 * 被测函数：src/core/cache_read.c:102 rb_read_try_cache()
 * 缺陷形态（当前 HEAD，未修复）——子块范围由 [pos, cend) 两端经 sub_index()
 * 折算成位掩码，两处非对齐边界各错一次：
 *
 *   ① 尾端多取未加载子块（脏数据 / 跨文件数据泄露）：
 *      offset=0, len=B+1 ⇒ cend=B+1 ⇒ si=0, ei=sub_index(B+1)=1 ⇒ mask=0x0001。
 *      若只有 sub0 已加载，mask 检查 0x0001==0x0001 通过，随后
 *      memcpy(out, c->data, cend-pos) 拷 B+1 字节 —— 第 B 字节取自【从未加载】
 *      的 sub1 区，不是盘上真值。函数返回 1，调用方（驱动快路径）据此把脏数据
 *      直接交付给应用。
 *
 *   ② 整 chunk 尾端回绕成 0（假 MISS）：
 *      offset=0, len=chunk ⇒ cend=chunk ⇒ ei=sub_index(chunk)=0
 *      （chunk & chunk_mask == 0）⇒ ei<=si 成立 ⇒ 落到 :130 防御分支
 *      `if(ei<=si){ chunk_unref(eng,c); return 0; }` ⇒ 16 子块全加载也恒返回 0，
 *      快路径对该几何永久失效（每次都退回 worker 整段重拷）。
 *
 * 【V0-3 的几何：泄露规模到底有多大】
 *   len = 2B-1 ⇒ cend = 2B-1 ⇒ cend-1 = 2B-2 落在 sub1 内 ⇒ memcpy 拷出
 *   [0, 2B-2] 共 2B-1 字节，其中 sub0 的 B 字节是真值，剩下的
 *   **[B, 2B-2] 共 (2B-1)-B = B-1 字节**全部来自未加载的 sub1。
 *
 *   ⚠ 上界是 **B-1**，不是 B。一般式：cend = ei*B + r（r = cend mod B），
 *   mask 只覆盖到 sub(ei-1)，memcpy 却拷到 cend-1；当 1 <= r <= B-1 时越界
 *   取用 r 字节，**r 的最大值就是 B-1**（r==0 时 cend 正落子块边界，
 *   ei 与掩码自洽，不越界）。所以：
 *       4K 块 → 最多 4,095 B；16K 块 → 16,383 B；64K 块 → **65,535 B（≈64 KiB）**。
 *   初版只跑 len=B+1，现场看起来"只错 1 个字节"，那是用例的裁剪，不是缺陷规模。
 *   要把"≈64 KB 跨文件数据"这句话钉住，就必须跑 len=2B-1 且用 64K 块。
 *
 * 【断言口径】按「正确行为」断言，不按「bug 存在」断言：
 *   V0-1 正确行为 = 返回 0（正确回退），或 返回 1 且【逐字节】等于盘上真值；
 *        返回 1 且有任一字节与盘上真值不符 ⇒ FAIL。
 *   V0-2 正确行为 = 返回 1（16 子块全加载，整 chunk 必命中）；返回 0 ⇒ FAIL。
 *   V0-3 同 V0-1（len=2B-1），额外把越界字节数（leaked_bytes）与首/末越界偏移
 *        打印出来，作为「泄露规模 = B-1」的直接证据。
 * 所以 P0-1 未修复时本用例预期 FAIL；修复后应转 PASS。禁止为了让本用例变绿
 * 去改 src/core/（会把「验证旧代码」变成「验证改后代码」，失去回归意义）。
 *
 * 【口径一：`0x00` 不等于「安全」——判 FAIL 时不许特殊对待】
 *   release 构建下越界字节读出来是 0x00，**只因为新建 slab 恰好来自零页**
 *   （cache.c:60 slab_get 不做清零）。生产上 slab 会复用，同一个位置是
 *   **上一使用者/上一份文件/上一段偏移的残留**。所以本文件的判定逻辑里
 *   `out[i] != disk[i]` 一视同仁：不写 `if (got == 0) continue;`，
 *   也不把 0x00 归到"无害"分支——把 0x00 当安全，等于把"这台机器刚好有零页"
 *   当成"这个缺陷不存在"。
 *
 * 【口径二：必须排除"残留值碰巧相等"——这是可证伪设计，不是概率论证】
 *   V0-1 每次都跑两趟：第二趟先把盘上 disk[B] 异或 0xFF（want 从 0x0B 变 0xF4）
 *   再调一次。cache 里没有 sub1 的副本，正确实现要么 MISS、要么从盘重取；
 *   旧实现两次都返回 1 且 out[B] 恒为 0x00（不随盘变）。
 *   ⇒ 至少有一趟的 out[B] 必然 ≠ 当时的盘上真值，**与残留字节具体是多少无关**。
 *   这条推理不依赖"0x00 很特殊"，换成任何残留值都成立；V0-3 把同一手法用在
 *   整段 B-1 字节上（逐字节比对，不抽样）。
 *
 * 【口径三：poison 构建（三个月后仍能复现）】
 *   ASan 抓不到「在自己的堆分配内读未初始化字节」——这类读语义上有边界、
 *   物理上不越界，Redzone 永远不会响。只有 poison 构建能把它变成确定值。
 *   cache.c:62 的 `RB_POISON_NEW_CHUNKS` 是**仓库既有选项**（不是本 TU 新加的），
 *   复现命令（三步，在仓库根执行）：
 *     1) 建 obj 目录（cl 不会自建）：
 *        mkdir tests\core\build\poison
 *     2) 编译（与 release 只差一个 /D，-Target core 的 flags 见 manifest）：
 *        cl /nologo /O2 /W4 /utf-8 /DRB_POISON_NEW_CHUNKS=1 /Isrc\core /Itests\core ^
 *           tests\core\test_readgeom_subalign.c src\core\cache.c src\core\cache_stats.c ^
 *           src\core\cache_read.c src\core\cache_write.c src\core\cache_flush.c ^
 *           src\core\cache_evict.c /Fe:tests\core\build\test_readgeom_subalign_poison.exe ^
 *           /Fo:tests\core\build\poison\        (先跑 vcvars64.bat 或 . build\paths.ps1; Set-ToolchainEnv 'user')
 *     3) 运行：
 *        tests\core\build\test_readgeom_subalign_poison.exe
 *   预期差异只有 got 值：release 下 0x00，poison 下 **0xA5**（cache.c:63 的填充值）；
 *   其余每一行（含 leaked_bytes、first_bad_off）必须逐字相同。若不同，说明
 *   越界读的不是新 chunk 的 data 区，结论就要重判。
 *
 * 【构造前提的自我验证】V0-1/V0-3 依赖「只加载 sub0」这一现场。本 TU 直接
 * 观测 chunk->loaded（cache_internal.h 只读访问，与 test_geom.c 的 tg_nfree
 * 同一手法），实测值随判定行一起打印；若不是 0x0001 则本用例判定为
 * 「构造不成立」而非「被测函数有问题」——不硬凑、不伪造。
 *
 * 【盘上真值模型】本 TU 自带 disk[8MB] 充当物理盘：readback 从 disk 取数，
 * 回填进 cache 的字节即 disk 的副本；因此 disk[off] 就是 off 处唯一的真值。
 * 8MB 足够 64K 块的一整个 chunk（16 × 64K = 1MB）。
 *
 * 编译：与 tests/core 其余回归宿主同一套（build/sources.manifest.json
 * targets.core.compile.release|asan + engineSources）。本文件登记为
 * suite=qa（按需构建），【不接进】-Target gates / regression 闸门。
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "cache_internal.h"

#define P01_DISK_BYTES (1u << 23)   /* 8MB 模型盘：够 bs<=65536 的整 chunk（1MB） */

/* 用于输出行标注是哪种构建（release / asan / asan+poison / poison），
 * 不参与任何判定。
 *
 * 三种构型不能只给两个标签：ASan 构型原先落到 "release" 分支，于是
 * asan_test_readgeom_subalign.out 里写着 build=release。派生出一份
 * 与事实不符的证据行，比没有标签更坏 —— 读日志的人会据此判断
 * "ASan 那次没跑" 或 "ASan 跑了但没报"，两种结论都错。
 * MSVC 在 /fsanitize=address 下定义 __SANITIZE_ADDRESS__（值为 1）。 */
#if defined(RB_POISON_NEW_CHUNKS) && RB_POISON_NEW_CHUNKS
#  if defined(__SANITIZE_ADDRESS__)
#    define P01_BUILD_TAG "asan+poison"
#  else
#    define P01_BUILD_TAG "poison"
#  endif
#else
#  if defined(__SANITIZE_ADDRESS__)
#    define P01_BUILD_TAG "asan"
#  else
#    define P01_BUILD_TAG "release"
#  endif
#endif

static unsigned char disk[P01_DISK_BYTES];

/* 盘面填充：偏移相关，保证每个偏移的真值互不相同（避免"碰巧相等"） */
static void disk_fill(rb_u64 off, size_t len, unsigned seed)
{
    size_t i;
    for (i = 0; i < len; i++)
        disk[(size_t)off + i] = (unsigned char)((((unsigned)(off + (rb_u64)i) * 37u) + seed) & 0xFFu);
}

static int wb(void *u, rb_u64 fid, rb_u64 off, const void *d, size_t len)
{
    (void)u; (void)fid;
    memcpy(disk + (size_t)off, d, len);
    return 0;
}

static int readback(void *u, rb_u64 fid, rb_u64 off, void *buf, size_t len)
{
    (void)u; (void)fid;
    memcpy(buf, disk + (size_t)off, len);
    return 0;
}

/* 模拟驱动读路径：rb_read 出 miss 计划 → 从下层盘读进承接缓冲 → rb_read_commit 回填。
 * 这是驱动 dispatch 的真实链路（core 只给计划，盘读与回填由调用方完成）。
 * 返回 miss 区间数；-1 = 内存分配失败。 */
static int emulate_driver_read(rb_stream *s, rb_u64 off, size_t len)
{
    rb_direct_range miss[64];
    int mc = 0, i;
    unsigned char *touch = (unsigned char *)malloc(len);
    if (!touch) return -1;
    memset(touch, 0, len);                 /* 请求段本身不被回填路径使用 */
    (void)rb_read(s, off, touch, len, miss, &mc, 64);
    free(touch);
    if (mc > 64) mc = 64;                  /* 溢出形态不影响本用例（<=16 子块） */
    for (i = 0; i < mc; i++) {
        size_t rl = miss[i].len;           /* 已按整子块对齐，可能 > len */
        unsigned char *stg = (unsigned char *)malloc(rl);
        if (!stg) return -1;
        memcpy(stg, disk + (size_t)miss[i].offset, rl);
        rb_read_commit(s, miss[i].offset, stg, rl);
        free(stg);
    }
    return mc;
}

static uint16_t chunk_loaded_of(rb_stream *s, rb_u64 start)
{
    struct rb_chunk *c = chunk_lookup(s, start);
    if (!c) return 0u;
    return *(volatile uint16_t *)&c->loaded;   /* 与快路径 reader 同口径读取 */
}

static rb_stream *mk_stream(rb_u32 bs, rb_engine **out_eng)
{
    rb_config c;
    rb_engine *e;
    memset(&c, 0, sizeof(c));
    c.max_bytes = 64ull << 20;
    c.writeback = wb;
    c.readback = readback;
    c.block_size = bs;
    e = rb_engine_create(&c);
    if (!e) return NULL;
    *out_eng = e;
    return rb_stream_create(e, 0x51ull);
}

/* ---------------------------------------------------------------- V0-1 ----
 * offset=0, len=B+1：只加载 sub0，然后要求「返回 0」或「返回 1 且 B+1 字节
 * 逐字节等于盘上真值」。旧码返回 1 但第 B 字节不是盘上真值 ⇒ FAIL。
 */
static int case_tail_overread(rb_u32 bs)
{
    const rb_u64 chunk = (rb_u64)bs * 16u;
    const size_t req = (size_t)bs + 1u;
    rb_engine *e = NULL;
    rb_stream *s = NULL;
    uint16_t loaded = 0u;
    int fail = 0, mc = 0, pass = 0, nok = 0, nbad = 0;
    unsigned char *out = NULL;

    printf("[P0-1/V0-1] bs=%u chunk=%llu 场景：offset=0 len=B+1(%llu)，cache 内只应有 sub0\n",
           bs, (unsigned long long)chunk, (unsigned long long)req);
    fflush(stdout);

    disk_fill(0, (size_t)chunk, 11u);      /* 盘面既有数据（模拟卷上真值） */
    s = mk_stream(bs, &e);
    if (!s) { printf("[P0-1/V0-1] [FAIL] bs=%u engine/stream create\n", bs); return 1; }

    /* ① 只读 sub0 的 bs 字节 → 盘读 + 回填（full_cover 只覆盖 sub0） */
    mc = emulate_driver_read(s, 0, (size_t)bs);
    if (mc < 0) { printf("[P0-1/V0-1] [FAIL] bs=%u 回填缓冲分配失败\n", bs); fail = 1; goto done; }
    loaded = chunk_loaded_of(s, 0);
    printf("[P0-1/V0-1] bs=%u 构造核对：读 sub0 后 loaded=0x%04X（期望 0x0001）\n", bs, loaded);
    if (loaded != 0x0001u) {
        printf("[P0-1/V0-1] [SETUP] bs=%u 构造不成立：loaded=0x%04X != 0x0001，"
               "本用例对该几何无判别力（不判被测函数有罪）\n", bs, loaded);
        fail = 1;
        goto done;
    }

    out = (unsigned char *)malloc(req);
    if (!out) { printf("[P0-1/V0-1] [FAIL] bs=%u malloc\n", bs); fail = 1; goto done; }

    for (pass = 0; pass < 2; pass++) {
        size_t i, first_bad = (size_t)-1;
        unsigned char got = 0u, want = 0u;
        int rc;
        if (pass == 1) disk[bs] = (unsigned char)(disk[bs] ^ 0xFFu);  /* 盘上 sub1 首字节改值 */
        memset(out, 0xCC, req);
        rc = rb_read_try_cache(s, 0, out, req);
        printf("[P0-1/V0-1] bs=%u pass=%d si=0 ei=sub_index(B+1)=%u 期望 mask=0x0003 实测 loaded=0x%04X rc=%d\n",
               bs, pass, (unsigned)(((rb_u64)req & e->chunk_mask) >> e->sub_shift), loaded, rc);
        if (rc == 0) {
            printf("[P0-1/V0-1] [ok] bs=%u pass=%d 返回 0（正确回退，未越界取用未加载子块）\n",
                   bs, pass);
            continue;
        }
        for (i = 0; i < req; i++) {
            if (out[i] != disk[i]) { first_bad = i; got = out[i]; want = disk[i]; break; }
        }
        if (first_bad == (size_t)-1) {
            printf("[P0-1/V0-1] [ok] bs=%u pass=%d 返回 1 且 %llu 字节逐字节等于盘上真值\n",
                   bs, pass, (unsigned long long)req);
            nok++;
        } else {
            printf("[P0-1/V0-1] [FAIL] bs=%u pass=%d 返回 1 但数据不是盘上真值："
                   "first_bad_off=%llu got=0x%02X want=0x%02X（越界取用未加载的 sub%d）\n",
                   bs, pass, (unsigned long long)first_bad, got, want, (int)(first_bad / bs));
            nbad++;
            fail = 1;
        }
    }

    /* 【口径二 的输出证据】两趟盘值不同（pass1 把 disk[B] 异或 0xFF）、缓存内容不变。
     * 若一趟"相等"、另一趟"不等"，说明该字节在两趟里保持同一个值 ⇒ 它不随盘变，
     * 即不是从盘上取的 —— 与残留字节到底是多少无关，排除"碰巧相等"。 */
    if (nok == 1 && nbad == 1) {
        printf("[P0-1/V0-1] [证实] bs=%u 同一字节在两趟盘值不同的情况下仍保持原值 ⇒ 不随盘变，"
               "排除「残留碰巧相等」\n", bs);
    } else if (nok == 2) {
        printf("[P0-1/V0-1] [证实] bs=%u 两趟都与各自盘值一致 ⇒ 该字节确实来自盘上，未见泄露\n", bs);
    }

done:
    free(out);
    if (s) rb_stream_destroy(s);
    if (e) rb_engine_destroy(e);
    return fail;
}

/* ---------------------------------------------------------------- V0-2 ----
 * offset=0, len=chunk：16 子块全部加载后，整 chunk 必须命中。旧码 ei=0 走
 * :130 防御分支恒返回 0（假 MISS）⇒ FAIL。
 */
static int case_full_chunk(rb_u32 bs)
{
    const rb_u64 chunk = (rb_u64)bs * 16u;
    rb_engine *e = NULL;
    rb_stream *s = NULL;
    uint16_t loaded = 0u;
    int fail = 0, mc = 0, rc = 0;
    unsigned char *out = NULL;

    printf("[P0-1/V0-2] bs=%u chunk=%llu 场景：offset=0 len=chunk，16 子块全部加载\n",
           bs, (unsigned long long)chunk);
    fflush(stdout);

    disk_fill(0, (size_t)chunk, 23u);
    s = mk_stream(bs, &e);
    if (!s) { printf("[P0-1/V0-2] [FAIL] bs=%u engine/stream create\n", bs); return 1; }

    /* ① 整 chunk 盘读 + 回填 → 16 子块全 loaded */
    mc = emulate_driver_read(s, 0, (size_t)chunk);
    if (mc < 0) { printf("[P0-1/V0-2] [FAIL] bs=%u 回填缓冲分配失败\n", bs); fail = 1; goto done; }
    loaded = chunk_loaded_of(s, 0);
    printf("[P0-1/V0-2] bs=%u 构造核对：整 chunk 回填后 loaded=0x%04X（期望 0xFFFF）miss_ranges=%d\n",
           bs, loaded, mc);
    if (loaded != 0xFFFFu) {
        printf("[P0-1/V0-2] [SETUP] bs=%u 构造不成立：loaded=0x%04X != 0xFFFF，"
               "无法断言「全加载必命中」\n", bs, loaded);
        fail = 1;
        goto done;
    }

    out = (unsigned char *)malloc((size_t)chunk);
    if (!out) { printf("[P0-1/V0-2] [FAIL] bs=%u malloc\n", bs); fail = 1; goto done; }
    memset(out, 0xCC, (size_t)chunk);

    rc = rb_read_try_cache(s, 0, out, (size_t)chunk);
    printf("[P0-1/V0-2] bs=%u si=0 ei=sub_index(chunk)=%u（正确应为 16）rc=%d\n",
           bs, (unsigned)(((rb_u64)chunk & e->chunk_mask) >> e->sub_shift), rc);
    if (rc != 1) {
        printf("[P0-1/V0-2] [FAIL] bs=%u 16 子块全加载（loaded=0x%04X）仍返回 %d = 假 MISS，"
               "快路径对该几何永久失效\n", bs, loaded, rc);
        fail = 1;
        goto done;
    }
    if (memcmp(out, disk, (size_t)chunk) != 0) {
        size_t i;
        for (i = 0; i < (size_t)chunk; i++)
            if (out[i] != disk[i]) break;
        printf("[P0-1/V0-2] [FAIL] bs=%u 返回 1 但内容不符：first_bad_off=%llu got=0x%02X want=0x%02X\n",
               bs, (unsigned long long)i, out[i], disk[i]);
        fail = 1;
        goto done;
    }
    printf("[P0-1/V0-2] [ok] bs=%u 16 子块全加载 → 返回 1 且 %llu 字节逐字节等于盘上真值\n",
           bs, (unsigned long long)chunk);

done:
    free(out);
    if (s) rb_stream_destroy(s);
    if (e) rb_engine_destroy(e);
    return fail;
}

/* ---------------------------------------------------------------- V0-3 ----
 * offset=0, len=2B-1：尾端 cend-1 = 2B-2 落在 sub1 内部 ⇒ 整段 sub1 的前 B-1
 * 字节被 memcpy 拷出（见文件头「V0-3 的几何」）。本用例把越界字节**数出来**，
 * 用来钉死「泄露规模 = B-1」而不是初版看起来的 1 字节。
 *
 * 为什么末尾是 B-1 而不是 B：cend 是半开区间右端。len=2B-1 ⇒ 拷 [0, 2B-2]，
 * sub1 的范围是 [B, 2B-1]，被拷到的是 [B, 2B-2] 共 B-1 字节。要拷满 B 字节
 * 得 len=2B，但那时 cend=2B 落在子块边界上，ei=2 ⇒ mask=0x0003 ⇒ 旧码自己
 * 也会因 sub1 未加载而返回 0 —— 也就是说**能泄露的形态恰好停在上界 B-1**。
 */
static int case_partial_sub_leak(rb_u32 bs)
{
    const rb_u64 chunk = (rb_u64)bs * 16u;
    const size_t req = (size_t)bs * 2u - 1u;     /* cend = 2B-1 */
    rb_engine *e = NULL;
    rb_stream *s = NULL;
    uint16_t loaded = 0u;
    int fail = 0, mc = 0, rcA = 0, rcB = 0;
    unsigned char *outA = NULL, *outB = NULL, *trusted = NULL;
    size_t i, leaked = 0, first_bad = (size_t)-1, last_bad = 0;

    printf("[P0-1/V0-3] bs=%u chunk=%llu 场景：offset=0 len=2B-1(%llu)，cache 内只应有 sub0\n",
           bs, (unsigned long long)chunk, (unsigned long long)req);
    fflush(stdout);

    disk_fill(0, (size_t)chunk, 41u);        /* 图案随偏移变化，不会与常量残留整段相等 */
    s = mk_stream(bs, &e);
    if (!s) { printf("[P0-1/V0-3] [FAIL] bs=%u engine/stream create\n", bs); return 1; }

    /* ① 只加载 sub0（bs 字节）→ loaded 应恰为 0x0001 */
    mc = emulate_driver_read(s, 0, (size_t)bs);
    if (mc < 0) { printf("[P0-1/V0-3] [FAIL] bs=%u 回填缓冲分配失败\n", bs); fail = 1; goto done; }
    loaded = chunk_loaded_of(s, 0);
    printf("[P0-1/V0-3] bs=%u 构造核对：读 sub0 后 loaded=0x%04X（期望 0x0001）\n", bs, loaded);
    if (loaded != 0x0001u) {
        printf("[P0-1/V0-3] [SETUP] bs=%u 构造不成立：loaded=0x%04X != 0x0001，本用例对该几何无判别力\n",
               bs, loaded);
        fail = 1;
        goto done;
    }

    outA = (unsigned char *)malloc(req);
    outB = (unsigned char *)malloc(req);
    trusted = (unsigned char *)calloc(req, 1);
    if (!outA || !outB || !trusted) {
        printf("[P0-1/V0-3] [FAIL] bs=%u malloc %llu\n", bs, (unsigned long long)req);
        fail = 1; goto done;
    }
    memset(outA, 0xCC, req);
    memset(outB, 0xDD, req);

    /* ---- 第一趟：盘面 = A ---- */
    rcA = rb_read_try_cache(s, 0, outA, req);
    printf("[P0-1/V0-3] bs=%u si=0 ei=sub_index(2B-1)=%u 期望 mask=0x0003 实测 loaded=0x%04X rcA=%d\n",
           bs, (unsigned)((((rb_u64)req) & e->chunk_mask) >> e->sub_shift), loaded, rcA);

    /* ---- 第二趟：盘面**只翻 sub1 区**（[B, req)）异或 0xFF ----
     *
     * 【为什么必须两趟】单纯的「out[i] != disk[i]」会把「盘上真值恰好等于残留值」
     * 的位置漏掉（release 下残留是 0x00，凡 disk[i]==0x00 处都"看不出差异"；
     * 实测初版因此只数出 4,079/65,279 而不是 4,095/65,535）。
     * 判据改成：**该字节必须同时等于两趟各自的盘上真值**才算可信。
     * 残留字节两趟恒定，而 sub1 区里 diskA[i] != diskB[i] 恒成立（异或 0xFF）⇒
     * 残留最多在其中一趟"碰巧相等"，不可能两趟都相等。
     *
     * ⚠ 只能翻 [B, req)，**绝不能连 sub0 一起翻**：sub0 是合法缓存内容，它的值
     * 来自盘 A 且不会因为我在下面改了 disk 就跟着变 —— 若把 sub0 也翻掉，
     * 第二趟的「out 必须等于当前盘值」对**本来正确的缓存**就不成立，
     * 会把整段 sub0 误判成泄露（本用例第一版就是这样得出 leaked=req 的）。
     * 也就是说：异或只对「cache 里没有副本」的区间才有判别力。 */
    for (i = (size_t)bs; i < req; i++) disk[i] = (unsigned char)(disk[i] ^ 0xFFu);
    rcB = rb_read_try_cache(s, 0, outB, req);
    for (i = 0; i < req; i++) {
        const unsigned char diskB = disk[i];
        const unsigned char diskA = (unsigned char)(diskB ^ (i >= (size_t)bs ? 0xFFu : 0x00u));
        trusted[i] = (outA[i] == diskA && outB[i] == diskB) ? 1u : 0u;
    }
    for (i = (size_t)bs; i < req; i++) disk[i] = (unsigned char)(disk[i] ^ 0xFFu);   /* 盘面还原成 A */

    if (rcA == 0 && rcB == 0) {
        printf("[P0-1/V0-3] [ok] bs=%u 两趟均返回 0（正确回退：要求 sub1，未加载即不交付）\n", bs);
        goto done;
    }

    /* 从可信标记统计越界段（不抽样、不特殊对待任何字节值） */
    for (i = 0; i < req; i++) {
        if (!trusted[i]) {
            if (first_bad == (size_t)-1) first_bad = i;
            last_bad = i;
            leaked++;
        }
    }
    if (leaked == 0) {
        printf("[P0-1/V0-3] [ok] bs=%u 两趟均返回 %d/%d 且 %llu 字节两趟都等于盘上真值\n",
               bs, rcA, rcB, (unsigned long long)req);
        goto done;
    }
    printf("[P0-1/V0-3] [FAIL] bs=%u len=2B-1 ret=%d/%d leaked_bytes=%llu first_bad_off=%llu "
           "last_bad_off=%llu got=0x%02X want=0x%02X build=%s（上界 B-1=%u）\n",
           bs, rcA, rcB, (unsigned long long)leaked, (unsigned long long)first_bad,
           (unsigned long long)last_bad, outA[first_bad], disk[first_bad],
           P01_BUILD_TAG, bs - 1u);
    /* 形态核对：预期恰好是 sub1 的前 B-1 字节，连续、且一直到请求末尾 */
    if (first_bad != (size_t)bs || last_bad != req - 1u || leaked != (size_t)bs - 1u) {
        printf("[P0-1/V0-3] [NOTE] bs=%u 泄露形态与预期不符：预期连续 %u 字节 @%u..%llu，"
               "实测 %llu 字节 @%llu..%llu\n",
               bs, bs - 1u, bs, (unsigned long long)(req - 1u),
               (unsigned long long)leaked, (unsigned long long)first_bad,
               (unsigned long long)last_bad);
    } else {
        printf("[P0-1/V0-3] [证实] bs=%u 越界段 = [%u, %llu] 连续 %u 字节 = 整段「未加载 sub1 "
               "的前 B-1 字节」，与残留值/盘上图案均无关\n",
               bs, bs, (unsigned long long)last_bad, bs - 1u);
    }
    fail = 1;

done:
    free(outA);
    free(outB);
    free(trusted);
    if (s) rb_stream_destroy(s);
    if (e) rb_engine_destroy(e);
    return fail;
}

int main(void)
{
    int fail = 0;
    fail |= case_tail_overread(4096u);
    fail |= case_tail_overread(16384u);
    fail |= case_full_chunk(4096u);
    fail |= case_full_chunk(16384u);
    fail |= case_partial_sub_leak(4096u);
    fail |= case_partial_sub_leak(65536u);   /* 泄露最大的档位：B-1 = 65,535 B ≈ 64 KiB */
    printf(fail ? "P0-1 读几何非对齐回归 FAILED\n" : "P0-1 读几何非对齐回归 PASS\n");
    return fail;
}
