# 316 — 304 覆盖审查 + 全问题详解（逐条：改了什么 / 为什么 / 解决了什么 / 还差什么）

- **日期**：2026-12-05 16:05（GMT+8）
- **包**：`RAMBlockCache_V11_0_304_Complete_Overwrite.zip`（2,279,051 B，15:58）
- **比对**：`tools/overwrite_pkg_diff.py` → `TOOL_EXIT=0`（零回退信号）
- **本轮产出**：源码 7 文件已覆盖、驱动已重编（**未签名**）、本文档
- **配套**：`deliverables/315-paging-io-bsod-2026-12-05.md`（0xA 事故分析）、
  `deliverables/314-read-cache-bypass-2026-12-05.md`（读缓存零参与）

---

## §0 怎么读这份文档

本文按两套顺序各写一遍，互不替代：

- **§1 按「包」**：304 改了哪 8 处，每处**为什么改**、**解决了什么**、**还差什么**。
- **§2 按「问题」**：16 个已知问题逐条写**现象 → 证据 → 根因机理 → 304 是否解决 → 缺口**。

**查"这个问题为什么存在"→ §2。查"304 这行改动在干什么"→ §1。**

---

## §1 304 逐处改动详解

### 1.1 `rbio.c:19-22` — `RbGetSysAddr` 修空指针顺序 + 加 `MdlMappingNoExecute`

```c
// 改前
if (irp->MdlAddress)
    if (!irp || !irp->MdlAddress) return NULL;
return MmGetSystemAddressForMdlSafe(irp->MdlAddress, NormalPagePriority);

// 改后
if (!irp) return NULL;
if (irp->MdlAddress) {
    return MmGetSystemAddressForMdlSafe(irp->MdlAddress,
                                        NormalPagePriority | MdlMappingNoExecute);
}
```

**为什么改**：改前第一行 `if (irp->MdlAddress)` **先解引用 `irp`**，下一行才判 `!irp` —— 判空写在解引用之后，等于没有。任何以 `irp == NULL` 进入的调用会先崩在 `irp->MdlAddress` 上。

**为什么加 `MdlMappingNoExecute`**：这是 W^X（写异或执行）加固。`MmGetSystemAddressForMdlSafe` 映射出来的系统地址默认可执行，若驱动在这块内存上有任何指针被劫持，攻击者可直接跳过去执行。加该标志后映射页为不可执行。

**解决了什么**：消除一个"判空顺序错"的潜在空指针崩溃；补齐 MDL 映射的可执行属性。

**还差什么**：**这不是本次 0xA 的原因**。0xA 的 P1 是一个内核数据地址、P3=0（读），与 `irp` 判空无关。此处是顺带加固。

---

### 1.2 `rbio.c:480` — 分页 IO 在高 IRQL 时跳过 `RbFeatAdmit`

```c
// 改前
admitted = RbFeatAdmit(ext);

// 改后
admitted = ((irp->Flags & IRP_PAGING_IO) && KeGetCurrentIrql() > PASSIVE_LEVEL)
           ? TRUE : RbFeatAdmit(ext);
```

**为什么要跳过**：`RbFeatAdmit`（`rbfeat.c`）内部会：

1. 调 `Rb2PidInExcludeDirs()`（可能读路径字符串）
2. 调 `PsGetProcessImageFileName(PsGetCurrentProcess())` —— 访问 `EPROCESS->ImageFileName`

而**分页 IO 的回写方向可以在 `DISPATCH_LEVEL` 或 `APC_LEVEL` 派发**。在 DISPATCH 级触碰可能分页的 `EPROCESS` 或路径字符串，就是 `IRQL_NOT_LESS_OR_EQUAL`。

**为什么是 `IRP_PAGING_IO && IRQL > PASSIVE` 才跳**：非分页 IO 在 PASSIVE 级派发，走完整准入是安全的（能正确排除进程）。只有"分页 + 高 IRQL"这个交集才是危险组合。

**代价**：分页 IO 在高 IRQL 时**不做进程排除** ⇒ 被排除的进程（如杀软、或安装目录自身）在高 IRQL 的分页 IO 会被缓存。这是**用精确性换稳定性**的取舍。

**解决了什么**：**这是 0xA 的第一层修复** —— 去掉"在 DISPATCH 级调用可能分页的函数"这条路径。

**还差什么**：只覆盖了 `RbFeatAdmit` 这一处。**同一条分页 IO 路径后面还有：MDL 映射、缓存查找、chunk 分配、日志格式化**——它们是否也有 DISPATCH 级的分页访问？304 没有逐处审计，只修了最显眼的两个点（1.2 与 1.3）。

---

### 1.3 `rbio.c:525-526` — 内联快路径对分页 IO 要求恰好 PASSIVE

```c
// 改前
... KeGetCurrentIrql() <= APC_LEVEL && len <= (1u << 20)

// 改后
... ((irp->Flags & IRP_PAGING_IO) ? (KeGetCurrentIrql() == PASSIVE_LEVEL)
                                  : (KeGetCurrentIrql() <= APC_LEVEL)) &&
    len <= (1u << 20)
```

