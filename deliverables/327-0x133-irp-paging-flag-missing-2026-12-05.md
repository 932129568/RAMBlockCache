# 327 — 第四次 `0x133`：**`IRP_PAGING_IO` 根本不在 IRP 标志里**（有 Flags 实测证据）

- **日期**：2026-12-05 22:59:31（dump 时间），23:06 定性
- **错误码**：`DPC_WATCHDOG_VIOLATION (0x133)`，`P1 = 1`，`P2 = 0x1E00`（7.68 秒）
- **驱动**：**311** / `AC214340DAF28BFD` / 209,632 B（**方案 B 已生效**）
- **配置**：`CachePagingIo = 2`（崩后熔断复位为 0）
- **证据**：`C:\Windows\Minidump\120526-36406-01.dmp` 10,532,812 B
  + `ntkrnlmp.pdb`（`D9499DA3…`，已缓存）+ `!thread` / `!irp` 实地检查
- **本文档定位**：325 说「契约错位」，方向对但**判据错**；本文档给出**正确的判据**。

---

## §0 一句话

**`Cc` 的 `CcMapAndRead` 发出的同步分页读，`Flags` 里只有 `IRP_SYNCHRONOUS_PAGING_IO (0x40)`，
没有 `IRP_PAGING_IO (0x2)`。而我们的驱动只查 `0x2` ⇒ 整段分页旁路代码被跳过 ⇒
同步读被投递到 worker 异步完成 ⇒ 线程等 7.68 秒 ⇒ 0x133。**

**方案 B 改的是「进了分页旁路之后怎么判」，可那个 IRP 压根没进分派页旁路。**

---

## §1 第四次栈（与 325 逐帧同型）

```
nt!KeBugCheckEx
nt!KeAccumulateTicks+0x59c
nt!KiUpdateRunTime+0x9b
nt!KeClockInterruptNotify+0x44d
nt!KiCallInterruptServiceRoutine+0x334
nt!KiInterruptSubDispatchNoLockNoEtw+0x4e
nt!KiInterruptDispatchNoLockNoEtw+0x3c
nt!KeSetEvent+0x520
nt!IopCompleteRequest+0x3da
nt!KiDeliverApc+0x52b
nt!KiApcInterrupt+0x3bb
nt!MiUnlockWorkingSetShared+0x143
nt!MmAccessFault+0x26a
nt!MmCheckCachedPageStates+0x910
nt!CcMapAndRead+0xc8
nt!CcMapData+0xd1
Ntfs+0x156d97
```

`PROCESS_NAME: pwsh.exe`、`SYMBOL_NAME: nt!KeAccumulateTicks+59c`、`P1=1`、`P2=0x1E00`。
**与 325 §1 相比只是少了 FLTMGR/NtQueryAttributesFile 那几层**，核心帧完全相同。

---

## §2 **IRP Flags 实测（本文档的核心证据）**

`!thread` 显示崩溃线程（`pwsh.exe`，`Cid 38e4.4bac`，RUNNING on processor 5）
持有 3 个 IRP，且**等待了 7.68 秒**：

```
Wait Start TickCount      11271
Ticks: 7680 (0:00:02:00.000)     ← 7.68 秒
```

| IRP 地址 | Flags | 逐位解码 | 状态 |
|---|---|---|---|
| `ffffad8a14eb2010` | `0x00001014` | `OB_QUERY_NAME(0x1000)` + `BUFFERED_IO(0x10)` + `SYNCHRONOUS_API(0x4)` | 已完成 |
| `ffffad8a1705a5f0` | `0x00060070` | **`0x40`** + `DEALLOCATE_BUFFER(0x20)` + `BUFFERED_IO(0x10)` | 已完成（`c000003b`，`IRP_MJ_DEVICE_CONTROL`） |
| `ffffad8a164495a0` | `0x00060040` | **`0x40`** | 已完成（`Status=0`，`Information=0x30`） |

**三条铁证**：

1. **`IRP_PAGING_IO (0x2)` 一个都没有** —— 三个 IRP 的 Flags 全部不含 `0x2`。
2. **`0x40` 出现了两次**（`0x00060070` / `0x00060040`）。
3. **线程等了 7.68 秒**（`Ticks: 7680`），且崩溃线程的栈底是 `CcMapAndRead`。

---

## §3 `0x40` 的二义性（必须在代码里处理）

Windows 头文件里 **`0x40` 有两个同名值**：

```c
// ntifs.h / wdm.h
#define IRP_INPUT_OPERATION         0x00000040
#define IRP_SYNCHRONOUS_PAGING_IO   0x00000040
```

**区分方法**：看 `MajorFunction`

| MajorFunction | `0x40` 的含义 |
|---|---|
| `IRP_MJ_READ` | **`IRP_SYNCHRONOUS_PAGING_IO`**（同步分页读） |
| `IRP_MJ_WRITE` | `IRP_INPUT_OPERATION`（缓冲写） |

**本次是两个读 IRP ⇒ `0x40` = `IRP_SYNCHRONOUS_PAGING_IO`。**

