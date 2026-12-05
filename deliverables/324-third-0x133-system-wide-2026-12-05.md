# 324 — 第三次 `0x133`：`P1=1` 系统级 DISPATCH 累计 7.68 秒（未定位）

- **日期**：2026-12-05 21:26:45（dump 时间）
- **错误码**：`DPC_WATCHDOG_VIOLATION (0x133)`，**`P1 = 1`**
- **dump**：`C:\Users\陈\Desktop\120526-40109-01.dmp` 10,536,356 B
  （另在 `C:\Windows\Minidump\` 有同名原件）
- **驱动**：**310** / `8D8E6F98…` / 209,120 B（**无锁 SLIST 版**）
- **配置**：`CachePagingIo=2`（测试者 21:2x 设的，崩后被熔断复位为 0）
- **触发**：`=2` 下读 E/F 盘（E/F/N 已挂，D 未挂）

---

## §0 一句话

**`P1=1` 表示「系统累计在 DISPATCH_LEVEL 或以上停留 7.68 秒」（阈值 2 秒），不是单个 DPC 慢。**
310 已经把 `RbSubmitIo` 改成无锁，所以 **322 的归因被证伪**；新的根因**尚未定位**，因为 dump 缺 ntoskrnl 符号、栈未展开。

---

## §1 dump 参数（可复核）

`DUMP_HEADER64` 解析（`PAGE`/`DU64`，version 15.26100）：

```
BugCheckCode = 0x133  (DPC_WATCHDOG_VIOLATION)
P1 = 0x1              → 系统级累计，不是单 DPC
P2 = 0x1E00 (7680)    → 7.68 秒（阈值 2 秒 = 0x7D0）
P3 = 0xFFFFF806BA6863D0 → nt!DPC_WATCHDOG_GLOBAL_TRIAGE_BLOCK
P4 = 0x0
```

kd 输出（`FAULTING_MODULE: nt`，`MODULE_NAME: nt_wrong_symbols`）：

```
DPC_WATCHDOG_VIOLATION (133)
Arg3: fffff806ba6863d0, cast to nt!DPC_WATCHDOG_GLOBAL_TRIAGE_BLOCK
STACK_COMMAND:  .cxr; .ecxr ; kb
FAILURE_BUCKET_ID: WRONG_SYMBOLS_X64_26100.1.amd64fre.ge_release.240331-1435_...
```

**栈区段只有 `nt+0x4fcc80` / `nt+0x3cbb0c` 这类裸偏移**，`WRONG_SYMBOLS` ⇒ 无 ntoskrnl 符号 ⇒ **无法 unwind 到具体驱动帧**。

### `P1` 三档的语义

| P1 | 含义 | 本次 |
|---|---|---|
| 0 | 单个 DPC 运行超过 2 秒 | — |
| **1** | **系统累计在 DISPATCH 级及以上超过阈值** | **本次** |
| 2 | DPC watchdog 自身未运行 | — |

**这一档意味着**：不是"某一个 DPC 卡住"，而是**整机累计在 DISPATCH 级待了 7.68 秒**。
典型成因：自旋锁被长时间持有、大量中断/DPC 排队、或在 DISPATCH 级做了长操作。

---

## §2 已排除的三条（有代码证据）

### 2.1 `RbSubmitIo` 自旋锁 —— **已排除**

310 已改为无锁：

```c
// rb_common.h:192
DECLSPEC_ALIGN(16) SLIST_HEADER LockFreeQueue;   /* [323 0x133] lock-free submission queue (zero spinlock) */