**为什么**：内联快路径（内联写吸收 / 就地完成）会在**发起线程上下文**直接操作缓存结构。分页 IO 若在 APC 级进来，走内联会触碰只能在 PASSIVE 访问的数据。改后：分页 IO 只有**恰好 PASSIVE** 才走内联，其余一律走 worker（worker 是系统线程，IRQL 可控）。

**解决了什么**：**0xA 的第二层修复** —— 把"APC 级的分页 IO"从内联路径赶走。

**还差什么**：worker 路径内部的 IRQL 假设未审计（`rbio_worker.c:60/76` 有 `raised = (KeGetCurrentIrql() < DISPATCH_LEVEL)` 的抬升，说明作者知道这里有 IRQL 敏感性，但抬升之后访问的数据是否全部 nonpaged，没有逐项证据）。

---

### 1.4 `rbattach.c:65` — `RbReadRegValue` 的 `POOL_FLAG_PAGED` → `NON_PAGED`

```c
// 改前
copy = ExAllocatePool2(POOL_FLAG_PAGED, qs + sizeof(WCHAR), RB_POOL_TAG);
// 改后
copy = ExAllocatePool2(POOL_FLAG_NON_PAGED, qs + sizeof(WCHAR), RB_POOL_TAG);
```

**为什么**：这是全驱动**唯一的 PAGED 字符串分配点**（315 §5.2 的 H1 物证）。它产出的字符串（`ResumeLetters`、`ExcludeDirs` 之类）会被存进 `g_Rb` 或 `ext`。如果任何一条 IO 路径在 DISPATCH 级读到这些字符串，就是 0xA。

**为什么是"改池"而不是"加 IRQL 守卫"**：守卫只能防住已知读点；改池是**从根上让这块内存不可分页**，任何读点都安全。代价是常驻非分页内存（字符串很小，可接受）。

**解决了什么**：**H1 的根因消除**。加上 1.5 的两处，驱动内**不再有任何 PAGED 分配**。

**还差什么**：改的是"分配点"，`RbReadRegValue` 的调用方是否在 DISPATCH 级调用它、字符串是否被正确释放（`*data` 由谁 `ExFreePoolWithTag`），这两点没在 304 里体现。

---

### 1.5 `rbdriver.c:126,140` — 注册表读取缓冲 `PAGED` → `NON_PAGED`（两处）

**为什么**：同 1.4。注册表读取是驱动最早期（`DriverEntry`）的行为，`PASSIVE` 级，本身安全；但缓冲一旦被缓存到全局指针，后续可能在任意 IRQL 被读。改成 NON_PAGED 是把"未来可能的读点"一并堵死。

**解决了什么**：H1 的补充消除。**驱动内 PAGED 分配从 3 处降为 0 处**（这是本包最实质的安全改善）。

**还差什么**：无（这一项本身完整）。但它**不能**解释引擎 NULL（见 §2 P1-4）。

---

### 1.6 `rbpref.c:181` — 加 `KeGetCurrentIrql() != PASSIVE_LEVEL` 提前返回

```c
+ if (KeGetCurrentIrql() != PASSIVE_LEVEL) return;
```

**为什么**：预取（readahead）逻辑涉及分配与队列操作，只能在 PASSIVE 跑。分页 IO 若在 APC/DISPATCH 进入，提前返回是**最小的安全网**——不预取，但也不崩。

**解决了什么**：防止预取路径在高 IRQL 被误入。

**还差什么**：只是"不进"，没有"该进的没进"的补偿。若分页 IO 在 APC 级频繁到来，预取会长期失效 ⇒ 顺序读性能下降。**没有统计证据表明这一点被评估过**。

---

### 1.7 `rbattach.c:480` / `rbquiesce.c:26` — `initMb` 分支：**无效改动（详述）**

```c
rb_u64 initMb = (g_Rb.Config.CacheSizeMB > 0) ? (rb_u64)g_Rb.Config.CacheSizeMB
                                              : (rb_u64)RB_DEFAULT_CACHE_MB;
cfg.max_bytes = initMb << 20;
```

**看起来**：`CacheSizeMB=0` 时改用默认值，避免 `max_bytes=0`。

**为什么无效**：`RB_DEFAULT_CACHE_MB` 在 `src/ctl/rb_proto.h:96` 的定义是

```c
#define RB_DEFAULT_CACHE_MB     0       /* 0=动态按需增长，绝不固定占满 */
```

**它本身就是 0**。所以：

| `CacheSizeMB` | 改前 `max_bytes` | 改后 `max_bytes` |
|---|---|---|
| 0 | `0 << 20 = 0` | `0 << 20 = 0` |
| 2048 | `2048 << 20` | `2048 << 20` |

**两行完全等价，改动没有任何行为变化。**

**那 `max_bytes=0` 到底意味着什么**：`src/core/cache.c:246`

```c
if (eng->cfg.max_bytes == 0) eng->cfg.max_bytes = ((rb_u64)16ULL << 30);   // 16 GB
```

⇒ **0 会被引擎自己替换成 16 GB**。所以 `max_bytes=0` **不是**"零容量"，**也不是引擎 NULL 的原因**。

**结论**：304 想修"引擎不初始化"，但这条改动**修了个空**。引擎 NULL 另有原因（见 §2 P1-4）。

---

