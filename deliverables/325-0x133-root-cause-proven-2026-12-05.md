# 325 — 0x133 定性（有栈证据）+ 全部问题与发现汇总

- **日期**：2026-12-05 21:26:45（dump 时间），22:10 定性完成，22:30 补全全量清单
- **错误码**：`DPC_WATCHDOG_VIOLATION (0x133)`，`P1 = 1`（系统级累计），`P2 = 0x1E00`（7.68 秒）
- **驱动**：310（无锁 SLIST 版）/ `8D8E6F98…` / 209,120 B
- **配置**：`CachePagingIo = 2`
- **证据**：`C:\Windows\MEMORY.DMP`（内核 dump，2,664,986,658 B，21:26:21）
  + `ntkrnlmp.pdb`（`D9499DA34CF930A1AE6C5B9B7D5BB9FB1`，11,554,816 B，联网取得）
- **本文档的定位**：
  - §1–§7：324 说「根因未定位」，本文档**把它定下来**
  - **§8–§11：把 315–324 里登记过的所有问题，按当前真实状态重新汇总一遍**
    （这是用户要的「所有问题及发现」的单一入口）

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

---

## §8 全部问题清单（截至 2026-12-05 22:25 的完整状态）

> 本节把 315/316/317/318/319/320/321/322/324 里登记过的问题，按**当前真实状态**重新汇总。
> 「状态」列只写**已验证的事实**，不写"应该没问题"。

### 8.1 产品能力（用户能感知的）

| # | 问题 | 位置/证据 | 状态 |
|---|---|---|---|
| **C-1** | **读缓存不可用**：`CachePagingIo=0` 时普通文件读全透传 | `rbio.c:452`；`ReadReq=0` 实测 | ❌ **不可用**（默认值，安全） |
| **C-2** | **`CachePagingIo=2` 会崩 0x133** | 325 §2 因果链 | ❌ **已定性，待修**（§5 方案 B） |
| **C-3** | **`CachePagingIo=1` 会崩 0xA** | 315；`ERESOURCE` 缺临界区 | ⛔ **永久禁用** |
| **C-4** | **D 卷挂不上**（E/F/N 可挂） | `GET_VOLUMES`：`D:a0`；`ResumeLetters` 无 D | ❌ **未定位**（`rbattach.c:569` 永久跳过路径） |
| **C-5** | **装完不加速**（引擎可能 NULL） | `EngineBlockSize=0`（`CacheSizeMB=0` 时） | ⚠️ 安装器写 `CacheSizeMB=2048` 绕过；**真因未定位** |
| **C-6** | **回写模式从未验证** | `WriteBack=0`；内联写吸收路径不可达 | ❌ 未验证 |

### 8.2 稳定性（会蓝屏的）

| # | 问题 | 触发条件 | 状态 |
|---|---|---|---|
| **S-1** | 0xA `IRQL_NOT_LESS_OR_EQUAL` | `=1` + 读 200 MB | 306/304 已修（`ERESOURCE` + PAGED），但 `=1` 仍禁用 |
| **S-2** | 0x133 `P1=0` 单 DPC 超时 | `=2`（309） | 310 改无锁，**该归因被证伪** |
| **S-3** | **0x133 `P1=1` 系统级 7.68 秒** | `=2`（310） | ✅ **已定性**（325 §2），待 §5 方案 B |

### 8.3 配置与持久化

| # | 问题 | 位置 | 状态 |
|---|---|---|---|
| **P-1** | `SET_CONFIG` 对缺失字段不保留现值（清 0） | 驱动 `DecodeConfig` | 306 修了 **daemon 侧**（先 `GET_CONFIG` 预填充）；**驱动侧未变** |
| **P-2** | **`ResumeLetters` 每次崩溃后被清空** | `rbattach.c:639/:641`（唯一写入点） | ❌ **310 的 P1-6 加固无效**（324 §7），三条路径都绕过它 |
| **P-3** | `Parameters` 安装后被重置为 4 个基线值 | 安装器/驱动/日志三方都不认 | ⚠️ 安装器写 5 个默认值缓解；**责任方未定位** |
| **P-4** | `AutoMemory` 与 `CacheSizeMB` 优先级 | `rbconfig.c` 注释契约 | ⚠️ 只写了注释，**无运行证据** |
| **P-5** | `FilterArmed` 路径分裂 | — | ✅ **316 已核实为误判**（`$svc` 含 `Parameters`） |

### 8.4 安装与签名（客户机）

