# 329 — 第六次崩溃：`0xA` 于 `KeSetEvent+0xad`（`UserEvent` 生命周期错位）

- **日期**：2026-12-05 23:29:30（dump 时间），23:35 定性
- **错误码**：**`IRQL_NOT_LESS_OR_EQUAL (0xA)`**（**不是 0x133**）
- **驱动**：**312** / `B09FEE42…` / 209,632 B（`0x40` 判据已生效）
- **配置**：`CachePagingIo = 2`
- **证据**：`C:\Users\陈\Desktop\120526-33625-01.dmp` 4,610,476 B（minidump 已够，栈在崩溃 CPU）

---

## §0 一句话

**`312` 确实消除了 `0x133`（错误码变了），但新的 `0xA` 说明还有一类 IRP 被异步化：
`PASSIVE` 级的 `IRP_PAGING_IO` 读（不带 `0x40`）仍然进缓存 → 未命中 → 投递 worker →
异步完成时 `IRP->UserEvent` 已被释放 → `KeSetEvent` 在 DISPATCH 级读到坏指针 → `0xA`。**

---

## §1 dump 参数

```
IRQL_NOT_LESS_OR_EQUAL (0xA)
Arg1 = 0xFFFFC98D00000000    ← 被访问的地址（内核段 + 低 32 位全 0）
Arg2 = 0x2                   ← 出错时 IRQL = DISPATCH_LEVEL
Arg3 = 0
Arg4 = 0xFFFFF806A507567D    ← 出错指令 = nt!KeSetEvent+0xad
PROCESS_NAME: pwsh.exe
IMAGE_NAME:   Ntfs.sys
FAILURE_BUCKET_ID: AV_VRF_Ntfs!unknown_function
```

**注意**：`READ_ADDRESS` 解析失败（`Unable to get MiVisibleState` / `NonPagedPoolStart` 等），
说明这份 dump 缺少内存管理器的可见状态 —— **但栈和参数足够定性**。

---

## §2 完整栈（从下往上）

```
Ntfs+0xcd63                              ← Ntfs 复制读
nt!CcCopyReadEx+0x169
nt!CcMapAndCopyFromCache+0x136
nt!CcFetchDataForRead+0x135
nt!MmWaitForCacheManagerPrefetch+0x71    ← ★ 在等「缓存管理器预取」
nt!KeLeaveGuardedRegion+0x29
nt!KiCheckForKernelApcDelivery+0x32      ← 离开 guarded region 后交付 APC
nt!KiDeliverApc+0x52b
nt!IopCompleteRequest+0x3da              ← ★ IRP 完成例程
nt!KeSetEvent+0xad                       ← ★ 在 DISPATCH 级访问坏指针
nt!KiPageFault+0x478
nt!KiBugCheckDispatch+0x69
nt!KeBugCheckEx
```

**这条路径是 `Cc` 的「预取等待」**：`MmWaitForCacheManagerPrefetch` 等预取完成，
APC 交付时 `IopCompleteRequest` 完成 IRP 并 `KeSetEvent` 唤醒等待者 —— 就在这一步炸了。

---

## §3 `KeSetEvent` 为什么会 0xA（反汇编证据）