### 1.8 `setup/Install-RAMBlockCache.ps1` — 25 行，四处实质变化

**1.8.1 写默认运行配置**

```powershell
foreach ($defKv in @(
    @{ Name = "Enabled";           Value = 1 },
    @{ Name = "ReadCacheEnabled";  Value = 1 },
    @{ Name = "WriteCacheEnabled"; Value = 1 },
    @{ Name = "AutoMemory";        Value = 1 },
    @{ Name = "CacheSizeMB";       Value = 2048 }
)) {
    if ($null -eq (Get-ItemProperty -Path $paramKey -Name $defKv.Name ...)) {
        New-ItemProperty ... -Value $defKv.Value -Force | Out-Null
    }
}
```

**为什么**：`Parameters` 在安装后只剩 4 个基线值（§2 P1-3），导致 `ReadCacheEnabled`/`CacheSizeMB` 缺失 ⇒ 引擎建不起来。这段补写默认值。

**注意**：用了 `if ($null -eq ...)` 保护 —— **只在缺失时写，不覆盖用户已有配置**。这是正确做法（避免每次都重置）。

**解决了什么**：新装机器不再"装完引擎 NULL"。**这条实质上覆盖了 §2 P1-4 的大部分场景。**

**还差什么**：**P2-1（`SET_CONFIG` 对缺失字段不保留现值）未被修**。安装器写对了初始值，但任何脚本调 `SET_CONFIG` 漏字段仍会把它清零。

**1.8.2 自签名检测**

```powershell
$isSelfSigned = $sig.SignerCertificate -and ($sig.SignerCertificate.Subject -eq $sig.SignerCertificate.Issuer)
Write-Log "INFO" "Driver signature status: $($sig.Status) (selfSigned=$isSelfSigned)"
if ($sig.Status -ne "Valid" -or $isSelfSigned) { ...要求开启 testsigning... }
```

**为什么**：我们的驱动是**自定义根证书签的**（`CN=RAMBoostFS Root`），`Get-AuthenticodeSignature` 返回 `Valid`（因为根证书已导入本机 `Trusted Root`），**但这不等于内核允许加载**。自签名（Subject == Issuer）驱动在 Secure Boot 开启时会被拒绝。改前只判 `Status -ne "Valid"` ⇒ 自签名件会被当成"已签名，无需 testsigning" ⇒ 装成功但重启后驱动加载失败。

**解决了什么**：**这正是 §2 P0-2 的修复**。现在自签名件也会要求 `testsigning on`。

**还差什么**：`bcdedit /set testsigning on` 在 **Secure Boot 开启时会被拒绝**（错误"该值受到安全启动策略保护"）。304 只在前面用 `Test-SecureBootEnabled` 抛错，但**Secure Boot 已开时的指引仍是"去 BIOS 关掉"**（改前代码里那句），没有自动化的替代方案。**客户机是家庭中文版，BIOS 里能否关 Secure Boot 取决于厂商设置**。

**1.8.3 清理 driver 目录残留**

```powershell
Get-ChildItem -LiteralPath $driverDest -Include *.inf,*.sys,*.cat,ramboostsetup.exe -File |
    Remove-Item -Force -ErrorAction SilentlyContinue
```

**为什么**：这是对 §2 P0-1 的**加固**。我们修的 `-LiteralPath` 通配符问题是"复制不成功"；这一段是"复制前先清掉旧文件"，即使复制逻辑再次出错，也不会读到旧 INF。

**解决了什么**：R-INST-2（旧 INF 残留）从"靠哈希校验兜底"升级为"先清后拷"。

**还差什么**：`Remove-Item` 加了 `-ErrorAction SilentlyContinue` —— **如果 sys 正被运行中的驱动占用，删除会失败且不报错**，随后 `Copy-Item` 覆盖也会失败。此时旧 sys 留在原地，新 sys 没进去。**没有对"删除失败"做显式判定**，这是新的静默点。

**1.8.4 计划任务加 5 分钟周期触发器**

```powershell
$td.Settings.MultipleInstances = 2          // IgnoreNew
$td.Settings.ExecutionTimeLimit = "PT0S"    // 不限时
$trg2 = $td.Triggers.Create(1)              // TimeTrigger
$trg2.Repetition.Interval = "PT5M"
$trg2.Repetition.Duration = "P3650D"
```

**为什么**：§2 P1-5。原任务只有 AtStartup + RestartOnFailure，后者覆盖不到"任务已结束后进程退出"（我们实测 daemon 退出 10+ 分钟无人拉起）。

**解决了什么**：daemon 有了真正的看护 —— 每 5 分钟检查，已跑则 IgnoreNew 跳过，没跑则拉起。

**还差什么**：`IgnoreNew` 依赖 **daemon 自身有单实例保护**（端口占用即退出）。这一点没有在本包中验证；若 daemon 无单实例保护，每 5 分钟会多起一个实例。

---

### 1.9 `src/setup/ramboostsetup.c` — 1 行

```c
- { L"CacheSizeMB", 0 },          { L"WriteBack", writeBack }, ...
+ { L"CacheSizeMB", 2048 }, { L"AutoMemory", 1 }, { L"WriteBack", writeBack }, ...
```