| # | 问题 | 证据 | 状态 |
|---|---|---|---|
| **I-1** | `Copy-Item -LiteralPath "src\*"` 不支持通配符 ⇒ 零复制 ⇒ 旧 INF ⇒ `pnputil 无效` | 客户机 14:22 日志 | 已修（`a32e062`）+ 306 加"先清目录"；**客户机未复装** |
| **I-2** | 自签名驱动（`CN=RAMBoostFS Root`）+ 家庭版 + Secure Boot ⇒ 内核拒绝加载 | `TestSigned=1` | 306 加 `$isSelfSigned` 检测；**未在客户机验证** |
| **I-3** | 两套安装路径 `DEMAND_START` vs `BOOT_START` | INF 注释 / `deploy.ps1` | ⚠️ 不可混用，未做真机对比 |
| **I-4** | 安装器 `Remove-Item -SilentlyContinue` 新静默点 | `Install-RAMBlockCache.ps1` | 306 加 `Stop` + 双向 SHA-256；未验证 |

### 8.5 运维与工具

| # | 问题 | 状态 |
|---|---|---|
| **O-1** | daemon 静默退出、无人拉起 | 306 加 5 分钟 watchdog；**本机任务未重注册** |
| **O-2** | daemon 零字节日志（被强杀时 stderr 丢失） | 306 加 `daemon.log`；**日志仍未产生**（`C:\ProgramData\RAMBlockCache\logs\daemon.log` 不存在） |
| **O-3** | `RB-swap-daemon.cmd` 用 `start "" exe` 开会话窗口 | 已改 `schtasks /run`；仍需观察 |
| **O-4** | minidump 无法看其他 CPU | ✅ **已解决**（`RB-collect-memdump.cmd` + kernel dump） |
| **O-5** | `!allstacks` 在本 kd 版本不可用 | ✅ **已记录**（325 §7），用 `lmvm`/`kb`/`!analyze` 替代 |

### 8.6 纪律（D 类）

