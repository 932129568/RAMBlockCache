# 320 — 307 残留风险清单 + `CachePagingIo=2` 的 IRQL 边界说明

- **日期**：2026-12-05 17:50（GMT+8）
- **驱动**：`f8a64fdbdd53fa4359377ecb569672170ff75aa3d85a75a61bca2d8849cb716c`
  （205,824 B，**未签名**；上一版部署件 306 为 `4BF9B015…` / 207,584 B）
- **前置**：`deliverables/318-all-issues-and-closure-plan-2026-12-05.md`（全问题与 8 步）、
  `deliverables/319-paging-io-safe-default-and-bsod-hardening-2026-12-05.md`（上游 307 说明）

---

## §1 问题：`> PASSIVE_LEVEL 的分页 IO 仍被 rbio.c:452 拦死` 是什么意思

### 1.1 这句话的来源

`=2` 档位在 `rbio.c:452` 的实际判据：

```c
if ((irp->Flags & IRP_PAGING_IO) &&
    (g_Rb.Config.CachePagingIo == 0 ||
     (g_Rb.Config.CachePagingIo == 2 && KeGetCurrentIrql() != PASSIVE_LEVEL))) {
    RbNoteBypass(ext, RB_BYPASS_PAGING);
    return RbDispatchPassthrough(ext, dev, irp);   // 透传，不进缓存
}
```

> **`=2` 的含义**：只有当「这是分页 IO」**且**「当前 IRQL 不是 PASSIVE」时才透传。
> 换言之，**PASSIVE 级的分页 IO 是进缓存的**。

### 1.2 IRQL 是什么，为什么它决定能不能缓存

IRQL（Interrupt Request Level）是 CPU 上的中断优先级，x64 上常见三档：

| IRQL | 名称 | 关键约束 |
|---|---|---|
| **0** | `PASSIVE_LEVEL` | 线程可被挂起、可触发缺页、可分页内存可访问 |
| **1** | `APC_LEVEL` | 线程仍可被调度但限制更多；访问分页内存有风险 |
| **2** | `DISPATCH_LEVEL` | **不可被挂起**；**访问分页内存直接 0xA** |

**为什么分页 IO 要区分 IRQL**：
分页 IO 的本质是"内存不在物理页里，需要从磁盘调进来"。处理它时必须能让线程等待磁盘。
- 在 **PASSIVE**：可以等 → 正常处理 → 可以安全地读写缓存结构
- 在 **APC/DISPATCH**：不能等 → 只能直接交给下层驱动透传，**不能碰缓存**

这就是 `=2` 的物理依据：**在低 IRQL（能安全操作缓存）时才缓存，高 IRQL 一律透传**。

### 1.3 一句话回答

> 「被拦死」指的是 **APC 及以上的分页 IO 不缓存** —— 其中**主要是 `Cc` readahead（顺序读预读）**。
> **用户态普通文件读与脏页回刷（`Cc` lazy write）都在 PASSIVE 级，仍然进缓存。**
> ⇒ 读缓存的核心场景、以及回写模式的脏页回刷，**都没有**被拦掉；
> 被拦掉的是**顺序读预读**，这是真实损失（详见 §2.1 的修正）。

---

## §2 会影响什么（逐场景评估）

### 2.1 被拦掉的（APC 级及以上的分页 IO）

> **修正（2026-12-05 17:52）**：初版把「APC 级分页 IO」笼统写成「写回」，并据此得出「零影响」——**这是错的**。
> Windows 里发起分页 IO 的组件 IRQL 并不一样：**`Cc` lazy write 在 PASSIVE**、
> **`Cc` readahead 在 APC**。下表按组件重写。

| 组件 | 典型 IRQL | `=2` 下 | 后果 |
|---|---|---|---|
| **`Cc` lazy write**（`CcLazyWriteThread` 系统线程） | **PASSIVE** | ✅ **仍进缓存** | **脏页回刷不受影响**（延迟写/合并写有效） |
| `Mi` modified page writer | PASSIVE | ✅ 仍进缓存 | 同上 |
| **`Cc` readahead**（`CcScheduleReadAhead`） | **APC** | ❌ **透传** | **顺序读预读失效** |
| 某些 write-behind 完成路径 | APC | ❌ 透传 | 写完成后续不再进缓存 |
| MEMORY.DMP / 休眠文件写入 | APC/DISPATCH | ❌ 透传 | 有益：本就该绕过缓存 |

**关键结论**：`=2` 拦掉的主要是**顺序读预读（readahead）**，**不是脏页回写**。
脏页回刷在 PASSIVE 级仍进缓存 ⇒ **回写模式（`WriteBack=1`）的收益不受 `=2` 影响**。
但**「预读被拦」对「大文件顺序读」是真实性能损失**。