**为什么**：原生安装引擎（`ramboostsetup.exe`）自己也会写配置，它原来把 `CacheSizeMB` 写成 0。与 1.8.1 是同一意图的两条路径（PowerShell 安装器 / 原生引擎），必须同时改，否则走不同安装路径得到不同结果。

**解决了什么**：两条安装路径的默认配置一致。

**还差什么**：`AutoMemory=1` 与 `CacheSizeMB=2048` **同时存在**时，驱动以哪个为准？`AutoMemory=1` 表示"按物理内存动态计算"，`CacheSizeMB=2048` 是固定值。**两个字段语义冲突，304 没有说明优先级**。实测 13:06 时 `AutoMemory=1 / CacheSizeMB=0` 得到 `EffectiveCacheMB=39365`（动态算出来的），说明 `AutoMemory` 生效时 `CacheSizeMB` 被忽略。**那设 2048 是否有意义，取决于驱动的判定顺序，这一点未验证。**

---

## §2 全问题详解（16 条）

### 2.1 P0-1 — 客户机装不上：`Copy-Item -LiteralPath` 不支持通配符

| 项 | 内容 |
|---|---|
| **现象** | `pnputil` 报「无法添加驱动程序包: 指定的驱动程序包缺失或无效」，exit 2 ⇒ `Installation failed with exit code 1` |
| **证据** | 客户机 14:22:38 日志；对照实验 `-LiteralPath "src\*" -> copied=False` / `-Path "src\*" -> copied=True` |
| **根因机理** | `-LiteralPath` 把 `*` 当**字面文件名**，不做通配展开 ⇒ `Copy-Item` 找不到名为 `*` 的文件 ⇒ **一个文件都没复制**，且错误被 `$ErrorActionPreference` 吞掉。随后 `$destInf` 指向**上次安装残留的旧完整 INF**（含 `[Manufacturer]`）⇒ `$isPnpInf=true` ⇒ 走 `pnputil` ⇒ 旧 INF 引用的文件已不存在 ⇒ "无效" |
| **为什么难发现** | ① 复制失败是**静默**的（无日志）；② 症状出现在 pnputil 而非复制；③ 包内 INF 本身是 metadata-only（1,268 B），本该判 false——日志里却判 true，这个矛盾才是定位点 |
| **304 状态** | ✅ 我们的修复（`-Path` + 哈希校验 + 判据读源）已在仓库；304 又**加了"先清 driver 目录"**做二重保险 |
| **还差什么** | ① **客户机尚未复装验证**；② 304 的"先清"用 `-ErrorAction SilentlyContinue`，删除失败会静默，随后复制也可能失败——**新的静默点** |

### 2.2 P0-2 — 驱动签名策略：自签名 + 家庭版 + Secure Boot

| 项 | 内容 |
|---|---|
| **现象** | 预计表现：安装器全绿、重启后 `/api/health` 的 `driverConnected=false`，`Get-Service RAMBlockCache` 不 Running |
| **证据** | `Parameters\TestSigned=1`；签名者 `CN=RAMBoostFS Root`（Subject == Issuer ⇒ 自签名）；客户机 `Windows 11 家庭中文版 Build 26300` |
| **根因机理** | Windows 内核驱动加载要求：**WHQL 签名**，或 **`testsigning on` + 非 Secure Boot**。自签名件即使 `Get-AuthenticodeSignature` 返回 `Valid`（因根证书已导入本机 Trusted Root），内核仍会拒绝。**`Valid` ≠ 可加载** |
| **为什么难发现** | 安装器改前的判据只看 `Status -ne "Valid"`，自签名件被误判为"已签名"⇒ 不触发 testsigning 流程 |
| **304 状态** | ✅ 新增 `$isSelfSigned`（`Subject -eq Issuer`）⇒ 自签名也会要求 testsigning |
| **还差什么** | ① `testsigning on` 在 **Secure Boot 开启时会被拒**（"该值受安全启动策略保护"）；304 的指引仍是"去 BIOS 关掉"，**家庭版 BIOS 是否可关取决于厂商**；② **未在客户机验证**；③ 长期方案应是 **WHQL/EV 签名**，`TestSigned=1` 只能作为过渡 |

### 2.3 P1-1 — 读缓存架构性断裂（`CachePagingIo` 两难）

| 项 | 内容 |
|---|---|
| **现象** | 200 MB 冷读后重读，吞吐 477 → 6,288 MB/s（13.18×），但驱动统计 `ReadReq`/`ReadHit`/`ChunkCount` **零增长** |
| **证据** | 314 报告全部数据；`ReadReq=0` 在 4 KB×4000、4 MB、冷区、热区四种组合下均成立 |
| **根因机理** | 普通文件读走的是 **分页 I/O**（`IRP_PAGING_IO`）。`rbio.c:452` 的 `if (!CachePagingIo && IRP_PAGING_IO) → RbDispatchPassthrough` 意味着 **`CachePagingIo=0` 时所有普通文件读都不进缓存**。所以"读缓存"这个功能在默认配置下**等于不存在**。而设为 1 会崩（见 2.4） |
| **为什么这不算配置问题** | 用户无法通过任何配置组合获得"可用的读缓存"：0 ⇒ 无效；1 ⇒ 崩。这是**架构级断裂**，不是参数调优 |
| **304 状态** | ❌ **`rbio.c:452` 一字未改**。304 修的是"开 1 之后不再崩"的两条路径（2.4），**没有动闸本身** |
| **还差什么** | ① 需要判断 `CachePagingIo` 是否可以**默认置 1**（前提是 2.4 真修好）；② 或者把默认读路径从"分页 I/O 全透传"改为"分页 I/O 低 IRQL 时才缓存" |