```
nt!KeSetEvent:
fffff806`a507560a  mov rax, cr8          ← 保存当前 IRQL
fffff806`a5075613  mov ecx, 2
fffff806`a5075618  mov cr8, rcx          ← ★ 自己把 IRQL 抬到 DISPATCH(2)
fffff806`a5075634  lock bts dword ptr [rsi], 7   ← 原子置位 Event
fffff806`a5075644  mov eax, dword ptr [r15]      ← 读 Event+4
...（+0xad 处访问 0xFFFFC98D00000000）
```

**两条关键事实**：

1. **`Arg2 = 2` 不是我们抬的**，是 **`KeSetEvent` 内部 `mov cr8, 2` 抬的** ——
   所以「高 IRQL」这一条是 `KeSetEvent` 的固有行为，不是调用方越权。
2. **`Arg1 = 0xFFFFC98D00000000` 的低 32 位全为 0**，这个形状**不是 `Event + 小偏移` 能产生的**
   —— 它是 **`Event` 内部某个指针字段被写坏**（典型是等待链表的 `Flink`/`Blink`）。

**`Event` 的来源**：`IopCompleteRequest` 用的是 **`IRP->UserEvent`**。

---

## §4 根因：`PASSIVE` 的分页读仍被异步化 → `UserEvent` 生命周期错位

### 4.1 312 修了什么

```c
if (sp->MajorFunction == IRP_MJ_READ &&
    (irp->Flags & IRP_SYNCHRONOUS_PAGING_IO)) {     /* 0x40 读 */
    return RbDispatchPassthrough(ext, dev, irp);    /* 同步透传 */
}
if (irp->Flags & IRP_PAGING_IO) {                   /* 其余分页 IO */
    if (CachePagingIo == 0 || (== 2 && curIrql != PASSIVE_LEVEL))
        return RbDispatchPassthrough(...);          /* 非 PASSIVE 也透传 */
    /* ← PASSIVE 的 IRP_PAGING_IO 落到下面：进缓存 */
}
```

**312 只堵住了 `0x40` 这一类。** `PASSIVE` 级、**不带 `0x40`** 的 `IRP_PAGING_IO` 读
**仍然落到缓存路径** ⇒ 未命中 ⇒ `IoMarkIrpPending` + `RbSubmitIo` ⇒ **异步**。

### 4.2 为什么异步化会炸在 `KeSetEvent`

```
① 分页读 IRP 带 IRP->UserEvent（内核/用户提供，生命周期由发起方管理）
② 我们返回 STATUS_PENDING，把 IRP 投给 worker
③ 发起方（Cc 的预取等待）在 MmWaitForCacheManagerPrefetch 上等待
④ 但 UserEvent 的持有方可能在 IRP 完成前就释放/复用了它
⑤ worker 完成后 IopCompleteRequest → KeSetEvent(UserEvent)
⑥ UserEvent 已经是坏指针（低 32 位全 0）
⑦ KeSetEvent 在 DISPATCH 级访问它 → 缺页 → 0xA
```

**`=0` 时不炸**：分页读全透传，IRP 在发起方还活着的上下文里**同步完成**，`UserEvent` 有效。

### 4.3 为什么 `312` 没覆盖到

`0x40`（`IRP_SYNCHRONOUS_PAGING_IO`）只标记「**同步**分页读」。
**`Cc` 的预取路径里还有「异步分页读」**（不带 `0x40`），它们同样**不能被我们异步化**。
312 的判据只认 `0x40`，因此漏了这一类。

---

## §5 修法

### 5.1 推荐：`CachePagingIo=2` 对**所有分页 IRP 一律透传**

```c
/* [329] 分页 IRP 的 UserEvent 生命周期由发起方管理，任何异步化都会踩坏它。
 * 结论：CachePagingIo=2 只缓存「非分页」的 PASSIVE 读（用户态 ReadFile），
 * 分页 IRP 无论是否带 0x40、无论 IRQL，全部同步透传。 */