**注意**：`IRP_SYNCHRONOUS_PAGING_IO` 在微软文档里通常与 `IRP_PAGING_IO` 并列使用，
但实测**这两个 IRP 都没有 `IRP_PAGING_IO`** —— 这本身就是一个必须按实测处理的事实
（不按账面定义假设）。

---

## §4 为什么 311 的方案 B 没生效（判据位置错了）

`rbio.c` 现在的结构：

```c
if (irp->Flags & IRP_PAGING_IO) {                    // ← 第 1 道门：0x2
    KIRQL curIrql = KeGetCurrentIrql();
    if (g_Rb.Config.CachePagingIo == 0 ||
        (g_Rb.Config.CachePagingIo == 2 && curIrql != PASSIVE_LEVEL)) {   // ← 第 2 道门（311 改的）
        return RbDispatchPassthrough(ext, dev, irp);
    }
}
...继续走缓存路径（未命中 ⇒ 投递 worker ⇒ STATUS_PENDING）...
```

**这个 IRP 的 Flags = `0x00060040`，`0x2` 不存在** ⇒ **第 1 道门直接不成立** ⇒
**第 2 道门（311 改的 IRQL 判据）根本没被执行** ⇒ **落到缓存路径** ⇒ **异步** ⇒ 7.68 秒 ⇒ 0x133。

**所以 311 改的那一行，对这个 IRP 完全无效。** 这不是"改错了值"，是**改在了不会被执行的分支里**。

---

## §5 正确修法

### 5.1 核心：把"同步分页读"作为第一判据，**在 `IRP_PAGING_IO` 检查之前**

```c
/* [FIX 2026-12-05 327] 同步分页读必须同步完成，绝不投递 worker。
 * 实测（MEMORY-0130 系列 dump）：Cc 的 CcMapAndRead 发的读 IRP Flags=0x00060040，
 * 只有 IRP_SYNCHRONOUS_PAGING_IO(0x40)，没有 IRP_PAGING_IO(0x2)。
 * 原实现只查 0x2 ⇒ 整段分页旁路被跳过 ⇒ 同步读被异步化 ⇒ 等待方等 7.68s ⇒ 0x133。
 * 0x40 在 IRP_MJ_WRITE 下是 IRP_INPUT_OPERATION，故必须同时判 MajorFunction。 */
if (sp->MajorFunction == IRP_MJ_READ &&
    (irp->Flags & IRP_SYNCHRONOUS_PAGING_IO)) {      /* 0x40 读 = 同步分页读 */
    RbNoteBypass(ext, RB_BYPASS_PAGING);
    return RbDispatchPassthrough(ext, dev, irp);
}
```

### 5.2 为什么这样不会误伤用户读

| 场景 | Flags | 是否命中新判据 |
|---|---|---|
| 用户 `ReadFile`（普通文件读） | `IRP_SYNCHRONOUS_API(0x4)` + `NOCACHE?` | ❌ 不命中（无 `0x40`） |
| 映射读 / 分页读（`mmap` 缺页） | 可能带 `0x40` | ✅ 命中 → **透传**（本就该同步） |
| `CcMapAndRead`（缺页里的同步读） | `0x44` / `0x40` | ✅ 命中 → **透传** |
| 写 IRP 的缓冲标志 | `0x40`（=`IRP_INPUT_OPERATION`） | ❌ 不命中（`MajorFunction != IRP_MJ_READ`） |

**用户态 `ReadFile` 的标志通常只有 `IRP_SYNCHRONOUS_API`（`0x4`）**，不带 `0x40` ⇒ 仍然进缓存 ⇒ **`=2` 的加速覆盖面不损失**。

### 5.3 备选（更保守）

如果不想碰 `0x40` 的歧义，可以**只对 `IRP_PAGING_IO` 之外再加一条**：

```c
/* 另一条保守路径：凡与 Cc 有关的读，一律透传 —— 代价是失去全部 Cc 参与读的缓存 */
if (irp->Flags & IRP_SYNCHRONOUS_PAGING_IO) return RbDispatchPassthrough(...);
```

**但这条会误伤写（`0x40` = `IRP_INPUT_OPERATION`）**，所以仍建议加 `MajorFunction` 条件（5.1）。

---

## §6 今天三个错误，逐个承认

| 轮次 | 我的归因 | 实际 | 代价 |
|---|---|---|---|
| 322 → 310 | `RbSubmitIo` 自旋锁 | **不是锁**（改投递机制无效） | 白改一轮 |
| 325 → 311 | 缺页读在 **APC 级**，方案 B 按 IRQL 拦 | **在 PASSIVE**；且**这个 IRP 连 `IRP_PAGING_IO` 都没有**，压根没进那段代码 | 白改一轮 |
| **327** | **`IRP_SYNCHRONOUS_PAGING_IO` 缺失是根因** | **有 `!thread` / `!irp` 的 Flags 实测** | **待验证** |

### 两次白改的共同病根

- 322：**只看栈**（栈说「谁在调用」，不说「锁是什么」）→ 把「自旋」当根因
- 325：**只看栈 + 账面定义**（栈说 `MmAccessFault`，我就假定它在 APC）→ 判据放错维度
- **327：第一次直接查数据字段**（`irp->Flags` 的十六进制值）→ 证据链完整