### 2.4 P1-2 — 0xA 蓝屏：paged-at-DISPATCH / 指针 32 位截断

| 项 | 内容 |
|---|---|
| **现象** | `CachePagingIo=1` 后读 200 MB ⇒ `IRQL_NOT_LESS_OR_EQUAL`，2 分钟内必现 |
| **证据** | dump `DUMP_HEADER64`: `0xA / P1=0xFFFFAB0D00000000 / P2=2 / P3=0 / P4=nt+0x24567D`；`FAULTING_MODULE nt` |
| **根因机理（两条并列）** | **H1**：`DISPATCH_LEVEL` 读 **paged pool**。分页故障不能在 DISPATCH 级处理 ⇒ 立即 0xA。物证：改前驱动内 3 处 `POOL_FLAG_PAGED`（`rbattach.c:65`、`rbdriver.c:126/140`）。<br>**H2**：某处 64 位指针被 32 位截断。物证：`P1` 低 32 位**全 0**，真实池分配不会 4 GB 对齐。<br>崩溃指令在 `ntoskrnl` 说明**最后一跳是系统例程**（memcpy/链表/池管理），驱动只提供了坏参数 |
| **为什么可能是"两者叠加"** | H1 会产生"合法但分页"的地址（低 32 位不必为 0）；H2 会产生"畸形但非分页"的地址。`P1` 同时具备两个特征，说明**至少有一条**成立，也可能两条都在 |
| **304 状态** | ✅ **H1 已修**：三处 PAGED 全部改 NON_PAGED（驱动内 PAGED 分配 = 0）；另加 `RbFeatAdmit` 跳过（2.2）、内联快路径 PASSIVE 要求（2.3）、`rbpref` 守卫（2.6）<br>❌ **H2 完全未动**：没有任何与"指针宽度/截断"相关的改动 |
| **还差什么** | ① **H2 未排除** ⇒ 即使 H1 修好，开 `CachePagingIo=1` **仍可能崩**；② worker 路径内部的 IRQL/池类型未逐项审计；③ **未真机验证**（新驱动尚未签名部署） |

### 2.5 P1-3 — `Parameters` 被重置为 4 个基线值

| 项 | 内容 |
|---|---|
| **现象** | 13:06 安装后 `Parameters` 只剩 `BootFailCount` / `BootGuardVersion` / `HasConfiguredVolumes` / `DirtySnapshotMB`，原 50+ 配置全消失 |
| **证据** | 12:35 与 13:06 两次读同一路径的对比；安装器代码**零 `Remove-ItemProperty`**；驱动**无** `ZwDeleteKey`/`ZwDeleteValueKey`；日志**无**卸载步骤 |
| **根因机理** | **未定位**。三个可能方向都被排除或无法验证：<br>① 安装器删除 ⇒ 代码里没有删除语句；<br>② 驱动删除 ⇒ 无删键调用；<br>③ 服务重装导致键重建 ⇒ 日志无 `sc delete`/卸载步骤 |
| **为什么必须记下来** | 这是"装完不加速"的**上游原因**：配置没了 ⇒ 引擎读不到 `CacheSizeMB` ⇒ `EngineBlockSize=0` |
| **304 状态** | ⚠️ **未解释原因，但缓解了症状**：安装器现在**主动写 5 个默认值**（`Enabled/ReadCacheEnabled/WriteCacheEnabled/AutoMemory/CacheSizeMB=2048`），且只在缺失时写 |
| **还差什么** | ① **"谁清的"仍未定位** —— 这意味着任何**升级安装**仍可能丢用户配置（默认值会补回 5 个，但用户自定义的 `ExcludeDirs`/`BlockSize` 等不会）；② 需要给出"安装前备份 `Parameters`、安装后对账"的机制 |

### 2.6 P1-4 — 引擎不初始化（`EngineBlockSize=0`）

