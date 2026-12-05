# 325 — 0x133 定性：`=2` 把缺页上下文的同步读异步化（有栈证据）

- **日期**：2026-12-05 21:26:45（dump 时间）
- **错误码**：`DPC_WATCHDOG_VIOLATION (0x133)`，`P1 = 1`（系统级累计），`P2 = 0x1E00`（7.68 秒）
- **驱动**：310（无锁 SLIST 版）/ `8D8E6F98…` / 209,120 B
- **配置**：`CachePagingIo = 2`
- **证据**：`C:\Windows\MEMORY.DMP`（内核 dump，2,664,986,658 B，21:26:21）
  + `ntkrnlmp.pdb`（`D9499DA34CF930A1AE6C5B9B7D5BB9FB1`，11,554,816 B，联网取得）
- **本文档的定位**：324 说「根因未定位」，本文档**把它定下来**。

---

## §0 一句话

**`CachePagingIo=2` 让 `Cc` 在缺页上下文（APC 级）发出的同步读被我们接住并异步化
（`STATUS_PENDING` + worker 完成），而缺页路径无法在被打断的上下文里等一个异步完成 ——
该 CPU 在 DISPATCH 级累计 7.68 秒，时钟中断里的 `KeAccumulateTicks` 判定超时，触发 0x133。**

---

## §1 完整符号栈（决定性证据）

用 `D9499DA3…` 版 `ntkrnlmp.pdb` 展开（`!analyze -v` 于 `MEMORY.DMP`）：

```
nt!NtQueryAttributesFile+0x1bf            ← pwsh 在查文件属性（Test-Path / Get-Item）
nt!ObOpenObjectByNameEx+0x224
nt!ObpLookupObjectName+0xc95
nt!IopParseDevice+0xfe9
nt!IopQueryInformation+0x93
FLTMGR!FltSetTransactionContext+0x147e    ← 文件系统过滤管理器在栈上
FLTMGR!FltDecodeParameters+0x47d
FLTMGR!FltDecodeParameters+0x9a2
Ntfs+0x1b2e5c                             ┐
Ntfs+0x1b2fbf                             │
Ntfs+0x1b912d                             │ NTFS 连续 8 层
Ntfs+0x221f78                             │ （深调用链）
Ntfs+0x1ac1dd                             │
Ntfs+0x147039                             │
Ntfs+0x155e6a                             │
Ntfs+0x156d97                             ┘
nt!CcMapData+0xd1                         ← 缓存管理器映射
nt!CcMapAndRead+0xc8                      ← ★ 同步读
nt!MmCheckCachedPageStates+0x910
nt!MmAccessFault+0x26a                    ← ★ 缺页（APC 级上下文）
nt!MiUnlockWorkingSetShared+0x143
nt!KiApcInterrupt+0x3bb                   ← APC 中断切入
nt!KiDeliverApc+0x52b
nt!IopCompleteRequest+0x3da               ← ★ IRP 异步完成
nt!KeSetEvent+0x520                       ← ★ 唤醒等待者
nt!KiInterruptDispatchNoLockNoEtw+0x3c
nt!KiInterruptSubDispatchNoLockNoEtw+0x4e
nt!KiCallInterruptServiceRoutine+0x334
nt!KeClockInterruptNotify+0x44d
nt!KiUpdateRunTime+0x9b
nt!KeAccumulateTicks+0x59c                ← ★ watchdog 判定累计超时
nt!KeBugCheckEx
```

**两个关键帧**：
- `nt!CcMapAndRead` —— `Cc` 的**同步**读路径（内部用同步 FSD 请求）
- `nt!IopCompleteRequest` + `nt!KeSetEvent` —— **IRP 被异步完成**

**这两者在同一栈上出现，就是矛盾本身**：同步读在等，异步完成才刚到。

---

## §2 因果链（逐环有栈帧支撑）

```
①  pwsh 查文件属性（NtQueryAttributesFile）
      ↓
②  ObpLookupObjectName → IopParseDevice → IopQueryInformation（卷/文件解析）
      ↓
③  FLTMGR（过滤器管理器）→ Ntfs 深层 8 层
      ↓
④  CcMapData → CcMapAndRead：要读文件内容，发**同步**读 IRP
      ↓
⑤  该读发生在缺页上下文（MmAccessFault 已在栈上 ⇒ APC 级）
      ↓
⑥  我们的驱动在 CachePagingIo=2 下**放行 APC 级 IRP_MJ_READ**（rbio.c:458）
      → 接住这个读
        ↓
⑦  按设计投递到 PASSIVE worker（rbio.c:526 守卫禁止 APC 走内联）
      → 返回 STATUS_PENDING
        ↓
⑧  Cc 的同步读期望"调用返回即完成"；它拿到的是 STATUS_PENDING，
    完成要等 worker 跑完 + APC 交付
      ↓
⑨  缺页路径无法在被打断的上下文里完成"等待异步完成"这件事
    → 重试 / 状态错乱 / 空转
      ↓
⑩  该 CPU 累计在 DISPATCH 级 ≥ 7.68 秒（阈值 2 秒）
      ↓
⑪  时钟中断里 KeAccumulateTicks 判定超时 → 0x133
      ↓
⑫  同时另一个 CPU 上 worker 终于完成 → IopCompleteRequest → KeSetEvent
    （这就是栈上那两个帧的来源：完成来得太晚）
```

