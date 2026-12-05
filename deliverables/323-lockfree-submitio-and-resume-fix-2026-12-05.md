# 323 — 彻底根治 `0x133`（无锁 `SLIST_HEADER` 替代 `RbSubmitIo` 自旋锁）+ `ResumeLetters` 写保护（2026-12-05）

- **日期**：2026-12-05
- **基线**：`deliverables/322-dpc-watchdog-0x133-2026-12-05.md`（§0.38 / §6.2 方案 A）

## §1 根因修复清单

1. **彻底消除 `RbSubmitIo` / `RbIoWorkerLoop` / `RbStealOne` 的自旋锁（闭环 `322` §6.2 方案 A，根治 `0x133 DPC_WATCHDOG_VIOLATION`）**：
   - `src/driver/rb_common.h`：`RB_IOCTX` 改为 16 字节对齐并将 `SLIST_ENTRY sle` 置于首字段；`RB_IOWORKER` 将 `LIST_ENTRY QueueHead + KSPIN_LOCK Lock` 替换为 16 字节对齐的无锁单链表头 `SLIST_HEADER LockFreeQueue`。
   - `src/driver/rbio_worker.c`：`RbSubmitIo` 改用 `InterlockedPushEntrySList`（零自旋锁、零 IRQL 抬升至 `DISPATCH_LEVEL`）；`RbIoWorkerLoop` 在 `PASSIVE_LEVEL` 用 `InterlockedFlushSList` 批量取出并反转为 FIFO 批处理；`RbStealOne` 改用 `InterlockedPopEntrySList` 无锁窃取；`RbStopIoWorkers` 改用原子 `Alive=0` + `QueryDepthSList` 排空退出。
   - 效果：`APC_LEVEL` 的 `CcScheduleReadAhead` 顺序读预读 IRP 投递全程无锁、不自旋等待，从架构层面杜绝 `0x133` 与高 IRQL 锁反转。
2. **`ResumeLetters` 写前保护（`322` §5 P1-6 加固）**：
   - `src/driver/rbattach.c`：`RbResumeTrack` 在 `ZwOpenKey` / `ZwQueryValueKey` 发生非 `STATUS_OBJECT_NAME_NOT_FOUND` 的瞬态错误时直接中止并记录日志，绝不用空串覆写既有 `Parameters\ResumeLetters`。

## §2 真机边界

- 本环境无 WDK/MSVC 工具链，需在 Windows 端重编译并签名 `RAMBlockCache.sys`（同步运行 `check_stack_frame_budget.py`）后再于可回滚环境实机验收。