| 项 | 内容 |
|---|---|
| **现象** | 默认安装后 `EngineBlockSize=0`、`EffectiveCacheMB=0`、`ChunkCount=0`、`ReadReq=0`；`SET_CONFIG(CacheSizeMB=8192)` 后立即变为 `4096 / 8192` |
| **证据** | 13:06 与 14:0x 两次 GET_STATS；`SET_CONFIG` 前后对比 |
| **根因机理** | 引擎**只在卷 attach 时创建**（`rbattach.c:489`，持 `g_Rb.EngineMutex`，`if (g_Rb.Engine == NULL)` 一次性判定）。`EngineBlockSize=0` ⟺ `g_Rb.Engine==NULL`（`rbctl.c:81`：`out->EngineBlockSize = eng ? rb_engine_block_size(eng) : 0u`）。而 `cfg.max_bytes` 为 0 时**引擎内部会替换成 16 GB**（`cache.c:246`），所以 **0 不是 NULL 的原因** |
| **为什么难定位** | 两个"0"语义完全不同：`CacheSizeMB=0` 是配置值（会被换成 16 GB）；`EngineBlockSize=0` 是"引擎不存在"。把前者当成后者，就会得出"设个大小就能修"的错误结论 |
| **304 状态** | ⚠️ **`initMb` 改动无效**（`RB_DEFAULT_CACHE_MB=0`，两分支都是 0，见 §1.7）；**但安装器写 `CacheSizeMB=2048` 算是绕开了**（不再为 0 ⇒ 引擎有明确上限） |
| **还差什么** | ① **真因仍未定位** —— 为什么 `CacheSizeMB=0`（会被换成 16 GB）时引擎仍 NULL？可能是 attach 时序、`RbStartIoWorkers` 失败、或 `rb_engine_create` 内部校验；② `initMb` 那两行应删掉或改成真正有效的默认值，否则是"看起来修了"的假象 |

### 2.7 P1-5 — daemon 静默退出且无人拉起

| 项 | 内容 |
|---|---|
| **现象** | 15:00 daemon 退出后 10+ 分钟无人管，5199 无监听，界面打不开 |
| **证据** | `daemon_boot_stderr.log` 0 字节；事件日志无记录（被强杀的形态）；`Get-Process` count=0 |
| **根因机理** | 两层：<br>① **退出原因**：我给的 `RB-swap-daemon.cmd` 用 `start "" exe` 启动控制台子系统程序 ⇒ 开可见黑窗口 ⇒ **窗口被关 = 进程被杀**；<br>② **无自愈**：任务只有 `-AtStartup` + `RestartOnFailure`，后者只在"任务启动失败"时重触发，**覆盖不到"任务已结束后进程再退出"** |
| **304 状态** | ✅ 任务加了 5 分钟周期触发器 + `IgnoreNew` + `ExecutionTimeLimit=0`（§1.8.4）；我们的脚本已改 `schtasks /run` |
| **还差什么** | ① **本机任务仍是旧定义**（需重装或重注册才生效）；② `IgnoreNew` 依赖 daemon 单实例保护，**未验证**；③ `daemon_boot_stderr.log` 为空 ⇒ **退出原因没有日志证据**（控制台程序被强杀时 stderr 缓冲丢失），建议加文件日志 |

### 2.8 P2-1 — `SET_CONFIG` 对缺失字段不保留现值

| 项 | 内容 |
|---|---|
| **现象** | 只传 5 个字段（`Enabled/WriteBack/CacheSizeMB/BlockSize/TinyLFU`）后，`ReadCacheEnabled` 与 `WriteCacheEnabled` **被写成 0** |
| **证据** | 14:0x 实测回读两方向均为 0；补全 23 字段后回读正常 |
| **根因机理** | `SET_CONFIG` 的语义是"**整体替换** `RB_CONFIG`"，不是"部分更新"。解码时缺失字段按 0 填充 ⇒ 未传的字段被清零 |
| **为什么这是最危险的缺陷之一** | `rbio.c:437` 一旦 `!ReadCacheEnabled` 就**全部读透传** ⇒ 脚本一调就把功能关掉，**且没有任何报错**。本次 0xA 排查中，我自己就先被这一条误导过（误判"读缓存失效"） |
| **304 状态** | ❌ **未修** |
| **还差什么** | 建议改法（未实施）：`DecodeConfig` 先读现值再覆盖；或协议层把 `ReadCacheEnabled`/`WriteCacheEnabled` 标为必填，缺失即返回错误。**UI 传完整 `RbConfig` 所以不踩，脚本/第三方必踩** |

### 2.9 P2-2 — `FilterArmed` 路径分裂 —— **【已核实：本项为误判，见更正说明】**

| 项 | 内容 |
|---|---|
| **原判断** | `deploy.ps1` 写 `Parameters\FilterArmed`；`boot_guard.ps1:68` 写服务键根 `$svc\FilterArmed`；驱动读 `Parameters\FilterArmed` ⇒ 路径分裂 |
| **更正（2026-12-05 16:50，由 306 §1 U-5 触发复查）** | **不成立。** `boot_guard.ps1:9` 的定义是<br>`$svc = 'HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Parameters'`<br>**它本身就含 `Parameters`**。所以 `:60` / `:68` 写的 `$svc\FilterArmed` 就是 `Parameters\FilterArmed`，与驱动读取路径**完全一致** |
| **错在哪** | 我凭变量名 `$svc` 推断它是"服务键根"，**没有读第 9 行的定义**。这是一个典型的"未读定义就断言"错误 |
| **为什么必须写在这里** | 假阳性会让人去修一个不存在的问题（浪费一次改动 + 一次部署），比漏报更危险 |
| **当前状态** | ✅ **不是缺陷**，无需修复 |

### 2.10 P2-3 — `AutoMemory=1 + CacheSizeMB=0` 不建引擎

