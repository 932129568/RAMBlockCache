# 335 — 334 文档硬边界根治与 `grace` 熔断修复（315 覆盖包）

- **日期**：2026-12-06
- **对应汇编文档**：`deliverables/334-all-issues-and-root-causes-2026-12-06.md`、`deliverables/333-syncfill-1-works-2-does-not-2026-12-06.md`
- **对应基线**：`v315`（`314` 实测基线：`SyncReadFill=1` 验证 **5.54x / 零崩溃**，`SyncReadFill=2` 触发 `CcMapAndRead -> KiDeliverApc -> KeSetEvent+0x1af` `0xA`）

---

## 1. 根因补证：`SyncReadFill=2` 为什么"同步下发"仍触发 `0xA`

`333` §2.2 的调用栈：
```text
Ntfs -> CcMapData -> CcMapAndRead -> MmAccessFault -> KiApcInterrupt
 -> KiDeliverApc -> IopCompleteRequest -> KeSetEvent+0x1af -> 0xA
```
`CcMapAndRead` / `MmAccessFault` 运行在 **`APC_LEVEL`**。当 `SyncReadFill=2` 允许分页读在 `RbDispatchReadWrite` 内同步命中并调用 `IoCompleteRequest(irp)` + `return STATUS_SUCCESS` 时，由于当前处于 `APC_LEVEL`，`IopCompleteRequest` 不能就地执行而作为内核 APC 排队；调用方收到 `STATUS_SUCCESS` 后提前退出/复用栈上 `IRP->UserEvent`，随后 APC 投递时 `KeSetEvent+0x1af` 解引用已被写坏的等待链表（`0xffffb90f00000000`）即触发 `0xA`。

---

## 2. 本轮根治改动

1. **硬边界封死分页 IRP（`src/driver/rbio.c`、`src/driver/rbdriver.c`、`src/driver/rbctl.c`、`src/driver/rb_common.h`）**：
   - `rbio.c` 移除 `g_Rb.SyncReadFill == 2` 放行分支，所有 `IRP_PAGING_IO` 与 `IRP_MJ_READ && IRP_SYNCHRONOUS_PAGING_IO` 一律无条件同步透传（`RbNoteBypass(ext, RB_BYPASS_PAGING)` + `RbDispatchPassthrough`）。
   - `rbdriver.c` 在 `DriverEntry` 对 `SyncReadFill >= 2` 强制归零并写告警日志；同时对 `CachePagingIo == 1` 在 `rbdriver.c` 与 `rbctl.c`（`SET_CONFIG`）强制归零，从代码与配置两层永久封堵 `U-3` / `X-1` / `X-2`。
   - 保留已验证 **5.54x / 不崩** 的 **`SyncReadFill=1`**（仅针对绕过 `Cc` 的非分页读，如 `FILE_FLAG_NO_BUFFERING` 数据库/虚拟机/大文件负载），默认仍为 `0`（安全基线）。
2. **修复 `grace` 豁免高危开关熔断（`src/driver/rbdriver.c`、`U-1` / `O-7`）**：
   - 将 `CachePagingIo` 与 `SyncReadFill` 的启动/运行期崩溃清零守卫从 `if ((fails >= 1 || uncleanRuntime) && !grace)` 改为 `if (fails >= 1 || uncleanRuntime)`（移除 `!grace` 豁免），防止部署宽限期导致高危开关连续崩溃多轮。
3. **关于 `334` 其余状态项的核对**：
   - `O-2`（`daemon.log`）：`src/bridge-daemon/src/main.rs:1676-1692` 已包含 `%ProgramData%\RAMBlockCache\logs\daemon.log` 写入逻辑，需在 Windows 侧重编 `rbc-bridge-daemon.exe` 后生效。

---

## 3. 验证状态

- **Linux 沙箱静态/门禁验证**：已执行 `POOL_FLAG_PAGED` 扫描、`gcc -std=c11 -O2 -Wall -Wextra -Werror -fsyntax-only src/core/*.c`、编码契约、`tools/audit_sweep.py --all --fail-on-high` 与全部 `src/scripts/check_*.py` 门禁。
- **Windows 环境待完成**：使用 WDK/MSVC 重编并签名 `RAMBlockCache.sys`（及 `cargo build --release` 重编 `rbc-bridge-daemon.exe`），确认 `SyncReadFill=1` 在 `FILE_FLAG_NO_BUFFERING` 下保持 **5.54x / 零崩溃**，且即使手工写入 `SyncReadFill=2` 或 `CachePagingIo=1` 亦会被驱动自动归零透传。