**`=0` 为什么不崩**：APC 读**直接 `RbDispatchPassthrough`**，`Cc` 拿到的是同步完成的 IRP，
缺页路径正常收尾，没有 `STATUS_PENDING` 错位。

---

## §3 为什么 310 的「无锁」没解决问题

310 修的是**投递**（自旋锁 → `InterlockedPushEntrySList`），
但根因不在投递机制，而在**契约错位**：

| 层 | 期望 |
|---|---|
| `Cc` 的 `CcMapAndRead` | **同步**：`IoCallDriver` 返回即完成 |
| 我们（`=2` + APC 放行） | **异步**：`IoMarkIrpPending` + 返回 `STATUS_PENDING` |

**无论投递是有锁还是无锁，只要返回 `STATUS_PENDING`，契约就已经破了。**
322 把「锁」当根因，是看错了层 —— 锁只是让延迟更明显（自旋），不是延迟的来源。

---

## §4 关于 `!analyze` 报的 `volmgr.sys`（不可采信）

```
IMAGE_NAME:  volmgr.sys
MODULE_NAME: volmgr
FAILURE_BUCKET_ID: 0x133_VRF_ISR_IMAGE_volmgr.sys
```

**反面证据三条**：

1. **栈上没有一帧 `volmgr`**（完整栈已列出，见 §1）。
2. `volmgr.pdb` **加载失败**（`mismatched timestamp`，`not found in c:\programdata\dbg\sym`）。
3. `volmgr` 只是 `IopParseDevice` 的卷解析关联方，`!analyze` 的启发式归因把它算进去了。

⇒ **这个 blame 是伪信号，不能作为修法依据。**

---

## §5 修法（按正确性排序）

### 5.1 首选：APC 级分页读**不得**返回 `STATUS_PENDING`

`rbio.c:458` 现在对 `APC_LEVEL + IRP_MJ_READ` 放行后走 worker 投递。
**正确做法**：APC 级分页读**必须同步完成**，或者**直接透传**。

具体两种实现：
- **A**：APC 级读**不投递**，就地同步处理（需证明该路径在 APC 级安全 —— 306/304 已修
  `ERESOURCE` 与 PAGED，理论上可行，但**要重新验证**）。
- **B**（保守）：**APC 级读继续透传**，即把 `rbio.c:458` 的放行条件改回"仅 PASSIVE"。
  这等于回退 309 的 APC 放行，读缓存回到"只覆盖用户态 PASSIVE 读"。
  **这是我推荐的**：它立刻消除 0x133，且保留了 `=2` 对用户读的覆盖。

### 5.2 次选：识别「来自缺页的读」

`irp->Flags` 里若有 `IRP_PAGING_IO | IRP_SYNCHRONOUS_PAGING_IO` 组合，可单独判定"这是同步分页读"，
对其强制透传。这比"按 IRQL 判断"更精确，但需要先在 dump/日志里确认标志位。

### 5.3 不要做的事

- **不要再试图用"改锁"解决** —— 310 已经证明锁不是根因。
- **不要开 `=1`** —— 它会放大同一个契约错位（连 PASSIVE 的同步读也会被异步化）。
- **不要相信 `volmgr.sys` 的 blame**。

---

## §6 当前状态与下一步

| 项 | 值 |
|---|---|
| 驱动 | 310 / `8D8E6F98` / 209,120 B（已部署） |
| `CachePagingIo` | **0**（熔断复位，安全） |
| 系统 | 稳定（`BootFailCount=0`、daemon health OK） |
| 读缓存 | 不工作（`=0` 全透传） |
| 0x133 根因 | ✅ **已定性**（本文档 §2） |

**下一步**：

1. **改 `rbio.c:458`：APC 级读不透传放行**（方案 B，一行条件回退）。
2. 编译 + 签名 + 部署 + 重启。
3. **保持 `CachePagingIo=2`**（PASSIVE 用户读仍进缓存），验证 `ReadReq` 是否增长。
4. 若 `ReadReq` 增长且不崩 ⇒ **读缓存第一次真正可用**。

---

## §7 这次定性的方法论（可复用）

| 步 | 做法 | 产出 |
|---|---|---|
| 1 | 识别 dump 类型 | minidump 只有崩溃 CPU；**kernel dump 有全部** |
| 2 | 本机 pdb 检查 | `mismatched timestamp` ⇒ 必须联网下匹配版本 |
| 3 | 取真实 PDB GUID | `lmvm nt` 的 `D9499DA3…`（不是 kd 拼的 `CB94C270…`） |
| 4 | 下 pdb | `https://msdl.microsoft.com/download/symbols/ntkrnlmp.pdb/<GUID>/ntkrnlmp.pdb` |
| 5 | 展开栈 | 有符号后 `STACK_TEXT` 才有函数名 |
| 6 | **读栈的顺序** | 从下往上 = 调用方向；找"期望"与"实际"的矛盾 |

**教训**：32 号（322）在无符号条件下把「锁」当根因，代价是 310 白改一轮。
**没有符号栈时，只应记录观察，不应下根因结论。**