**数据安全澄清**：被拦下的 IO 走 `RbDispatchPassthrough` —— **直接交给下层磁盘驱动**，
**数据一个字节都不丢**。透传 = 不经过缓存层，不是丢弃。脏页在任何姿态下都必须落盘。

### 2.2 仍然缓存的（PASSIVE 级分页 IO）—— 这才是读缓存的价值

| 场景 | 是否覆盖 |
|---|---|
| 用户态 `CreateFile` + `ReadFile`（顺序/随机） | ✅ 覆盖 |
| 程序加载 DLL/EXE 的映像读 | ✅ 覆盖 |
| `mmap` 缺页读（用户线程触发） | ✅ 覆盖 |
| 数据库/游戏读资源文件 | ✅ 覆盖 |
| 文件系统元数据读 | ✅ 覆盖 |

### 2.3 结论

**`=2` 的覆盖面与「读缓存」的收益面高度重合，但不等于没有损失：**

| 项 | 状态 |
|---|---|
| 用户读（PASSIVE） | ✅ 覆盖 |
| **脏页回刷 lazy write（PASSIVE）** | ✅ **仍进缓存** ⇒ **回写模式收益保留** |
| **顺序读预读 readahead（APC）** | ❌ **失效** ⇒ 大文件顺序读性能损失 |
| 当前 `WriteBack=0` 直写（无脏页） | 此刻损失为零 |
| **一旦开回写 + 顺序读** | **损失出现**（预读失效） |

**初版写「被漏掉的主要是写回，零影响」是错的**：漏掉的是**预读**，而预读在顺序读场景有真实收益。
「零影响」只在「直写 + 随机读」这个组合下成立。

---

## §3 能不能解决「APC 级也缓存」

### 3.1 技术上可行，但代价已由 15:26 的事故标定

要让 APC 级分页 IO 进缓存，必须保证**缓存数据结构在 APC 级绝对安全**：

- 所有 `ERESOURCE` 必须在 `KeEnterCriticalRegion` 内获取（306 已修）
- 所有访问的数据必须在 nonpaged（304 已把 3 处 `POOL_FLAG_PAGED` 改掉）
- 所有代码路径不得在 APC 级以上触发分页

**这三条同时成立才安全**。而 `=1`（全放行）就是"不区分 IRQL 全缓存"，它触发了 0xA —— 说明当时三者至少缺一项。

### 3.2 初版「不建议做」的理由已被推翻

| 原理由 | 实际 |
|---|---|
| 收益为零（认为 APC 级只有写回） | **不成立**：APC 级主要是 **readahead 预读**，对顺序读有实打实的收益 |
| 风险已实证（`=1` 崩过） | 成立，但 `=1` 是**全放行**；只放开 readahead 一条风险面小得多 |
| 无法离线验证 | 成立 |
| 违反最小改动 | 成立 |

⇒ 「收益为零」这一条**是错的**，不能拿它当"不做"的依据。正确的说法是「**收益真实，但要分步取**」。

### 3.3 建议：不是「不解决」，而是「分两步取」

**第 1 步（现在做）**：先证明 `=2` 在 PASSIVE 下稳定 —— 307 待验。这是基线，风险最低。
判据见 §5：`ReadReq` 增长 / `ChunkCount>0` / 二次读 `ReadHit>0`。

**第 2 步（基线之后）**：单独评估 **APC 级 readahead**。
306 已修 `ERESOURCE` 临界区、304 已把 PAGED 分配清零 —— **这两条正是 APC 级安全的前提**。
届时**可能只需放开 readahead 那一条特定 IRP**，而不是像 `=1` 那样不分 IRQL 全放行。
风险面比 `=1` 小得多，收益（顺序读预读）是真实的。

**永远禁止**：`=1`（全放行）。它不分 IRQL，已用 15:26 的蓝屏证明代价。

**前置条件**：第 2 步必须建立在"第 1 步已经有真机数据"之上，且仍需可回滚环境。

---

## §4 307 的残留风险清单（6 条）

### R1 — 熔断只覆盖"引导期失败"，不覆盖运行期崩溃

```c
// rbdriver.c:440-442
if (fails >= 1 && !grace && RbRegGetDW(L"CachePagingIo", 0) != 0) {
    RbRegSetDW(L"CachePagingIo", 0);   // 复位
}
```

`fails` 来自 `BootFailCount`，由 `boot_guard` / 驱动在**引导期**判定。
若 `=2` 在**运行期**（用户读文件时）触发崩溃，`fails` 不会 +1 ⇒ **熔断不生效** ⇒ 重启后仍是 2。

**缓解**：`=2` 只让 PASSIVE 级进缓存，且 `ERESOURCE` 已在 306 修复；
运行期崩溃概率显著低于 `=1`。但**不是零**。