| 项 | 内容 |
|---|---|
| **现象** | 默认组合（`AutoMemory=1`、`CacheSizeMB=0`）下 `EngineBlockSize=0` |
| **证据** | 13:06 GET_STATS；`CacheSizeMB=8192` 后立即正常 |
| **根因机理** | 未完全定位。`AutoMemory` 的语义是"按物理内存动态计算"，但当 `CacheSizeMB=0` 时，动态计算路径未产出有效值 ⇒ `max_bytes` 落回 0 ⇒ 引擎内部替换 16 GB 本应生效，但**实测引擎仍 NULL** ⇒ 说明 `AutoMemory` 分支本身有缺陷，或与 `initMb` 的组合触发了别的判断 |
| **304 状态** | ⚠️ 安装器改设 `CacheSizeMB=2048` 绕开；`initMb` 改动无效 |
| **还差什么** | ① `AutoMemory` 与 `CacheSizeMB` 的优先级未定义；② `AutoMemory=1` 单独使用是否可用，**未验证** |

### 2.11 P2-4 — 安装器驱动注册方式（DEMAND_START vs BOOT_START）

| 项 | 内容 |
|---|---|
| **现象** | 两条安装路径产生不同的服务启动类型 |
| **证据** | INF 文件头注释明写「注册 **DEMAND_START** 服务」；`deploy.ps1` 设 `BOOT_START`（实测 `Get-Service` StartType = Boot） |
| **根因机理** | 产品有意区分：开发者/签名部署走 BOOT_START（引导期加载）；离线包走 DEMAND_START（由 daemon 首次打开设备拉起）。**两条路都自洽，但不能混用** |
| **为什么必须写清楚** | 混用会改写服务启动类型，导致"上次还好、这次不行"的诡异现象，且没有日志提示 |
| **304 状态** | ⚠️ 注册逻辑更复杂了（`pnputil` / `ramboostsetup.exe` / 回落 `sc create start= demand`），**未真机验证** |
| **还差什么** | ① 真机验证三条分支；② 交接文档中标注当前机器走的是哪条 |

### 2.12 P2-5 — J-1：`rbio.c` 命中路径不喂 `RbPrefStream`

| **现象/机理** | 命中路径不向预取流提供信息 ⇒ 预取无法基于命中序列做判断 |
| **304 状态** | ❌ 未动 |
| **还差什么** | 仍未判定是缺陷还是设计取舍（312 遗留） |

### 2.13 P2-6 — `rbio_worker.c:252` 直读准入 `len <= 32MB`（302 引入）

| **现象** | 直读快路径准入从 `len >= 64KB && 全覆盖` 改为 `全覆盖 && len <= 32MB` |
| **为什么可疑** | 改后几乎**全部读**（除 >32MB）都走直读、不触缓存。若与 `CachePagingIo` 叠加，读缓存会更彻底地失效 |
| **304 状态** | ❌ 未动 |
| **还差什么** | 与 2.3 的关系未评估 —— 当前 `CachePagingIo=0` 时，更前置的 `:452` 已经全拦，两者谁先谁后需要一次专门的对照实验 |

### 2.14 D-1 — `D:\大模型\` 红线目录

操作纪律：测速/读文件一律绕开。本次用 `D:\下载\…`、`D:\模型文件\…`（**只读**）替代。

### 2.15 D-2 — `CachePagingIo` 永不得默认开启

见 315 §11 R-BSOD-1。**在 H2 排除之前，任何默认置 1 的改动都是事故。**

### 2.16 D-3 — PS 7 会话里跑 `.cmd` 会污染 5.1 子进程的 `PSModulePath`

**机理**：`.cmd` 调 `powershell.exe`(5.1)，5.1 继承父会话 `PSModulePath`（含 `...\PowerShell\7\Modules`），于是加载 PS7 版模块 ⇒ `Get-FileHash` 等命令**消失**。
**状态**：已修（安装器用 .NET 算哈希；`.cmd` 钉回 5.1 默认路径），但仍是操作注意点。

---

## §3 为什么这些缺陷会同时存在（架构层面的三个共性）

### 3.1 「开关」承担了太多语义

`CachePagingIo` 一个 DWORD 同时决定了：
- 读缓存是否存在（0 ⇒ 不存在）
- 系统是否稳定（1 ⇒ 崩）

产品没有第三个档位（如"仅在 PASSIVE 缓存分页 IO"），所以**用户被迫在"没功能"和"崩系统"之间二选一**。这是 2.3 + 2.4 的共同根。

### 3.2 大量"静默失败"的设计

| 位置 | 静默方式 |
|---|---|
| `Copy-Item -LiteralPath` 复制失败 | 无日志、无返回值检查 |
| `Set-ItemProperty` 写错键（`FilterArmed`） | 无校验 |
| `SET_CONFIG` 漏字段 | 按 0 填充，无警告 |
| daemon 被强杀 | stderr 缓冲丢失，日志 0 字节 |
| `Remove-Item -ErrorAction SilentlyContinue` | 删除失败不报 |

⇒ **每一个都让"装完不工作"看起来像"装坏了"，而不是"配置错了"**。排查成本极高。

### 3.3 两条安装路径长期并行

PowerShell 安装器 / 原生 `ramboostsetup.exe` / `deploy.ps1` 三条路径各自写配置、各自注册服务、各自设启动类型。**304 已经在做"三条路径对齐"（1.8.1 与 1.9 同时改）**，但还没有单一事实源。

