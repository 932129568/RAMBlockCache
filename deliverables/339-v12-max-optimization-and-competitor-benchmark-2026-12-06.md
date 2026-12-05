# 339 — V12.1 全面优化升级与竞品对比

- **日期**：2026-12-06
- **目标**：只用 V12（`FltMgr` Minifilter）作为唯一主线，完成最大程度架构与性能优化，并与同类竞品对比边界。

---

## 1. V12.1 六大核心优化（均已合入 `src/minifilter/`）

1. **FastIo `<= 4KB` 零 IRP 极速命中（`rb_flt_io.c`）**：
   - 在 `FastIoRead`（`PASSIVE_LEVEL`）下直接调用无锁 `rb_read_try_cache` 拷入非分页临时缓冲，经 `__try { ProbeForWrite; RtlCopyMemory; }` 安全写回用户态并返回 `FLT_PREOP_COMPLETE`，**省去 IRP 分配与栈切换开销**；未命中才回退 `FLT_PREOP_DISALLOW_FASTIO` 转标准 IRP 走 `PostRead` 回填。
2. **异步顺序流预读引擎（新增 `src/minifilter/rb_flt_pref.c`）**：
   - 在 `RB_FLT_STREAM_CTX` 上跟踪 `LastReadEnd` / `SeqStreak`；连续 2 次顺序读即通过 `FltQueueGenericWorkItem` + `FltReadFile` 异步超前预取 `512 KB` 数据写入 L1 缓存并按需晋升 L2，将冷顺序读转化为内存命中。
3. **16 路分片并行 L2 持久缓存（`rb_flt_l2.c`）**：
   - 索引扩至 `65536` 槽（覆盖 `4 GB` 64 KB 块），按 `RB_FLT_L2_STRIPES = 16` 分片加锁并带 CRC32 校验，消除单全局锁争用。
4. **后台周期刷脏线程（`rb_flt_main.c`）**：
   - 新增 `RbFltFlushThreadProc`（`PsCreateSystemThread`），按 `FlushIntervalMs`（默认 `2000 ms`）唤醒调用 `rb_engine_flush(g_RbFlt.Engine, 0)`，卸载时通过 `FlushStop` 事件同步排空 join。
5. **原生路径 / 扩展名 / 前缀过滤（`rb_flt_ctx.c`）**：
   - 在 `PostCreate` 调用 `FltGetFileNameInformation` 自动旁路 `\System Volume Information\`、`\$Recycle.Bin\`、`\$Extend\`、`.tmp`、`pagefile.sys`、`hiberfil.sys` 及端口配置的 `ExcludePrefix`。
6. **端口遥测与控制全打通（`rb_flt_port.c`）**：
   - `\RAMBlockCacheFltPort` 新增 `FastIoHits`、`PrefetchIssued`、`PrefetchEnabled`、`FlushIntervalMs` 与 `RB_FLT_CMD_SET_EXCL`。

---

## 2. 验证边界

- **Linux 沙箱已通过**：`POOL_FLAG_PAGED` 扫描（0 命中）、`gcc -std=c11 -O2 -Wall -Wextra -Werror -fsyntax-only src/core/*.c`、编码契约、`tools/audit_sweep.py --all --fail-on-high`（0 HIGH），以及全部 24 项可运行 `src/scripts/check_*.py` 门禁。
- **Windows 环境待完成**：执行 `build\build.ps1 -Target minifilter` 编译 `RAMBlockCacheFlt.sys`，签名后通过 `RB-friend-deploy.cmd -Track V12` 在可回滚虚拟机验证 FastIo 命中、异步顺序预读、16 路 L2 与 Write-Back VDL 扩展写。