// rbio_worker.c:1277 / 1298
prev = InterlockedPushEntrySList(&w->LockFreeQueue, &ctx->sle);
if (prev == NULL || ...) KeSetEvent(&w->Wake, IO_NO_INCREMENT, FALSE);
```

`grep KeAcquireSpinLock` 在 `rbio_worker.c` **只命中一行注释**（`rbio_worker.c:29` 的旧说明），
代码里无该调用。⇒ 322 的归因**被本次事故证伪**。

### 2.2 `RbMapIrpBuffer` 在 APC 级 —— **已排除**

`RbMapIrpBuffer` 的全部 4 个调用点：

| 位置 | 上下文 | APC 读可达？ |
|---|---|---|
| `rbio.c:504` | **内联写吸收**（`IRP_MJ_WRITE` + `RbIsWriteBack` + `IRQL <= APC`） | ❌ 当前 `WriteBack=0`，整条不可达 |
| `rbio.c:543` | **读内联快路径**（`len<=1MB`） | ❌ `:525` 守卫要求 `KeGetCurrentIrql() == PASSIVE`（`=2` 下） |
| `rbio_worker.c:412` | worker（PASSIVE） | ✅ 安全 |
| `rbio_worker.c:604` | worker（PASSIVE） | ✅ 安全 |

⇒ `=2` 时 APC 读**不会**走到 `RbMapIrpBuffer`。

### 2.3 缓存层自旋锁 —— **已排除**

```
grep -rn "KSPIN_LOCK|KeAcquireSpinLock|ExAcquireSpinLock" src/core/*.c src/core/include/*.h
→ 零命中
```

缓存层用的是 `rb_rwlock`（`RB_RW_WLOCK` 宏 → `KeEnterCriticalRegion` + `ExAcquireResourceExclusiveLite`，
306 已补临界区）。`ERESOURCE` **不抬 IRQL 到 DISPATCH**，不产生 DISPATCH 累计。

---

## §3 未定位的部分（必须如实说）

**7.68 秒 DISPATCH 累计的来源，没有证据指向任何一处。** 现有候选都缺证据：

| # | 候选 | 为什么不能确认 |
|---|---|---|
| A | worker 线程池在高并发预读下长时间占用，间接压低 DPC 可用时间 | worker 在 PASSIVE，**理论上不阻塞 DPC**；需要 `!dpcs` / 逐 CPU 栈才能证伪或证实 |
| B | `FastMutex`（`CfgLock` / `EngineMutex`）在 APC 级长持有 | `FastMutex` 抬到 APC，**不产生 DISPATCH 累计**；但数值上接近，需栈 |
| C | `KeSetEvent` 在 APC 级引发调度风暴 | `KeSetEvent` 不阻塞；需 DPC 队列长度证据 |
| D | 大量预读 IRP 涌入导致 worker 队列爆炸 | 无队列深度统计（`Pending` 计数未导出） |
| E | 与本驱动无关（硬件/其他驱动） | `=0` 稳定 2 小时、`=2` 必崩 ⇒ 强相关，但**不能排除叠加** |

**结论：不能说"是某一处"。R7 要求没有触发证据不算验证。**

---

## §4 下一步（按代价排序）

### 4.1 拿符号出栈（成本最低、信息量最大）

需要 ntoskrnl 的 PDB（公共符号服务器）：

```
.symfix
.reload
!analyze -v
```

会联网下载 `ntkrnlmp.pdb`（约 40-60 MB）。有了它，`STACK_COMMAND: .cxr; .ecxr ; kb`
就能展开崩溃时的**真实栈**，直接看到 `RAMBlockCache` 是否在栈上、在哪个函数。

**这是唯一能定性的路。**

### 4.2 导出 worker 队列深度（改代码）

给 `GET_STATS` 加 `IoWorkerPending`（各 worker 的 `Pending` 之和）与 `IoWorkerMaxDepth`。
在 `=2` 下复现，看队列是否爆炸。**可证伪候选 D。**

### 4.3 给 `RbDispatchReadWrite` 加 IRQL 采样（改代码）

在分发入口记录 `KeGetCurrentIrql()` 与进入/退出时间差，按 `CachePagingIo` 分桶统计。
如果 APC 读的**分发耗时**异常，就说明问题在分发例程而不是 worker。

### 4.4 逐 CPU DPC 统计

`!dpcs` 或 `!cpuinfo` 能看到每个 CPU 的 DPC 队列长度与运行时长。

---

## §5 硬约束（不变）

1. **`CachePagingIo` 保持 0** —— 当前已是（熔断复位）。
2. **不要在缺符号的情况下再开 `=2`** —— 每次蓝屏只换来同样的无符号 dump。
3. **熔断仍在工作**（`uncleanRuntime` 已两次复位成功），这是目前唯一可靠的安全网。
4. `ResumeLetters` 仍会被清空（`ResumeLetters=''`，第三次确认），P1-6 的 310 加固**没有阻止它**。

---

## §6 三次蓝屏的演进表（供接手人一眼看全）

| 次序 | 时间 | 配置 | 错误码 | 参数关键 | 我的归因 | 结果 |
|---|---|---|---|---|---|---|
| 1 | 15:26 | `=1` | `0xA` | IRQL 2 读 paged 地址 | `ERESOURCE` 缺临界区 + PAGED | 306/304 修了，`=1` 不再验证 |
| 2 | 19:22 | `=2`（309） | `0x133` | `P1=0` 单 DPC 超时 | `RbSubmitIo` 自旋锁 | 310 改无锁 |
| **3** | **21:26** | **`=2`（310 无锁）** | **`0x133`** | **`P1=1` 系统级 7.68 秒** | **未定位** | **待符号** |

**第 2 次的归因被第 3 次证伪。** 这提醒：单点归因 + 立刻修，容易修错对象。
**下一次必须先拿栈，再改代码。**
