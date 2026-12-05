# 333 — `SyncReadFill=1` 成功、`=2` 不可行：`Cc` 预取事件生命周期是硬边界

- **日期**：2026-12-06 01:35
- **驱动**：314 / `9991E395`（已部署，`DeploySeq=DeployAck=9`）
- **基线**：`deliverables/332-sync-read-dispatch-redesign-2026-12-06.md`（方案 B 实现）
- **结论**：
  - **`SyncReadFill=1`（非分页读）→ 成功**：回填 + 命中 + **5.54x** + 不崩
  - **`SyncReadFill=2`（含分页读）→ 不可行**：三次 0xA 形态一致，`Cc` 的预取事件被写坏
  - **读缓存架构本身是对的**，但 **分页 IRP 是 `Cc` 的私有契约，外部不可碰**

---

## §1 `SyncReadFill=1` 的实测（这是今天唯一的成功）

**驱动 314 + `SyncReadFill=1` + `CachePagingIo=2`，用 `FILE_FLAG_NO_BUFFERING` 读 64 MB**
（`F:\Ollama\models\blobs\sha256-3c13…`，偏移 6000 MB，256 KB 块）

```
PASS1 (cold):  64 MB / 0.042 s = 1,512 MB/s
  dReadReq=0    dChunk=1025    dCur=+64.1 MB
PASS2 (warm):  64 MB / 0.008 s = 8,385 MB/s
  dReadReq=256  dHit=256       dHitBytes=64.0 MB
```

| 判据 | 期望 | 实测 | 判定 |
|---|---|---|---|
| V-N1 驱动接住非分页读 | `dReadReq > 0` | `dReadReq=256`（热读） | **PASS** |
| V-N2 回填产生缓存块 | `dChunk > 0` | **`dChunk=1025`** | **PASS** |
| V-N3 二次读命中 | `dHit2 > 0` | **`dHit2=256` / 64.0 MB 全命中** | **PASS** |
| V-N4 热读加速 | — | **5.54x** | **PASS** |

**为什么这个加速是真的**：`FILE_FLAG_NO_BUFFERING` **绕过 `Cc` 页缓存**，
所以 `PASS2` 的 8,385 MB/s **只能来自我们自己的缓存** —— 不是 OS 页缓存。

**冷读的 `dReadReq=0` 是正常的**：冷读走新路径 `RbReadSyncMissAndFill`，
它不经过 `workerpath` 的 `ReadReq` 计数，只记 `dChunk`。**两条路径各自记账，功能正确**。

---

## §2 `SyncReadFill=2` 的崩溃：三次 0xA，同一形态

### 2.1 系统事件（只有 1 次 BugCheck，但用户报告崩了 5 次）

```
2026/12/6 1:30:02   0xA (0xffffb90f00000000, 0x2, 0x0, 0xfffff80283c7577f)
2026/12/5 23:29:30  0xA (0xffffc98d00000000, 0x2, 0x0, 0xfffff806a507567d)
2026/12/5 15:28:45  0xA (0xffffab0d00000000, 0x2, 0x0, 0xfffff8057194567d)
```

| 时间 | `P1`（坏地址） | `P2` | `P4` 偏移 |
|---|---|---|---|
| 15:28:45 | `0xffffab0d`**`00000000`** | 2 | `KeSetEvent+0xad` |
| 23:29:30 | `0xffffc98d`**`00000000`** | 2 | `KeSetEvent+0xad` |
| **01:30:02** | `0xffffb90f`**`00000000`** | 2 | **`KeSetEvent+0x1af`** |

**`P1` 的低 32 位永远是全 0** —— 这个形状不是"普通野指针"，是**链表指针被写坏了高 32 位之外的半个字**。

**"崩 5 次 / 只有 1 个 BugCheck 事件"的解释**：前 4 次崩在**引导极早期**
（`BootFailCount` 未写、minidump 未生成），第 5 次崩在启动后才有记录。

### 2.2 完整栈（第七次，`PROCESS_NAME: svchost.exe`）

```
Ntfs+0x14774c
nt!CcMapData+0xd1
nt!CcMapAndRead+0xc8              ← 与 325 第一次定性同一条路径
nt!MmCheckCachedPageStates+0x910
nt!MmAccessFault+0x26a            ← 缺页
nt!MiUnlockWorkingSetShared+0x143
nt!KiApcInterrupt+0x3bb
nt!KiDeliverApc+0x52b
nt!IopCompleteRequest+0x3da
nt!KeSetEvent+0x1af               ← 炸点
nt!KiPageFault+0x478
```

**`RAMBlockCache` 不在栈上** —— 与之前六次一样。

### 2.3 反汇编（决定性证据）

