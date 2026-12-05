# 319 — 全流程防蓝屏加固与 `CachePagingIo=2` 安全默认收口（2026-12-05）

- **日期**：2026-12-05
- **基线**：`deliverables/318-all-issues-and-closure-plan-2026-12-05.md`（§0.35）

## §1 根因修复清单

1. **低 PTE / MDL 映射失败绝不返回 `STATUS_INSUFFICIENT_RESOURCES`（消除 `0x7A`/`0xEF` 分页 IO 蓝屏风险）**：
   - `src/driver/rbio_worker.c`：`RbReadWorker` 与 `RbWriteWorker` 在 `RbMapIrpBuffer(irp)` 返回 `NULL` 时，不再用 `STATUS_INSUFFICIENT_RESOURCES` 失败完成 IRP；改为刷脏（若有）+ 写失效（写路径）+ `RbForward(ext->FilterDevice, irp)` 直接透传原始 MDL 给下层存储驱动。
2. **`CachePagingIo=2`（仅 `PASSIVE_LEVEL` 分页 IO 进缓存）安全默认 + 内核级熔断**：
   - `src/driver/rbdriver.c`：`DriverEntry` 默认配置 `g_Rb.Config.CachePagingIo = 2`（配套 `setup/Install-RAMBlockCache.ps1` 与 `src/setup/ramboostsetup.c` 在键值缺失时写入 `2`），使开箱即具备普通文件读加速能力，同时 `rbio.c:452` 严格拦截一切 `> PASSIVE_LEVEL` 的分页 IO。
   - **内核自动降级防死循环**：`RbBootFailLoad` 在检测到任意非宽限启动失败（`fails >= 1 && !grace`）时自动将注册表 `CachePagingIo` 复位为 `0`；`RbSafeModeLoad` 与 `BootLoopGuard` 同步在内存中强制 `g_Rb.Config.CachePagingIo = 0`，彻底杜绝因分页 IO 触发开机蓝屏循环。
   - `src/driver/rbctl.c`：`RbClampConfig` 将 `CachePagingIo` 钳位至 `0..2`。
3. **`ResumeLetters` 瞬态读取锁死修复（`318` P1-6）**：
   - `src/driver/rbattach.c`：`RbLoadResumeLetters` 仅在 `ZwOpenKey` 成功或返回 `STATUS_OBJECT_NAME_NOT_FOUND` 时才置 `s_ResumeLoaded = 1`，避免引导早期注册表瞬态失败把列表永久锁死为空串；`RbResumeTrack` 清空列表时写入独立日志 `"resume list cleared (empty)"`。

## §2 真机边界

- 本环境无 WDK/MSVC 工具链，需在 Windows 端重编译并签名 `RAMBlockCache.sys`（同步运行 `check_stack_frame_budget.py`）后再于可回滚环境实机验收。