---

## §4 明确的「未解决清单」

按"能不能立刻做"排序。

### 4.1 代码里明确没修（304 未动）

| # | 问题 | 位置 | 影响 |
|---|---|---|---|
| U-1 | `CachePagingIo` 全透传闸 | `rbio.c:452` | 读缓存默认不存在 |
| U-2 | 指针 32 位截断（H2） | 未定位 | 开 1 可能仍崩 |
| U-3 | `initMb` 无效改动 | `rbattach.c:480`、`rbquiesce.c:26` | 看起来修了、实际没修 |
| U-4 | `SET_CONFIG` 不保留缺失字段 | 驱动 `DecodeConfig` | 脚本调用会静默关功能 |
| U-5 | `FilterArmed` 路径分裂 | `boot_guard.ps1:68` | guard 清零可能无效 |
| U-6 | `AutoMemory` 与 `CacheSizeMB` 优先级未定义 | 驱动配置逻辑 | 两者同时设时行为不明 |
| U-7 | 直读准入 `len<=32MB` | `rbio_worker.c:252` | 与读缓存失效可能叠加 |
| U-8 | J-1 命中路径不喂 `RbPrefStream` | `rbio.c` | 预取策略失真 |
| U-9 | 安装器 `Remove-Item -SilentlyContinue` 新静默点 | `Install-RAMBlockCache.ps1` | sys 被占用时复制失败不报 |

### 4.2 已修但未验证

| # | 事项 | 缺什么 |
|---|---|---|
| V-1 | 304 驱动（205,312 B / `9fcb4bb9`） | **未签名、未部署、未真机运行** |
| V-2 | H1 修复（PAGED→NON_PAGED） | 未在开 `CachePagingIo=1` 的条件下验证是否还崩 |
| V-3 | 客户机 INF 修复 | 客户机未复装 |
| V-4 | 自签名检测（`$isSelfSigned`） | 未在家庭版 + Secure Boot 机器上验证 |
| V-5 | 任务 5 分钟自愈 | 本机任务仍旧定义，未重注册 |
| V-6 | daemon 单实例保护 | `IgnoreNew` 的前提，未验证 |

### 4.3 根本没定位

| # | 问题 | 已知 | 未知 |
|---|---|---|---|
| X-1 | `Parameters` 被清空 | 安装器/驱动/日志三方都不认 | 到底谁清的 |
| X-2 | 引擎 NULL 真因（`CacheSizeMB=0` 时） | `max_bytes=0` 会被换成 16 GB，所以 0 不是原因 | 为什么引擎仍不建 |
| X-3 | 0xA 的调用栈 | `FAULTING_MODULE=nt`，H1/H2 并列 | 具体函数与行号（需 3 GB `MEMORY.DMP` + 联网符号） |
| X-4 | daemon 退出原因 | 日志 0 字节、事件无记录 | 是窗口被杀、还是内部崩溃 |

---

## §5 建议的下一步（按依赖关系，不是时间表）

1. **签名 + 部署 304 驱动，但不开 `CachePagingIo`** —— 先证 304 本身不引入新问题。
2. **开 `CachePagingIo=1` 前必须先排除 H2** —— 否则是重复 15:26 的事故。排除手段：
   审计所有 64 位指针运算中的 `ULONG` 承载 / `(ULONG)` 强转；或用 `MEMORY.DMP` 拿栈。
3. **修 U-4（`SET_CONFIG` 保留现值）** —— 成本最低、收益最高，它能消除一整类"静默关功能"。
4. **修 U-3（删掉无效 `initMb` 或改成有效默认）** —— 否则会持续误导后续排查。
5. **定位 X-1/X-2** —— 它们是"装完不加速"的上游，304 只是用默认值绕开了症状。
6. **X-3 补齐栈** —— 需要联网拉 ntoskrnl 符号，或换 Debug 构建。

---

## §6 本次覆盖的客观记录（可复核）

| 项 | 值 |
|---|---|
| 包 | `RAMBlockCache_V11_0_304_Complete_Overwrite.zip` 2,279,051 B |
| 比对 | `TOOL_EXIT=0`，`SAME=482 MODIFIED=8 NEW=0 REPO_ONLY=1370` |
| 采 | 7 文件（`rbio.c` / `rbattach.c` / `rbdriver.c` / `rbpref.c` / `rbquiesce.c` / `ramboostsetup.c` / `Install-RAMBlockCache.ps1`） |
| 不采 | `setup/安装说明.txt`（13,992 vs 13,672，**归一化后逐字节相同**，仅 LF/CRLF） |
| 驱动编译 | `205,312 B` / `9fcb4bb9098e41b67c9e864a1a727b5f91378bdd1c7b998d4f4dc722f2860984`（**未签名**） |
| 旧驱动 | `207,072 B` / `ed55cbd5fd7be3dff043d67beb75fd359f8e20a5bfa265d27f9d507fe60724ac` |
| 栈帧预算 | `dispatch <= 230 B, no [1400,1600] frame` OK |
| 门禁 | `ALL GATES PASS`，锚点三处仍 `ed55cbd5`（新件未进 dist，属正常） |
| 本轮未做 | 未签名、未部署、未重启、未开 `CachePagingIo` |