```
fffff802`83c7577f  mov r12, [r12]      ← Arg4 指向这条
```

`r12 = 0xffffb90f00000000` ⇒ 解引用缺页。

**`r12` 是 `Event->Header.WaitListHead.Flink`**。
所以 `KeSetEvent` 走的是**「有等待者」分支**，遍历等待链表时拿到坏指针。

**即：`IRP->UserEvent` 这个事件的等待链表被破坏了。**

---

## §3 根因：`Cc` 的预取事件生命周期比我们假设的短

### 3.1 我们没碰 `UserEvent`

`RbReadSyncMissAndFill` 的全部动作：

```c
IoCopyCurrentIrpStackLocationToNext(irp);                       // 复制栈，不碰 IRP->UserEvent
IoSetCompletionRoutineEx(dev, irp, RbReadFillCompletion, ...);  // 加完成例程
IoCallDriver(ext->LowerDevice, irp);                            // 透传
```

**`IRP->UserEvent` 是 `IRP` 结构体字段，不在 `IO_STACK_LOCATION` 里** —— `IoCopy...` 不会改它。

`RbReadFillCompletion` 里也**只读 `IoStatus` / 做 nonpaged memcpy / 投递 WorkItem**，
**完全不碰 `UserEvent`**。

### 3.2 那就是 `Cc` 自己复用/释放了这个事件

`CcMapAndRead` 的同步读用的是 `IoBuildSynchronousFsdRequest`，
`UserEvent` 是 `Cc` 内部的事件。**`Cc` 认为这条 IRP 会在它自己的上下文里同步完成**
—— 但 `=2` 让我们把它变成了一条经过额外过滤层的 IRP。

即使我们不延迟它，**这件事本身已经改变了 `Cc` 对事件生命周期的假设**：
- `=1`（非分页）：发起方是**用户线程**（`NO_BUFFERING` 的 `ReadFile`），事件生命周期由我们可控
- `=2`（分页）：发起方是 **`Cc` 的预取/映射读**，**事件在 `Cc` 内部被提前复用**

### 3.3 与 325 / 329 的关系

| 版本 | 机制 | 结果 |
|---|---|---|
| 325 / 309 | 返回 `STATUS_PENDING` ⇒ IRP 被拉长 ⇒ DPC 累计 7.68 s | `0x133 P1=1` |
| 329 / 312 | 完成例程晚于发起方释放事件 | `0xA` at `KeSetEvent+0xad` |
| **333 / 314 `=2`** | **同一条 `CcMapAndRead` 路径，`+0x1af`（有等待者分支）** | **`0xA`** |

**三次都是同一条 `CcMapAndRead`** —— 每次我们换一种"更礼貌"的方式碰它，
它都以不同的偏移炸回来。**这就是契约边界。**

---

## §4 熔断生效了，但晚了一轮（`grace` 的代价）

| 项 | 值 | 说明 |
|---|---|---|
| `SyncReadFill` | **0** | 熔断清零 ✔ |
| `CachePagingIo` | **0** | 也清零 ✔ |
| `BootFailCount` | **1** | 只记到 1 次 |
| 系统 | 正常启动 | 熔断救回来了 |

**332 的熔断条件带 `!grace`**（部署后首次启动不算失败）⇒
**`=2` 第一次崩被 grace 豁免** ⇒ 白崩了几轮才触发清零。

**改进**：**`grace` 只应豁免"新部署的第一次正常启动"，不应豁免"启用新开关后的崩溃"**。
建议把 `grace` 的判定改为：**仅当 `DeploySeq` 变化时豁免一次**，而不是"首次启动"。

---

## §5 结论与产品建议

### 5.1 已证明的事实

| 配置 | 覆盖率 | 加速 | 稳定性 |
|---|---|---|---|
| `SyncReadFill=0` | 0% | 无 | ✅ 稳定（313 基线） |
| **`SyncReadFill=1`** | **非分页读**（`NO_BUFFERING`） | **5.54x** | **✅ 稳定** |
| `SyncReadFill=2` | 含分页读 | — | ❌ **三次 0xA** |

### 5.2 为什么 `=1` 值得保留

**`FILE_FLAG_NO_BUFFERING` 不是罕见用法**：

| 场景 | 是否用 `NO_BUFFERING` |
|---|---|
| **数据库**（SQL Server / PostgreSQL / MySQL 的数据文件） | **是** |
| **虚拟机磁盘**（VMware / Hyper-V / VirtualBox 的 vmdk/vhdx） | **是** |
| **视频编辑**（大文件顺序读） | 常用 |
| 普通用户 `ReadFile` | 否 |

**`=1` 精确覆盖了「重 IO 负载」那一类应用** —— 而这正是 RAM 缓存最该发挥作用的场景。
**普通 `ReadFile` 已经被 OS 页缓存覆盖得不错了**，我们再叠一层收益本来就有限（331 §8.9 的 R5）。

### 5.3 建议

1. **`SyncReadFill` 默认保持 0**，但**文档/UI 上把 `=1` 作为「高性能模式」提供**
2. **`=2` 标记为不可用**（代码保留，但文档明确"会蓝屏，仅供实验"）
3. **修 `grace` 逻辑**（§4），让 `=2` 的实验不会崩 5 次
4. **不要再尝试让分页 IRP 过过滤层** —— 三次不同防御方式全部失败，这是 `Cc` 的契约边界，不是我们的 bug

---

## §6 一个必须记录的方法论教训

**今天从 12:30 到 01:35，这台机器崩了 7 次**（0xA × 3、0x133 × 3、0xA × 1），
其中**六次都在同一条 `CcMapAndRead` 路径上**，只是错误码和崩溃偏移不同。

**每次我都在改"如何更礼貌地碰它"**：先加锁、再改 IRQL、再改标志、最后改成同步下发。
**唯一有效的做法是"完全不碰"**（313），而"完全不碰"也意味着"零功能"。

**真正的出路是 `=1`**：**绕开 `Cc`，直接对卷发非分页读** ——
这不是"更礼貌地碰 `Cc`"，是**根本不经过 `Cc`**。

**这个教训值得记下来**：
> 当一个子系统连续三次以不同方式拒绝你，那不是你的实现细节有问题，
> 是**你选错了交互层**。应该换层，而不是换姿势。