### R2 — 307 全部改动未经真机验证

上游 319 文档自述：「本环境无 WDK/MSVC 工具链，需在 Windows 端重编译并签名后再于可回滚环境实机验收」。
⇒ 这份驱动是**编译通过**，不是**运行验证通过**。

### R3 — `ResumeLetters` 修复未验证

`RbLoadResumeLetters` 改为只在 `ZwOpenKey` 成功或 `STATUS_OBJECT_NAME_NOT_FOUND` 时才置
`s_ResumeLoaded = 1`。逻辑上能修掉"瞬态失败锁死空串"，但**没有真机证据**。

### R4 — MDL 透传路径是新增分支

`RbMapIrpBuffer` 失败时改为 `RbForward(ext->FilterDevice, irp)` 直接透传原始 MDL。
这条分支在**内存极端紧张**时才走到，历史上没跑过 ⇒ 可能有未预料的 IRP 生命周期问题。

### R5 — `AutoMemory` 与 `CacheSizeMB` 的优先级仍未运行验证

307 只写了契约注释（`rbconfig.c`）：`AutoMemory=1` 由 `dynamic_limit` 主导。
安装器同时写 `AutoMemory=1` + `CacheSizeMB=2048` ⇒ **实际以哪个为准，未验证**。

### R6 — 客户机仍未复验（318 的 P0-1 / P0-2）

INF 复制修复（`-Path` + 哈希校验 + 先清目录）与自签名检测（`$isSelfSigned`）都只在代码层修好，
**客户机从未成功装过一次**。

---

## §5 验证判据（部署 307 后必须逐条过）

### 5.1 读缓存是否真的生效（唯一判据：驱动统计，不认吞吐比）

| 判据 | 命令 | 期望 |
|---|---|---|
| 1 | `POST /rb/rpc {method:4}` | `CachePagingIo = 2` |
| 2 | 读一个 D/F 盘的大文件（冷区，>100 MB） | `/api/stats` 的 **`ReadReq` 增长** |
| 3 | 同上 | `ChunkCount > 0`、`CurBytes > 0` |
| 4 | **再读同一区段** | **`ReadHit > 0`**、`ReadHitBytes > 0` |

**四条全过 = 读缓存真的工作了**；任何一条不过，都要先查 `rbio.c:452` 的判据是否被别的条件短路。

### 5.2 熔断是否在（可选验证，高风险）

**不要主动制造引导失败来测熔断。** 只做只读检查：`Parameters\BootFailCount` 应为 0、
`FilterArmed` 与 `DeploySeq/Ack` 自洽。

### 5.3 卷挂载

| 判据 | 期望 |
|---|---|
| `GET_VOLUMES` 的 `D` | `Attached=1` 且手动读时 `ReadReq` 会涨（说明 Stream 已建） |
| `ResumeLetters` | 含 `D`（不再为空） |

---

## §6 如果出问题怎么退（按严重度）

| 现象 | 处置 |
|---|---|
| 读缓存不生效（`ReadReq` 不涨） | 先查 `GET_CONFIG.CachePagingIo` 是否真为 2；再查卷是否 `Attached=1` |
| 引导期蓝屏 | **熔断应自动复位为 0** ⇒ 第二次引导安全；进入后跑 `RB-restore-paging.cmd` 确认 |
| 运行期蓝屏（读文件时崩） | 重启后**仍是 2**（熔断不覆盖）⇒ **先跑 `RB-restore-paging.cmd`**（把值改 0 + `Enabled=0`）再重启 |
| 完全进不了系统 | WinRE / PE 改离线 hive：`CachePagingIo=0`、`Enabled=0` |

---

## §7 一句话总结

> `=2` 拦掉的是 **APC 级分页 IO，主要是顺序读预读（readahead）**；
> 而 **脏页回刷（lazy write）在 PASSIVE、仍进缓存** ⇒ **回写模式（`WriteBack=1`）不受影响**。
> 这不是缺陷，是「把缓存放在能安全操作它的 IRQL 上」的正确做法。
>
> **但「预读被拦」对顺序读是真实损失**，不能一句「收益为零」带过 —— 初版那样写是错的。
> 正确路径分两步：**先证 `=2` 在 PASSIVE 稳定 → 再单独放开 APC 级 readahead**
> （306 已修 `ERESOURCE`、304 已清零 PAGED，这两条正是前提；风险面远小于 `=1` 全放行）。
>
> **数据安全**：透传 ≠ 丢弃，被拦的 IO 直接落盘。`=1`（全放行）仍然永久禁止。
>
> 307 当前的真正风险不在这一条，而在 **R1（运行期崩溃不在熔断范围）** 与 **R2（未经真机验证）**。
