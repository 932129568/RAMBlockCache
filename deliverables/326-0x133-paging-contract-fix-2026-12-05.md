# 326 — 根治 `0x133` 契约错位：`CachePagingIo=2` 严格收敛为仅 `PASSIVE_LEVEL`（2026-12-05）

- **日期**：2026-12-05
- **基线**：`deliverables/325-0x133-root-cause-proven-2026-12-05.md`（§5.1 方案 B & §11）

## §1 根因修复

- **`src/driver/rbio.c:452-464`**：将 `CachePagingIo == 2` 的放行条件从「`PASSIVE_LEVEL` + `APC_LEVEL && IRP_MJ_READ`」收敛为**严格仅 `curIrql == PASSIVE_LEVEL`**。
- **机理**：`325` 通过 `MEMORY.DMP` 符号栈实锤：`MmAccessFault`（`APC_LEVEL`）经 `CcMapAndRead` 发出的同步分页读若被驱动返回 `STATUS_PENDING` 并异步投递 worker，缺页路径无法在被打断上下文中完成异步等待，导致 CPU 累计 `DISPATCH_LEVEL` 超 2s 触发 `0x133`。改为仅 `PASSIVE_LEVEL` 进缓存后，`APC_LEVEL` 同步分页读直接走 `RbDispatchPassthrough` 同步完成，彻底消除契约错位，同时完整保留 `CachePagingIo=2` 对用户态 `PASSIVE_LEVEL` 读缓存的加速能力。
- **遵循 `325` §11 变量隔离纪律**：本轮仅改此一处核心变量，不同步修改 `ResumeLetters` 或 D 卷挂载逻辑，确保真机复验可直接归因。

## §2 真机边界

- 本环境无 WDK/MSVC 工具链，需在 Windows 端重编译并签名 `RAMBlockCache.sys`（同步运行 `check_stack_frame_budget.py`），部署重启后按 `325` §11 第 3 步在 `CachePagingIo=2` 下验收 `ReadReq`/`ReadHit`/`ChunkCount` 增长。