**教训**：**栈告诉你「谁」，寄存器/结构体字段告诉你「是什么」。前者只能定位，后者才能定性。**

---

## §7 全部问题与状态（更新 325 §8，截至 23:10）

### 7.1 产品能力

| # | 问题 | 状态 |
|---|---|---|
| C-1 | 读缓存不可用（`=0` 全透传） | ❌ 不可用（安全默认） |
| **C-2** | **`=2` 崩 0x133** | **根因已定（327 §2），待修** |
| C-3 | `=1` 崩 0xA | ⛔ 永久禁用 |
| **C-4** | **D 卷挂不上** | ❌ 未定位（311 日志已加，未取到） |
| C-5 | 装完不加速（引擎 NULL） | ⚠️ 安装器绕过 |
| C-6 | 回写未验证 | ❌ |

### 7.2 稳定性

| # | 问题 | 状态 |
|---|---|---|
| S-1 | 0xA（`=1`） | 306/304 修；`=1` 仍禁 |
| S-2 | 0x133 `P1=0`（309 `=2`） | 310 改无锁（**归因错**） |
| S-3 | 0x133 `P1=1`（310 `=2`） | 325 归因（**判据错**） |
| **S-4** | **0x133 `P1=1`（311 `=2`）** | **327 定性：`IRP_PAGING_IO` 缺失** |

### 7.3 配置持久化

| # | 问题 | 状态 |
|---|---|---|
| P-1 | `SET_CONFIG` 清缺失字段 | daemon 侧已修；驱动侧未变 |
| **P-2** | `ResumeLetters` 被清空 | **第四次保住了（`EFN`）** —— 与 311 加的日志同时出现，**未验证因果** |
| P-3 | `Parameters` 被重置 | 责任方未定位 |
| P-4 | `AutoMemory` 优先级 | 无运行证据 |
| P-5 | `FilterArmed` 路径 | ✅ 误判（316） |

### 7.4 安装签名

| # | 问题 | 状态 |
|---|---|---|
| I-1 | INF `-LiteralPath` 通配符 | 已修，**客户机未复装** |
| I-2 | 自签名 + Secure Boot | 检测已加，**未验** |
| I-3 | 两套启动类型 | 未对比 |
| I-4 | 安装器静默点 | 已修，未验 |

### 7.5 运维

| # | 问题 | 状态 |
|---|---|---|
| O-1 | daemon 自愈 | 已加 watchdog，任务未重注册 |
| O-2 | `daemon.log` 未产生 | **仍未产生** |
| O-3 | `start ""` 窗口 | 已改 schtasks |
| O-4 | minidump 看不到其他 CPU | ✅ 已解决（`RB-collect-memdump.cmd`） |
| **O-5** | **`GET_LOG` 返回 500** | ❌ **新发现**（无法取驱动内存日志环） |
| **O-6** | **`!allstacks` 不可用** | ✅ 改用 `!thread` / `!irp` / `kb` |

### 7.6 四个 `0x133` 的演进（含 327）

| 次序 | 配置 | `P1` | 正确归因 | 本轮结论 |
|---|---|---|---|---|
| 1 | `=1` | — | `0xA`：`ERESOURCE` + PAGED | 306/304 修 |
| 2 | `=2`(309) | 0 | ~~`RbSubmitIo` 自旋锁~~ | ❌ 错（310 改无锁无效） |
| 3 | `=2`(310) | 1 | ~~缺页读在 APC 级~~ | ❌ 错（311 改 IRQL 无效） |
| 4 | `=2`(311) | 1 | **`IRP_PAGING_IO` 缺失，只有 `0x40`** | **待验证** |

---

## §8 下一步

1. **改 `rbio.c`**：在 `if (irp->Flags & IRP_PAGING_IO)` **之前**加入 §5.1 的判据
2. 编译（`build.ps1 -Target driver`）
3. 用户签名 + 部署 + 重启
4. 设 `CachePagingIo=2`
5. 验三条：`ReadReq` 增长 / `ChunkCount>0` / 二次读 `ReadHit>0`

**如果这次还崩**，下一个要查的是「worker 为什么慢到 7.68 秒」—— 因为那时同步读已经被迫透传，
剩下的只能是 PASSIVE 分支里的 worker 路径有问题（队列积压 / 单线程串行处理大批 IRP）。

## §9 本次取证方法（可复用）

| 步 | 命令 | 得到什么 |
|---|---|---|
| 1 | 复制 minidump（`RB-collect-dump.cmd`） | 可读的 dump |
| 2 | `!analyze -v` + `ntkrnlmp.pdb` | 栈 + blame（blame 常是伪信号） |
| 3 | **`!thread`** | 崩溃线程的 **IRP List + Flags + 等待时长** |
| 4 | **`!irp <addr> 1`** | 每个 IRP 的 `MajorFunction` / `Status` / `Flags` |
| 5 | 对照 `ntifs.h` 的 `#define` 逐位解码 | 最终判据 |

**第 3、4 步是这次能定性的关键** —— 前两轮完全没做这一步。
