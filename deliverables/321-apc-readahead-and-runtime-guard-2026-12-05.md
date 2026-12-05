# 321 — 320 残留风险闭环：`APC_LEVEL` 顺序预读接管 + 运行期崩溃熔断 + Pending IRP 栈隔离（2026-12-05）

- **日期**：2026-12-05
- **基线**：`deliverables/320-irql-boundary-and-307-risks-2026-12-05.md`

## §1 根因修复清单

1. **闭环 `320` §2.1 / §3.3（`Cc` readahead 在 `APC_LEVEL` 被拦导致顺序读预读失效）**：
   - `src/driver/rbio.c`：在 `CachePagingIo=2` 下放行 `APC_LEVEL` 的 `IRP_MJ_READ | IRP_PAGING_IO`（即 `CcScheduleReadAhead`），并由既有 `rbio.c:526` 守卫禁止其走内联快路径，强制投递至 `PASSIVE_LEVEL` worker 池（`RbSubmitIo` -> `RbReadWorker`）执行；`DISPATCH_LEVEL` 分页 IO 与 `APC_LEVEL` 分页写仍维持透传。
2. **闭环 `320` §4 R1（运行期崩溃不在引导期熔断范围）**：
   - `src/driver/rbdriver.c`：`RbBootFailLoad` 新增 `uncleanRuntime` 判据——若上一轮已到达用户态或登录（`healthy == 1 || ticket == 1`）且非因无卷挂载被扣留（`LastCleanWithheld == 0`），却未经历干净关机（`clean == 0`），即视为发生运行期崩溃/异常掉电，自动将注册表与内存中的 `CachePagingIo` 同步复位为 `0`，彻底切断运行期蓝屏重启循环。
3. **闭环 `320` §4 R4（Pending IRP 透传的栈位置与 `SL_PENDING_RETURNED` 隔离）**：
   - `src/driver/rbdev.c` / `src/driver/rb_common.h` / `src/driver/rbio_worker.c`：新增 `RbForwardPendingIrp`（使用 `IoCopyCurrentIrpStackLocationToNext` 替代 `IoSkipCurrentIrpStackLocation`），用于所有已在分发期标记 `IoMarkIrpPending` 并返回 `STATUS_PENDING` 的 worker 透传出口（含 `RbMapIrpBuffer` 失败与延迟透传路径），确保 `SL_PENDING_RETURNED` 不被下层驱动改写。

## §2 真机边界

- 本环境无 WDK/MSVC 工具链，需在 Windows 端重编译并签名 `RAMBlockCache.sys`（同步运行 `check_stack_frame_budget.py`）后再于可回滚环境实机验收。
