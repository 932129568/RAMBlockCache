# 328 — 根治第四次 `0x133`：在 `IRP_PAGING_IO` 门前拦截 `IRP_SYNCHRONOUS_PAGING_IO (0x40)` 读（2026-12-05）

- **日期**：2026-12-05
- **基线**：`deliverables/327-0x133-irp-paging-flag-missing-2026-12-05.md`（§5.1 & §8）

## §1 根因修复

- **`src/driver/rbio.c`**：在 `if (irp->Flags & IRP_PAGING_IO)` **之前**加入同步分页读门：
  `if (sp->MajorFunction == IRP_MJ_READ && (irp->Flags & IRP_SYNCHRONOUS_PAGING_IO))` -> `RbNoteBypass(ext, RB_BYPASS_PAGING); return RbDispatchPassthrough(ext, dev, irp);`。
- **机理**：`327` `!thread`/`!irp` 实测证实 `CcMapAndRead` 发出的同步分页读 IRP 仅置位 `IRP_SYNCHRONOUS_PAGING_IO (0x40)` 而不含 `IRP_PAGING_IO (0x2)`；同时因 `0x40` 在写 IRP 下与 `IRP_INPUT_OPERATION` 同值，限定 `MajorFunction == IRP_MJ_READ` 避免误伤缓冲写，也不拦截普通用户态 `ReadFile`（`IRP_SYNCHRONOUS_API = 0x4`）。

## §2 真机边界

- 本环境无 WDK/MSVC 工具链，需在 Windows 端重编译并签名 `RAMBlockCache.sys`（同步运行 `check_stack_frame_budget.py`），部署重启后按 `327` §8 在 `CachePagingIo=2` 下验收 `ReadReq`/`ChunkCount`/`ReadHit` 增长。
