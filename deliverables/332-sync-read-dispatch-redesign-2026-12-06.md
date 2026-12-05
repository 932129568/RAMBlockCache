# 332 — 同步读分发与完成例程内容回填架构重构（314 覆盖包）

- **日期**：2026-12-06
- **对应事故/调研**：`deliverables/331-313-verified-zero-coverage-2026-12-05.md`
- **对应基线**：`v314`（`313` 稳定基线）

---

## 1. 修正 `331` §8 设计文档的两处关键偏差

1. **修正 §8.3 锁策略误判**：核查 `src/core/cache_read.c:102` 可知，`rb_read_try_cache` 自 `[OPT-SPIN 2026-11-02]` 起已采用 `RB_B_RLOCK`（自旋锁）+ `seq` 序列锁 + `chunk->ref`，**不获取 `ERESOURCE`**，因此在 `<= APC_LEVEL`（乃至 `DISPATCH_LEVEL`）下天然非阻塞且同步安全，无需改用 `KeTryToAcquireResourceExclusiveLite`。
2. **修正 §8.2 分页门控自相矛盾**：`331` §8.2 第 ① 步若继续保留 `313` 的「`IRP_PAGING_IO` 无条件透传」，则因普通 `ReadFile` 走 `CcCopyRead -> IRP_PAGING_IO`，覆盖率仍为 `0%`。由于新架构中读 IRP **绝不返回 `STATUS_PENDING`**，分页门控需与 `SyncReadFill` 模式联动，而非一刀切拦截。

---

## 2. 架构设计（`SyncReadFill` 三态可控 + 崩溃熔断）

### 新增模块与字段
- **`src/driver/rbio_fill.c`**（已同步登记 `build/sources.manifest.json` 与 `src/driver/RAMBlockCache.vcxproj`）：
  - `RbReadFillPoolInit()` / `RbReadFillPoolDelete()`：管理 `g_Rb.ReadFillLa`（`NPAGED_LOOKASIDE_LIST`）与全局在途回填非分页内存预算 `g_Rb.ReadFillInFlightBytes`（上限 `RB_READ_FILL_POOL_CAP = 32 MB`，单次最大回填 `RB_READ_FILL_MAX_LEN = 1 MB`）。
  - `RbReadSyncMissAndFill()`：对未命中读 IRP 使用 `IoCopyCurrentIrpStackLocationToNext` + `IoSetCompletionRoutineEx(..., RbReadFillCompletion, ...)` 原样下发 `IoCallDriver(ext->LowerDevice, irp)`，**绝不调用 `IoMarkIrpPending`、绝不投递 `workerpath`**。
  - `RbReadFillCompletion()`：遵循 WDM 规范传播 `if (irp->PendingReturned) IoMarkIrpPending(irp);`；仅在底层成功（`NT_SUCCESS && Information == ctx->Len`）且未冻结/未处于视图变更窗时，将数据拷入 `POOL_FLAG_NON_PAGED` 临时缓冲并投递 `ExQueueWorkItem(RbReadFillWorker)`，**立即放行 IRP 完成**，不延长 `IRP->UserEvent` 生命周期。
  - `RbReadFillWorker()`：在 `PASSIVE_LEVEL` 下二次校验 `ext`/`Stream`/变更窗后调用 `rb_read_commit_gen(..., ctx->Gen)` 写入干净缓存（不标 dirty），随后释放临时缓冲、归还 `ext->Refs` 与 `FallbackInFlight`。
- **卸载与熔断集成（`src/driver/rbdriver.c`）**：
  - `SyncReadFill` 通过注册表 `Parameters\SyncReadFill` 控制（**默认 `0`**，保持 `313` 零风险基线；`1` = 仅非分页读走同步命中 + 完成例程回填；`2` = 含 `IRP_PAGING_IO` 在内的所有 `IRP_MJ_READ` 走同步命中 + 完成例程回填）。
  - `RbReadFillWorker` 计入 `g_Rb.FallbackInFlight`，确保 `RbUnload` 在销毁 `ReadFillLa` 与 `g_Rb.Engine` 前排空所有在途回填工作项。
  - 引导/运行期崩溃熔断器（`rbdriver.c`）在检测到 `fails >= 1 || uncleanRuntime` 时，除清零 `CachePagingIo` 外同步清零 `SyncReadFill=0`。

---

## 3. 验证与交付边界

- **Linux 沙箱静态/门禁验证**：待本包生成前统一执行 `POOL_FLAG_PAGED` 扫描、`gcc -std=c11 -O2 -Wall -Wextra -Werror -fsyntax-only src/core/*.c`、编码契约、`audit_sweep.py --all --fail-on-high` 与全部 `src/scripts/check_*.py` 门禁（含 `check_build_manifest.py` 与 `check_docs_numbering.py`）。
- **Windows WDK 编译与虚拟机阶梯验证（需在用户 Windows 环境完成）**：
  1. 重新编译签名 `RAMBlockCache.sys`（`build\build.ps1 -Target driver` + 签名部署 + 重启），默认 `SyncReadFill=0` 确认与 `313` 等价稳定。
  2. 在可回滚虚拟机将 `Parameters\SyncReadFill` 设为 `1` 验证无缓冲读（`FILE_FLAG_NO_BUFFERING`）的 `dChunk > 0` / `dReadHit > 0`；再设为 `2` 验证普通 `ReadFile` 分页读覆盖率与零 `0xA`/`0x133` 稳定性。