if (irp->Flags & IRP_PAGING_IO) {
    RbNoteBypass(ext, RB_BYPASS_PAGING);
    return RbDispatchPassthrough(ext, dev, irp);
}
```

**这会让 `=2` 的语义变成**：**只加速用户态普通文件读**（`IRP_MJ_READ` + `IRP_SYNCHRONOUS_API` + 无 `IRP_PAGING_IO`）。

**代价**：失去所有分页读（缓存管理器参与的读）的加速。
**收益**：彻底消除 `0x133` 与 `0xA` 两类崩溃 —— 因为**我们不再对任何分页 IRP 做异步**。

### 5.2 为什么这仍然有加速价值

| 场景 | 是否分页 IRP | `=2`（新语义） |
|---|---|---|
| 用户 `ReadFile`（普通文件） | 否 | ✅ **进缓存** |
| 数据库读页（非映射） | 否 | ✅ 进缓存 |
| `mmap` 缺页读 | **是** | ❌ 透传 |
| `Cc` 预取 / `CcCopyReadEx` | **是** | ❌ 透传 |
| 元数据读 | 否/部分 | 部分进缓存 |

**用户态普通读是产品的主要卖点，它不在分页 IRP 里** —— 所以这个取舍保住了核心价值。

### 5.3 不要做的事

- **不要再试图用 `0x40` 之外再加一个标志**去区分 `Cc` 的预取 —— 预取的标志组合不稳定，
  实测已经出现「有 `0x40` 无 `0x2`」的异常组合
- **不要相信 `!analyze` 的 `IMAGE_NAME: Ntfs.sys`** —— Ntfs 只是栈上的调用者，`KeSetEvent` 才是炸点

---

## §6 六次崩溃的完整演进

| 次序 | 配置 | 错误码 | 关键参数 | 归因 | 判定 |
|---|---|---|---|---|---|
| 1 | `=1` | `0xA` | IRQL2 读 paged | `ERESOURCE` 缺临界区 + PAGED | ✅ 306/304 修 |
| 2 | `=2`(309) | `0x133` | `P1=0` 单 DPC | ~~`RbSubmitIo` 自旋锁~~ | ❌ 被第 3 次证伪 |
| 3 | `=2`(310) | `0x133` | `P1=1` 7.68s | ~~缺页读在 APC~~ | ❌ 被第 4 次证伪 |
| 4 | `=2`(311) | `0x133` | `P1=1` 7.68s | ~~IRQL 判据~~ | ❌ 被 `!irp` 证伪 |
| 5 | `=2`(311) | `0x133` | `P1=1` | **`IRP_PAGING_IO` 缺失** | ✅ 327 定性 |
| **6** | **`=2`(312)** | **`0xA`** | **`KeSetEvent+0xad` 坏 `UserEvent`** | **PASSIVE 分页读仍异步化** | **本文档** |

**`0x133` 消失了** —— 这是 312 的真实成效。新暴露的是**同一类错误的另一个表现**：
把「发起方要求同步完成」的 IRP 异步化。

---

## §7 这次取证用了什么（对比前几次）

| 命令 | 得到什么 | 前几次是否用过 |
|---|---|---|
| `!analyze -v` + 符号 | 栈 + blame（blame 常错） | ✅ 用过 |
| **`u nt!KeSetEvent L40`** | **出错函数的指令流，看到 `mov cr8,2`** | ❌ **本次首次用** |
| `Arg1..Arg4` 逐项解读 | 被访问地址 / IRQL / 指令地址 | ✅ |

**关键**：`Arg2=2` 表面上像"调用方 IRQL 太高"，**反汇编后才知道是 `KeSetEvent` 自己抬的**。
**参数只能给出"发生了什么"，指令流才能给出"是谁做的"。**

---

## §8 下一步

1. **改 `rbio.c`**：`if (irp->Flags & IRP_PAGING_IO)` 分支**无条件透传**（§5.1），把 `0x40` 单独判据并入这一条
2. 编译 → 签名 → 部署 → 重启
3. **设 `CachePagingIo=2`** → 读**用户态普通文件**（`ReadFile`，非 mmap）
4. 判据：`ReadReq` 增长 / `ChunkCount>0` / 二次读 `ReadHit>0`，且**不崩**

**这次如果成功**，`=2` 的语义就明确了：**只加速用户态读，不碰任何分页 IRP**。

**如果还崩**，那说明连「非分页的用户读」也不能异步 —— 需要重新设计整个读缓存的分发模型，
而不是继续调开关。