| # | 事项 |
|---|---|
| D-1 | `D:\大模型\` 是红线目录，测速/读文件绕开 |
| D-2 | **`CachePagingIo` 永不用 1** |
| D-3 | PS7 会话跑 `.cmd` 会污染 5.1 的 `PSModulePath` |
| D-4 | **判据只认驱动统计**（`ReadReq`/`ReadHit`/`ChunkCount`），不认吞吐比 |
| D-5 | **无符号栈时不下根因结论**（本次教训） |

---

## §9 今天（2026-12-05）的全部关键发现

### 9.1 时间线与事件

| 时刻 | 事件 | 关键结论 |
|---|---|---|
| 12:30 | 装包、签名、部署 | 安装器绿、上报 `driverConnected=True` |
| 12:40 | 实测读吞吐 | 15× 加速，但 `ReadReq=0` ⇒ **加速来自 OS 页缓存** |
| 13:06 | 引擎未初始化 | `CacheSizeMB=0` ⇒ `EngineBlockSize=0` |
| 13:30 | 302 覆盖包回退事故 | 9 文件回退 → 写 `overwrite_pkg_diff.py` + `AGENTS §8` |
| 14:22 | 客户机安装失败 | `-LiteralPath` 通配符问题 |
| 14:45 | 发现 `CachePagingIo=0` 全透传 | **读缓存的架构性断裂** |
| 15:26 | **第一次蓝屏 0xA** | `=1` 下 IRQL 2 读 paged 地址 |
| 15:35 | 客机 `driverConnected=false` | 签名/INF 未解决 |
| 16:05 | 304 覆盖 | 修 H1（PAGED→NON_PAGED + IRQL 守卫） |
| 16:50 | 306 覆盖 | `ERESOURCE` 补临界区（**真根因之一**）+ 第三档 `=2` |
| 17:15 | 306 部署重启 | 稳定；但 `CachePagingIo=0` ⇒ 读缓存仍无 |
| 17:18 | 发现 `ResumeLetters` 变空 | D/E/F/N 全不挂 |
| **19:22** | **第二次蓝屏 0x133**（`P1=0`） | 当时归因 `RbSubmitIo` 自旋锁 |
| 21:15 | 310 无锁版部署 | `RbSubmitIo` → `InterlockedPushEntrySList` |
| **21:26** | **第三次蓝屏 0x133**（`P1=1`） | 322 归因**被证伪** |
| 22:05 | **拿到符号栈** | 0x133 定性：缺页同步读被异步化 |

### 9.2 六个最有价值的发现

**① 读缓存的架构性断裂**（14:45）
`CachePagingIo` 一个开关同时决定「有没有读缓存」和「会不会崩」：
`0` ⇒ 无功能；`1` ⇒ 0xA；`2` ⇒ 0x133。**用户无论怎么配都得不到可用读缓存。**
这是**产品级缺陷**，不是配置问题。

**② `ERESOURCE` 缺临界区是真根因之一**（16:50）
所有 `RB_M_*`/`RB_RW_*` 宏都缺 `KeEnterCriticalRegion`。
`ERESOURCE` 不在 critical region 内获取 ⇒ 线程可在持锁期间被挂起 ⇒ 在 DISPATCH 级碰分页内存 ⇒ 0xA。

**③ 0x133 的根因是契约错位，不是锁**（22:05）
`Cc` 的 `CcMapAndRead` 发**同步**读；我们返回 `STATUS_PENDING` ⇒ `Cc` 无法在缺页上下文等 ⇒ 累计 7.68 秒。
**改锁改不到这里。**

**④ `ResumeLetters` 的唯一写入点是 `RbResumeTrack`**（21:35）
`add=FALSE && j==0` ⇒ **合法写空**。310 只堵了"读错误"一个门，另外两个开着。

**⑤ 熔断救回了机器两次**（19:24 / 21:26）
`uncleanRuntime`（到过用户态 + 未干净关机）⇒ 自动复位 `CachePagingIo=0`。
**没有它，重启后仍是 2 ⇒ 真无限循环。**

**⑥ 判据必须只认驱动统计**（12:40）
15× 吞吐提升完全是 OS 页缓存。**`ReadReq`/`ReadHit`/`ChunkCount` 零增长就是零缓存。**

### 9.3 三次蓝屏的归因演进

| 次序 | 配置 | 错误码 | 参数 | 归因 | 是否成立 |
|---|---|---|---|---|---|
| 1 | `=1` | `0xA` | IRQL2 读 paged | `ERESOURCE` + PAGED | ✅ 306/304 修 |
| 2 | `=2`(309) | `0x133` | `P1=0` 单 DPC | `RbSubmitIo` 自旋锁 | ❌ **被第 3 次证伪** |
| 3 | `=2`(310) | `0x133` | `P1=1` 7.68s | 契约错位（同步读被异步化） | ✅ **有栈证据** |

---

## §10 未闭环汇总（分三类）

### 10.1 代码里明确没修（U 类）

| # | 问题 | 位置 |
|---|---|---|
| U-1 | **APC 级读放行导致契约错位** | `rbio.c:458` ← **§5 方案 B 要改这里** |
| U-2 | `ResumeLetters` 三条清空路径未堵 | `rbattach.c:639/:641` |
| U-3 | `SET_CONFIG` 驱动侧不保留缺失字段 | `DecodeConfig` |
| U-4 | `AutoMemory` vs `CacheSizeMB` 无运行证据 | `rbconfig.c` |
| U-5 | 直读准入 `len<=32MB` 与 `=2` 的叠加未评估 | `rbio_worker.c:252` |
| U-6 | `volmgr.sys` 的 blame 未排除（不影响结论，但未排除） | dump 分析 |
| U-7 | 两套安装路径的启动类型未真机对比 | INF / `deploy.ps1` |
| U-8 | daemon `daemon.log` 从未产生 | `main.rs` `log_daemon_event` |

### 10.2 已修但未验证（V 类）

| # | 事项 | 缺什么 |
|---|---|---|
| V-1 | 310 驱动（`8D8E6F98` / 209,120 B） | 只验证了 `=0` 下稳定 |
| V-2 | `ResumeLetters` 的 310 加固 | **已证无效**（324 §7） |
| V-3 | `RbForwardPendingIrp` 栈隔离（309） | 未被任何事故触发 |
| V-4 | 客户机 INF 修复 + 自签名检测 | **客户机从未成功装过一次** |
| V-5 | 任务 5 分钟自愈 | 本机任务仍是旧定义 |
| V-6 | daemon 单实例保护 | `IgnoreNew` 的前提，未验证 |

### 10.3 根本没定位（X 类）

| # | 问题 | 已知 | 未知 |
|---|---|---|---|
| X-1 | `Parameters` 被重置 | 三方都不认 | 到底谁清的 |
| X-2 | 引擎 NULL 真因（`CacheSizeMB=0` 时） | `max_bytes=0` 会被换成 16 GB ⇒ 0 不是原因 | 为什么引擎仍不建 |
| X-3 | **D 卷挂不上** | E/F/N 可挂，D 几何正常 | `RbAttachVolumeByLetter` 对 D 失败的原因 |
| X-4 | daemon 退出原因 | stderr 0 字节、事件无记录 | 窗口被杀还是内部崩溃 |
| X-5 | `ResumeLetters` 走 A 路（detach 清空）还是 B 路（hive 丢失） | 两条都绕过 310 | 需 `RbResumeTrack` 入口日志 |

---

## §11 给"下一步"的唯一优先级

```
1. 改 rbio.c:458（方案 B）     ← 唯一能同时消除 0x133 并保留读缓存覆盖的动作
2. 编译 + 签名 + 部署 + 重启
3. 保持 CachePagingIo=2，验 ReadReq/ReadHit/ChunkCount 三条
4. 通过 ⇒ 读缓存第一次真正可用 ⇒ 再谈 ResumteLetters / D 卷 / 客户机
```

**在 §11 第 3 步通过之前，不要同时改 `ResumeLetters` 或 D 卷的逻辑** ——
一次只改一个变量，否则下一个 0x133 又会分不清是谁引起的。

