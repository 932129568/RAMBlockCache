# 330 — 329 文档 `0xA (KeSetEvent+0xad / UserEvent)` 根因修复（313 覆盖包）

- **日期**：2026-12-05
- **对应事故报告**：`deliverables/329-0xa-kesetevent-userevent-2026-12-05.md`
- **对应基线**：`v313`（含 `312` 提交的 `IRP_SYNCHRONOUS_PAGING_IO` 读直通 + `/rb/log`）

---

## 1. 根因确认

`312` 在 `src/driver/rbio.c` 中对 `IRP_MJ_READ && (irp->Flags & IRP_SYNCHRONOUS_PAGING_IO)` 执行了同步透传，成功消除了此前反复出现的 `0x133 DPC_WATCHDOG_VIOLATION`。

但 `329` 的 minidump（`120526-33625-01.dmp`，`0xA IRQL_NOT_LESS_OR_EQUAL`）显示：
- `CcFetchDataForRead -> MmWaitForCacheManagerPrefetch` 发出的 `PASSIVE_LEVEL` 异步分页读（带 `IRP_PAGING_IO (0x2)`、不带 `IRP_SYNCHRONOUS_PAGING_IO (0x40)`）在 `CachePagingIo=2` 下仍进入缓存路径；
- 缓存未命中后投递给 worker 异步完成（返回 `STATUS_PENDING`）；
- 当 worker 稍后调用 `IopCompleteRequest -> KeSetEvent+0xad`（`KeSetEvent` 内部将 IRQL 抬至 `DISPATCH_LEVEL`）时，发起方传入的 `IRP->UserEvent` 已被释放/复用（`Arg1 = 0xFFFFC98D00000000`），触发 `0xA`。

---

## 2. 修复内容

### `src/driver/rbio.c`

将原先拆分的 `IRP_SYNCHRONOUS_PAGING_IO` 读检查与 `IRP_PAGING_IO` IRQL 条件检查合并为统一的同步透传门控：

```c
    if ((sp->MajorFunction == IRP_MJ_READ && (irp->Flags & IRP_SYNCHRONOUS_PAGING_IO)) ||
        ((irp->Flags & IRP_PAGING_IO) && g_Rb.Config.CachePagingIo != 1)) {
        RbNoteBypass(ext, RB_BYPASS_PAGING);
        return RbDispatchPassthrough(ext, dev, irp);
    }
```

### 语义收敛
- `CachePagingIo=0`：所有分页 IRP 同步透传。
- `CachePagingIo=2`（默认安全态）：所有 `IRP_PAGING_IO`（无论 IRQL 或是否带 `0x40`）以及 `IRP_SYNCHRONOUS_PAGING_IO` 读均同步透传，**仅加速非分页用户态普通 I/O（如 `ReadFile` / 无缓冲读）**，不再对任何分页 IRP 返回 `STATUS_PENDING`。
- `CachePagingIo=1`：仅保留给显式调试/排查场景（`IRP_SYNCHRONOUS_PAGING_IO` 读仍强制同步透传以防 `0x133`）。

---

## 3. 验证状态

- **Linux 沙箱静态/门禁验证**：待本包生成后统一执行（`POOL_FLAG_PAGED` 扫描、`gcc -std=c11 -O2 -Wall -Wextra -Werror -fsyntax-only src/core/*.c`、`audit_sweep.py`、编码契约与 `check_*.py` 全门禁）。
- **Windows WDK 编译与真机复验（需在用户 Windows 环境完成）**：
  1. 重新编译并签名 `RAMBlockCache.sys`（`build\build.ps1 -Target driver` + 签名部署 + 重启）。
  2. 在 `CachePagingIo=2` 下使用普通用户态文件读（`ReadFile`，非内存映射 `mmap`）验证 `ReadReq`、`ChunkCount > 0`、`ReadHit > 0` 正常增长且无 `0xA` / `0x133` 崩溃。
