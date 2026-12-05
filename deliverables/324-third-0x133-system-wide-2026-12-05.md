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
4. `ResumeLetters` 仍会被清空（`ResumeLetters=''`，第三次确认），P1-6 的 310 加固**没有阻止它**（详见 §7）。

---

## §6 三次蓝屏的演进表（供接手人一眼看全）

| 次序 | 时间 | 配置 | 错误码 | 参数关键 | 我的归因 | 结果 |
|---|---|---|---|---|---|---|
| 1 | 15:26 | `=1` | `0xA` | IRQL 2 读 paged 地址 | `ERESOURCE` 缺临界区 + PAGED | 306/304 修了，`=1` 不再验证 |
| 2 | 19:22 | `=2`（309） | `0x133` | `P1=0` 单 DPC 超时 | `RbSubmitIo` 自旋锁 | 310 改无锁 |
| **3** | **21:26** | **`=2`（310 无锁）** | **`0x133`** | **`P1=1` 系统级 7.68 秒** | **未定位** | **待符号** |

**第 2 次的归因被第 3 次证伪。** 这提醒：单点归因 + 立刻修，容易修错对象。
**下一次必须先拿栈，再改代码。**

---

## §7 `ResumeLetters` 第三次被清空：310 的 P1-6 加固**没有覆盖真正的路径**

### 7.1 事实（三次观测）

| 时刻 | `Parameters\ResumeLetters` |
|---|---|
| 17:26（手动 attach D 后） | `EFND` |
| 19:24（第二次 0x133 之后） | **`''`** |
| 21:2x（第三次 0x133 之后） | **`''`** |

**每次崩溃后必空** —— 这不是偶发。

### 7.2 310 改了什么

`rbattach.c:596-620`（`RbResumeTrack` 的读段）：

```c
st = ZwOpenKey(&h, KEY_QUERY_VALUE, &oa);
if (!NT_SUCCESS(st)) {
    if (st != STATUS_OBJECT_NAME_NOT_FOUND) {
        RbLog(2, ..., L"resume list update aborted: ZwOpenKey failed (preserving existing)");
        return;                                  // ← 非 NAME_NOT_FOUND 才中止
    }
} else {
    st = ZwQueryValueKey(...);
    if (NT_SUCCESS(st)) { ...读值... }
    else if (st != STATUS_OBJECT_NAME_NOT_FOUND) {
        ZwClose(h);
        RbLog(2, ..., L"resume list update aborted: ZwQueryValueKey failed (preserving existing)");
        return;                                  // ← 同上
    }
}
```

**它防的是**：「注册表读取发生**瞬态错误**时，不要用空列表覆写既有值」。

### 7.3 为什么没拦住（看全驱动只有一处写入）

`grep ResumeLetters` 显示**全驱动唯一写入点**是 `rbattach.c:639 / :641`，都在 `RbResumeTrack` 里：

```c
/* 重建：保留其它字母，按需加入/移除目标字母 */
for (i = 0; i < n; i++) {
    if (cur[i] == up) continue;
    if (j < 30) out[j++] = cur[i];
}
if (add && j < 31) out[j++] = up;
out[j] = 0;

if (j == 0) {
    /* 列表空：写空串（保留值存在，避免读回错误） */
    st = RbRegSetValue(&key, L"ResumeLetters", REG_SZ, out, sizeof(WCHAR));   // ← :639 写空
} else {
    st = RbRegSetValue(&key, L"ResumeLetters", REG_SZ, out, (j + 1) * sizeof(WCHAR));  // ← :641
}
```

**关键**：`add == FALSE`（detach）且列表里只剩目标字母时，`j == 0` ⇒ **合法地写空串**。

**310 的修复只覆盖「读失败时中止」，完全没有覆盖「detach 时清空」这条合法路径。**

### 7.4 崩溃后变空的两种可能（并列，未验证）

| # | 路径 | 是否被 310 拦 |
|---|---|---|
| A | 崩溃→重启时 PnP remove 卷 ⇒ `RbVolumeRemove` → detach 各卷 → `RbResumeTrack(FALSE)` → 逐个清空 | ❌ **不拦**（这是设计上的合法路径） |
| B | 崩溃本身导致注册表 hive 未落盘 ⇒ 值丢失 ⇒ 重启读到 `NAME_NOT_FOUND` ⇒ `cur` 空 ⇒ 写空 | ❌ **不拦**（`NAME_NOT_FOUND` 在 310 里是"允许继续"的分支） |

**两条路径都绕过 310 的加固**：一条是合法清空，一条是读 `NAME_NOT_FOUND`（310 明确允许继续）。

### 7.5 为什么 17:26 那次没空

17:15 重启后 `ResumeLetters='EFND'` 是**正常关机重启**（`LastCleanShutdown=1`？实际读的是 0）。
正常重启时 PnP 的 remove 顺序与崩溃重启不同，或 hive 已落盘 ⇒ 值保住。

**这一点也没有直接证据**，只是与"崩溃必空、正常重启保留"的观察一致。

### 7.6 结论与修法建议

**结论：310 的 P1-6 没有修到根。** 它防的是"瞬态读错误"，而实际清空走的是
「detach 合法写空」或「hive 丢失后读 NAME_NOT_FOUND」。

**修法（按代价）**：

1. **`RbResumeTrack` 入口加日志**：记录 `letter` / `add` / 当前列表 / 调用者（attach / detach / remove）。
   崩溃前后读日志即可确定走的是 A 还是 B。
2. **若是 A（detach 清空）**：崩溃/关机路径上的 detach **不应写空**——加"关机/崩溃中"标志，
   或只在 `add=FALSE && j==0 && !ShuttingDown` 时才写空。
3. **若是 B（hive 丢失）**：`RbRegSetValue` 后补 `ZwFlushKey`，让值在崩溃前真正落盘。
4. **兜底**：`RbLoadResumeLetters` 读到空时，**不要**因此停掉自动挂载——
   改为"空列表 ⇒ 按 `AutoAttach` 语义扫描全部数据卷"，避免"一次崩溃 = 永久不自动挂载"。

**第 4 条是产品层面的止损**：即使值丢了，也不该让用户每次崩溃后都要手动挂载。

---

## §8 本节给"下一次实验"的硬约束

1. **`CachePagingIo` 保持 0**，直到拿到 0x133 的符号栈。
2. **`ResumeLetters` 的漂移不影响读缓存验证** —— 需要时用 `AutoAttach=1` 手动触发一轮挂载即可。
3. **不要在缺 ntoskrnl 符号时重复 `=2`** —— 得到的 dump 一样不可解析。
4. 任何"修了某处"的结论，**必须能被下一次事故证伪**才算合格；
   322 → 310 这一轮就是被证伪的例子。
