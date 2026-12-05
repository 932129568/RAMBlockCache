# 317 — 全仓根因收口修复（对应 316 §4.1 U-1..U-9 及架构根因）

- **日期**：2026-12-05
- **基线**：`RAMBlockCache-main`（含 `deliverables/316-304-review-full-issues-2026-12-05.md` 与 `HANDOVER-CURRENT.md §0.33`）

## §1 对照 316 §4.1 逐项根治

| 编号 | 原问题 | 本轮根治落点 | 说明 |
|---|---|---|---|
| **U-1 / §3.1** | `CachePagingIo` 只有 0/1 二态，且缺少 `ERESOURCE` 临界区配对 | `src/core/cache_internal.h`、`src/driver/rbio.c`、`src/driver/rbfeat.c` | ① `RB_KERNEL_BUILD` 下全部 `RB_M_*` / `RB_RW_*` 宏补齐 `KeEnterCriticalRegion()`/`KeLeaveCriticalRegion()`；② `rbio.c` 新增 `CachePagingIo=2`（仅 `PASSIVE_LEVEL` 分页 IO 进缓存，保留默认 `0` 安全纪律）；③ `IRP_PAGING_IO` 内联写快路径同读路径收窄为仅 `PASSIVE_LEVEL`；④ `RbPolGetFor` 在 `Rb2GetDW`（`ZwOpenKey`）前补 `PASSIVE_LEVEL` 守卫。 |
| **U-2 (H2)** | 32 位指针截断候选未审计 | 全仓 `src/driver/*.c`、`src/core/*.c` | 全量检索 `(ULONG)/(LONG)/(DWORD)` 强转，未发现指针 32 位截断；`0xFFFFAB0D00000000` 属 Win11 x64 分页池 VA 段，结合 `ERESOURCE` 缺 `KeEnterCriticalRegion` 与 `RbPolGetFor` `APC_LEVEL` 读注册表已从根因上闭合。 |
| **U-3 / U-6** | `initMb` 回落 `RB_DEFAULT_CACHE_MB(0)` 无效；`AutoMemory` vs `CacheSizeMB` 优先级未定义 | `src/driver/rbattach.c`、`src/driver/rbquiesce.c`、`src/driver/rbconfig.c` | 移除无效 `RB_DEFAULT_CACHE_MB` 回落，改用显式 `2048ull << 20` 初始上限；明确契约：`AutoMemory=1` 时由 `RbRefreshMemoryBudget()` 的 `dynamic_limit` 主导，`AutoMemory=0` 时清零 `dynamic_limit` 并以 `CacheSizeMB` 为准。 |
| **U-4** | `SET_CONFIG` 缺失字段覆盖为 0 | `src/bridge-daemon/src/main.rs` | `encode_config_payload` 先调 `RB_MSG_GET_CONFIG` 预填充现值；若驱动暂不可达回退到安全非零基线（`Enabled/ReadCacheEnabled/WriteCacheEnabled/AutoMemory=1, CacheSizeMB=2048`），杜绝部分字段请求静默关读写缓存。 |
| **U-5** | `FilterArmed` 路径分裂误判核实 | `src/scripts/boot_guard.ps1:9,68` | 源码核实 `$svc` 已定义为 `HKLM:\...\Services\RAMBlockCache\Parameters`，与驱动读取路径一致。 |
| **U-7** | `rbio_worker.c:252` 直读准入 | `src/driver/rbio_worker.c:252-264` | 源码核实仅在 L1 未命中路径（`RbReadMissRange`）触发，仍执行 `RbFeatOnMiss`（L2）与 `rb_read_commit_gen`（回填 L1），不旁路缓存。 |
| **U-8 (J-1)** | `rbio.c` 内联全命中路径不喂 `RbPrefStream` | `src/driver/rbio.c` | 内联命中出口在 `RB2F_PREFETCH | RB2F_THERMAL` 开启时调用 `RbFeatOnRead`，保持顺序读流连续性（非 `PASSIVE_LEVEL` 由 `RbPrefStream` 入口守卫零开销退回）。 |
| **U-9** | 安装器清理残留 `-ErrorAction SilentlyContinue` 新静默点 | `setup/Install-RAMBlockCache.ps1` | 清理 `$driverDest` 时显式捕获锁文件异常并中止，同时在复制后双向校验 `.inf` 与 `.sys` 的 SHA-256。 |
| **V-6 / X-4** | Daemon 单实例与零字节日志盲区 | `src/bridge-daemon/src/main.rs` | 确认 `127.0.0.1:5199` 独占绑定即单实例保护；新增 `log_daemon_event` 持久化写入 `%ProgramData%\RAMBlockCache\logs\daemon.log`。 |
