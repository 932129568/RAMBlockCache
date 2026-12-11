# HANDOVER-CURRENT — 活交接（任何时刻都是当前真相）

> 本文件是**活文件**：每完成一个可验证步骤就原地更新，不攒到最后。
> 上下文被压缩时，接手人只读本文件 + `AGENTS.md` 即可继续，无需历史对话。
>
> **上一版完整快照** = `deliverables/341-handover-2026-12-10.md`
> （191,301 B / sha256 `d0a0b737…` / 3787 行，内含 11-22 → 12-06 全部 §0.x 时间倒序段）。
> 需要追溯历史时读它。
>
> **下一个可用编号 = 342**

---

## §0 当前工作树（2026-12-11）

GitHub 基线为 `5560323`。本轮修改位于工作树，尚待 Windows/WDK 实机验证。下方 12-10 记录保留用于追溯，B2a 的旧部署指令已被新的 L1 基线流程取代。

- **默认 L1 基线**只对符合条件的 NTFS 文件进行实验性 RAM 读缓存。需独占、只读、无缓冲、异步句柄和对齐显式偏移。普通缓冲读、映射、写入、文件变更和锁操作继续由 Windows 处理。回写、预读和磁盘 L2 当前未开放，设置变更接口返回明确的状态。
- **部署**以 `deliverables/RB-diag-v12.cmd` 为入口。用 `-StageOnly` 生成并验签，再用 `-PackageDir` 指定该目录复用同一映像。加载前校验已登记映像的完整 SHA-256 与签名包一致。构建要求固定 SDK 版本的完整 WDK，缺 Filter Manager 头或库时会明确失败。Windows 验证应从可回滚快照开始，V11 与 V12 分开运行。
- **初始化排查**通过服务键下的 DWORD `EnableTelemetry` 与 `EnableMaintenance` 独立测试，每次只开一项，对应 `-Profile Telemetry` 或 `-Profile Maintenance`。默认 `-Profile Baseline` 两项均关。低内存维护按节拍检查事件并调整有效容量，驱动的实际加载、卸载和低内存恢复仍需实测。
- **验收顺序**为包验签与实际加载、读回内容及写入后的一致性、卸载重载、最后执行性能对照。普通读、映射、Oplock、休眠恢复、断电持久性、安装与回滚仍要覆盖。

### Windows 读性能对照

`tests/e2e/v12_read_benchmark.py` 对已有文件只读，每轮校验完整 SHA-256，记录首轮和热读吞吐以及 p95 延迟。请使用同一台机器、同一个非稀疏且 64 KiB 对齐的 NTFS 测试文件，以及同样的缓存预算。分别记录原生 Windows、V12 和 PrimoCache。原生 Windows 和竞品测量时卸载 V12，V12 测量时停用竞品。无缓冲测试文件应预先准备，避免在同一次启动中通过缓冲方式先读取文件，导致 Windows 已建立数据映射而 V12 旁路。各轮加载前将缓存恢复至等同起点，首轮读耗时只有在起点可证实时才可解释为冷读。

```powershell
python tests/e2e/v12_read_benchmark.py run D:\bench\fixture.bin --label Windows --mode direct --sha256 <预先记录的 SHA256> > windows.json
python tests/e2e/v12_read_benchmark.py run D:\bench\fixture.bin --label V12 --mode direct --sha256 <预先记录的 SHA256> --require-hit > v12.json
python tests/e2e/v12_read_benchmark.py run D:\bench\fixture.bin --label PrimoCache --mode direct --sha256 <预先记录的 SHA256> > primocache.json
python tests/e2e/v12_read_benchmark.py compare windows.json v12.json primocache.json
```

V12 的 `--require-hit` 需要启用遥测，并在同一轮报告驱动实际命中。另用 `--mode buffered` 对照普通缓冲读，并单独记录真实应用启动、内存开销和宿主磁盘读写量。磁盘寿命指标使用同负载的宿主写入量，分别覆盖磁盘 L2、回写及临时文件迁移。功能对比需验证竞品也支持的 RAM 缓存、SSD 二级缓存和延迟写，以及兼容性和故障恢复。当前无 Windows 动态证据或竞品实测成绩。Linux 下 V12 门禁及其反例、PowerShell 语法、WDK 查找逻辑模拟、核心 C 语法和基准报告比对均通过。完整门禁停在需要 Windows 编译产物的 V11 栈帧检查。

---

## §0.1 2026-12-10 交接快照

> **最新状态 = 2026-12-10 23:10**
>
> **V12 minifilter 已能编译、签名、挂载（B0），但 `DriverEntry` 后半段有三处会导致整机挂死，
> 正用 `#if` 逐段排除；V11（卷过滤）已卸载但驱动文件仍在，可随时回滚。**
>
> 关键进展（12-06 当天完成）：
> - **V12 首次编译成功**（13 个源文件全 `[ok]`）
> - **首次签名成功**（`.sys` + `.cat` 均 `Valid`，`signtool verify /pa` 零错误）
> - **首次挂载成功**（`fltmc load exit=0`，5 个实例，altitude 370030，系统正常）
> - **挂死点二分定位**：`PsCreateSystemThread` 已确认是元凶（B1 卡死、关机都关不掉）；
>   `L2Init + PortInit` 组合（B2）也卡，但两者逐行审查都不像阻塞 —— **B2a（仅 L2Init）待测**

---

## §1 当前任务与进度

### 1.1 两条产品线

| | V11（`src/driver`） | V12（`src/minifilter`） |
|---|---|---|
| 形态 | **卷过滤**（`UpperFilters`） | **FltMgr minifilter** |
| 状态 | ✅ **可用，5.54x 实测**（`SyncReadFill=1` + `NO_BUFFERING` 读，64 MB 命中零下盘） | ⚠️ **能编译能挂载，初始化有挂死** |
| 当前部署 | **已卸载**（12-06 17:00），`RAMBlockCache.sys` 仍在 `System32\drivers` | `RAMBlockCacheFlt.sys` 在 `System32\drivers`，服务 `Stopped` |
| 回滚 | `deliverables\RB-deploy-306.cmd` | — |

**V11 与 V12 必须二选一**（重复缓存 + 失效协议不互通）。`RB-install-v12.cmd` 有门禁拦这个。

### 1.2 本轮子任务

| # | 任务 | 状态 | 判据 |
|---|---|---|---|
| 1 | V12 编译 | **done** | `BUILD OK`，产出 `RAMBlockCacheFlt.sys` |
| 2 | V12 签名 | **done** | `signtool verify /pa` 两个文件都过 |
| 3 | 生成 `.cat` | **done** | `Inf2Cat` 产出 1,096 B |
| 4 | 装驱动包 | **done** | `pnputil exit=0`，服务注册成功（`oem27.inf`） |
| 5 | **加载** | **部分完成** | **B0 挂载成功（5 实例 / 370030）**；B1/B2 挂死 |
| 6 | 定位挂死点 | **进行中** | 二分：B0 ✅ / B1 ❌ / B2 ❌ / **B2a 待测** |
| 7 | 加速验证 | **todo** | 普通 `ReadFile` 装/不装 V12 的前后耗时对比 |

---

## §2 下一步（可直接执行）

### 2.1 当前待测版本：B2a

**`DriverEntry` 的三处开关状态**（`src/minifilter/rb_flt_main.c`）：

```
271: #if 1   → RbFltL2Init           开
287: #if 0   → RbFltPortInit         关
303: #if 0   → PsCreateSystemThread  关
```

**产物**（已编译、`.cat` 已按新哈希重生成、未加载）：

| 文件 | 大小 | SHA256 前 16 位 |
|---|---|---|
| `RAMBlockCacheFlt.sys` | **51,712 B** | **`9D2E1571E406CD53`** |
| `ramblockcacheflt.cat` | 1,096 B | `F7C66F60FD1A27F0` |

**第一条命令**（双击，一次 UAC）：

```
C:\Users\陈\Desktop\RAMBlockCache-V10.4.3-build19-源码包\deliverables\RB-diag-v12.cmd
```

**预期**：banner 显示 `V12 B2a diagnostic -- L2Init only, no port, no thread`；
`fltmc load exit = 0`；`fltmc filters` 出现 `RAMBlockCacheFlt  5  370030`。

**判读**：
- **不卡** ⇒ `L2Init` 干净 ⇒ **`PortInit` 是 B2 挂死元凶**（虽代码看不出）⇒ 单独修 `PortInit`
- **卡死** ⇒ **`L2Init` 是元凶**（2 MB 非分页池分配有问题）⇒ 做「最小化 L2Init」再测

### 2.2 卡死应急

**直接长按电源键硬关机**（已验证：卡死不产生 dump，等待无效）。

### 2.3 若不想再折腾初始化

**用 B0 先做加速验证**（B0 已证明能挂载，核心 `PreRead → FLT_PREOP_COMPLETE` 路径完整）：

```
① 271/287/303 三处全改 #if 0 → 编译 → 签名 → 装 → load
② 用户态读写对比：装/不装 V12，读同一个 >100 MB 文件
```

**不依赖 L2Init / PortInit / 刷脏线程**，直接回答「V12 到底加速不加速」。

---

## §3 已验证的事实

### 3.1 V12 构建与签名（12-06）

| 项 | 值 | 证据来源 |
|---|---|---|
| 编译 | **BUILD OK**，13 源文件全 `[ok]` | `build\build.ps1 -Target minifilter` |
| 完整版 `.sys` | 56,544 B / `392B09CEA52DC298` | `certutil -hashfile` |
| B0 `.sys` | 50,688 B / `91145e6e369fd68a` | 同上 |
| B1 `.sys` | 52,224 B / `9361c7c3…` | 同上 |
| B2 `.sys` | 53,760 B / `99e319cd…` | 同上 |
| **B2a `.sys`** | **51,712 B / `9d2e1571e406cd53`** | 同上 |
| `.cat` | 1,096 B / `F7C66F60FD1A27F0` | `Inf2Cat` |
| 签名状态 | `.sys` = **Valid**，`.cat` = **Valid** | `Get-AuthenticodeSignature` |
| `signtool verify /pa` | **Number of errors: 0** | 脚本输出 |
| 证书 | `CN=RAMBoostFS Root` / thumb `DF1A0ADA2F2CD6E5778EA937C079CB0A035BA431` / `LocalMachine\My` / `NotAfter 2126-10-10` | `Get-ChildItem Cert:\LocalMachine\My` |
| 部署位置 | `C:\Windows\System32\drivers\RAMBlockCacheFlt.sys` | `Test-Path` |
| OEM 包 | `oem27.inf` | `pnputil` 输出 |
| 服务注册 | `Type=2` FSFilter / `Start=3` / `ErrorControl=1` / `Altitude=370030` / `Flags=0` | 注册表 |

### 3.2 二分法实测（每次都是真机）

| 版本 | 内容 | 结果 | 证据 |
|---|---|---|---|
| **B0** | `FltRegisterFilter` + `FltStartFiltering` | ✅ **挂载成功** | `fltmc load exit=0`；`fltmc filters` 显示 `RAMBlockCacheFlt 5 370030`；系统正常 |
| **B1** | B0 + `PsCreateSystemThread` | ❌ **卡死** | 整机无响应，关机都关不掉，只能强断电 |
| **B2** | B0 + `L2Init` + `PortInit` | ❌ **卡死** | 同上 |
| **B2a** | B0 + `L2Init` only | **待测** | — |

**含义**：`FltRegisterFilter` / `FltStartFiltering` / `RbFltInstanceSetup`（5 卷）/ `RbFltOpenLowMemEvent` / `rb_engine_create` **全部干净**。

### 3.3 已排除的嫌疑（逐行审查）

| 嫌疑 | 排除依据 |
|---|---|
| `rb_engine_create` 预分配 2 GB | `cache.c:242` 只分配 `sizeof(rb_engine)` + 6 处锁初始化，`cfg.max_bytes` 只是配置值 |
| `CORE_MALLOC_LOCK` 死锁 | `cache_internal.h:41` 内核态展开为 `ExAllocatePool2`，无全局锁 |
| `RbFltInstanceSetup` | 只做 `FltAllocateContext` + 字段赋值 + `FltSetInstanceContext` |
| `L2Init` 的 2 MB 分配 | `RB_FLT_L2_ENTRY` 仅 32 字节（三个 `ULONG64` + 两个 `ULONG`），`32×65536 = 2 MB` |
| `L2Init` 的文件 IO | `DriverEntry` 传 `ContainerPath = NULL`，`l2.c:144` 立即返回，`ZwCreateFile` 不执行 |
| `PortInit` 三个调用 | `FltBuildDefaultSecurityDescriptor` + `FltCreateCommunicationPort` + `FltFreeSecurityDescriptor`，纯对象操作 |

**所以 B1 的挂死已确认（线程）；B2/B2a 的挂死当前无法用代码解释 —— 这是最大未知。**

---

## §4 本轮发现

### 4.1 上游 V12.2.0 的 8 类臆造/错名 API（已修，标 `[FIX 2026-12-06 338-compile]`）

| # | 上游写的 | 真实名字 | 位置 |
|---|---|---|---|
| 1 | `rb_engine_stats` | `rb_engine_get_stats`（`cache.h:138`） | `main.c:72`、`port.c:62` |
| 2 | `rb_engine_cfg` | `rb_config`（`cache.h:73`） | `main.c:219` |
| 3 | `ecfg.cb_ctx` | `ecfg.user_ctx`（`cache.h:85`） | `main.c:245` |
| 4 | `rb_engine_set_budget` | **不存在** → 改 `rb_engine_flush(eng,1)` | `main.c:74/80`、`port.c:123` |
| 5 | `FLTFL_CALLBACK_DATA_PAGING_IO` | **不存在** → 只判 `IrpFlags` | `io.c:122/300` |
| 6 | `rb_stream_invalidate` | `rb_stream_invalidate_range`（`cache.h:237`） | `io.c:346/383` |
| 7 | `rb_stream_view_begin/end` | `rb_stream_set_view_mutating(s,1/0)`（`cache_read.c:298`） | `ctx.c:296/321` |
| 8 | `RB_VERSION_PACKED` | **不存在** → 手工 `(MAJOR<<24)\|(MINOR<<16)\|(PATCH<<8)` | `port.c:82` |

### 4.2 结构性障碍（已修）

| 问题 | 原因 | 修法 |
|---|---|---|
| `PsTerminateSystemThread` 不可用 | `fltKernel.h → ntifs.h` 定义 `_NTIFS_`，`ntddk.h:21` 整块跳过（连带 `#include <wdm.h>`），该函数只在 `wdm.h` | **删掉**（线程函数返回即退出） |
| `RbFeatOnEvict` 未解析 | `cache.c:628` 空桩带 `!defined(RB_KERNEL_BUILD)` 守卫，minifilter 有此宏 | `rb_flt_main.c` 提供等价空桩 |
| `FLTAPI` 未展开 | `fltUserStructures.h:27` 的 `#if FLT_MGR_BASELINE` 依赖 `NTDDI_VERSION` | manifest 加 **`NTDDI_VERSION=0x0A000008`**（**数值而非宏** —— `sdkddkver.h` 也被 `_NTIFS_` 跳过） |
| **`PortInit` 断开回调双重关闭** | `RbFltPortDisconnect` 调 `FltCloseClientPort`，但这是**客户端**侧 API；服务端回调再关 = UAF | 只清 `g_RbFlt.ClientPort = NULL`（`FIX 2026-12-06 340-portinit`） |

### 4.3 我自己引入的 bug（三次同类）

| bug | 后果 | 教训 |
|---|---|---|
| 改 `set_budget` 时 `Edit` 的 `new_string` **多写一个 `}`** | `ThreadStart` 在 `:94` 提前闭合，`:100` 的 `return;` 落到全局 → `C2059` | **替换「函数体+注释」必须回读确认 `}` 配对**；编译错误位置 ≠ 根因位置 |
| `.cmd` 的 `if defined X set "VAR=a;b"` | 分号被当命令分隔符 → `\Windows` 成独立命令 | `.cmd` 的 `set` 在 `if` 后**不能含分号** |
| `.cmd` 的 `if/else` 块内 `echo` 含裸 `(` `)` | 破坏块括号配对 → 块提前结束，后续语句被当多余词 | **块内 `echo` 一律用 `[` `]`** |

### 4.4 环境侧发现

| 发现 | 说明 |
|---|---|
| **NuGet 的 WDK 包被裁剪** | `.nuget\packages\microsoft.windows.wdk.x64\…\km\` 只有 `fltKernel.h` / `fltsafe.h`，**缺 `fltUserStructures.h`**（全包 0 命中）→ 必须装**完整 WDK** |
| **`Inf2Cat` 只在 `x86` 子目录** | `bin\10.0.26100.0\x86\Inf2Cat.exe`；`x64` 下没有 |
| **`InfVerif` 在此 WDK 不存在** | 全盘 `find` 0 命中（`winget` 版本不含） |
| **`signtool` 不在 PATH** | 必须用绝对路径 `…\x64\signtool.exe` |
| **签名必须提权** | 私钥在 `LocalMachine\My`，非提升进程读不到 → `signtool` 报 "No certificates found"，托管 API 报 "no provider" |
| **`Inf2Cat` 要求 `.sys` 与 `.inf` 同目录** | 否则报 `22.9.1: … .sys … is missing` |
| **本机有 360 的三个 minifilter** | `360AntiSteal 402120` / `360Box64 382310` / `360FsFlt 382300`（R9 场景） |

---

## §5 红线与禁止项

| # | 红线 | 原因 |
|---|---|---|
| **R1** | **不提交 git，除非用户明确说提交** | 用户长期指令 |
| **R2** | **绝不部署未签名 `.sys`** | `BOOT_START` + `UpperFilters` → 0x7B 启动循环 |
| **R3** | 默认直写 `Features\Flags=0` | 数据安全默认值 |
| **R4** | **WBCOAL 不得启用** | 未完成真机验收 |
| **R5** | **L2 与 WBCOAL 不可同时为 1** | 驱动侧强制互斥 |
| **R6** | BlockSize 白名单 `4K/8K/16K/32K/64K`，**131072 永久禁用** | 11-03 事故 |
| **R7** | **没有触发证据不算验证** | 禁止"应该没问题" |
| **R8** | 一次部署**只弹一次 UAC**，只重启一次 | 用户体验 |
| **R9** | **杀软（360）在场不开回写** | I47 双条件 |
| **R10** | 改共享代码前先看调用方，**不扩大范围** | 最小改动 |
| **R11（新）** | **V11 与 V12 必须二选一** | 重复缓存 + 失效协议不互通 |
| **R12（新）** | **`L2Init` / `PortInit` / 刷脏线程未全部修好前，不要同时打开** | 已确认会挂死，必须逐个加回 |
| **R13（新）** | **`.cmd` 块内 `echo` 禁用裸 `(` `)`；块内 `set` 禁用分号** | 已踩 3 次 |

---

## §6 环境与工具链

### 6.1 路径

```
仓库            C:\Users\陈\Desktop\RAMBlockCache-V10.4.3-build19-源码包
构建入口        build\build.ps1（-Target driver|minifilter|core|core-asan|gates|…）
V11 产物        src\driver\x64\Release\RAMBlockCache.sys
V12 产物        src\minifilter\x64\Release\RAMBlockCacheFlt.sys
                + src\minifilter\RAMBlockCacheFlt.sys（Inf2Cat 用副本，必须同步）
                + src\minifilter\ramblockcacheflt.cat
MSVC            C:\Program1\VC\Tools\MSVC\14.44.35207        ← 注意是 Program1
Windows SDK     C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0
完整 WDK        …\Windows Kits\10\Include\10.0.26100.0\km
NuGet WDK       .nuget\packages\microsoft.windows.wdk.x64\10.0.26100.6584\c
signtool        …\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe
Inf2Cat         …\Windows Kits\10\bin\10.0.26100.0\x86\Inf2Cat.exe
pwsh            C:\Program Files\PowerShell\7\pwsh.exe
```

### 6.2 部署脚本（`deliverables\`）

| 脚本 | 用途 |
|---|---|
| **`RB-install-wdk.cmd`** | 装完整 WDK（`winget install Microsoft.WindowsWDK.10.0.26100`，自提权） |
| **`RB-sign-v12.cmd`** | 签 `.sys` + `.cat`（从 `LocalMachine\My` 取私钥，**必须提权**） |
| **`RB-uninstall-v11.cmd`** | 卸 V11（`sc delete` + 从 `UpperFilters` 剥 `RAMBlockCache`，保留 `volsnap`） |
| **`RB-install-v12.cmd`** | 装 V12（三道门禁：V11 已删 / 签名有效 / `testsigning` 开） |
| **`RB-load-v12.cmd`** | 只加载 + 抓错误（五步 + 错误码对照） |
| **`RB-diag-v12.cmd`** | **二分之一轮完整跑**（签名 → `pnputil` → 确认 → `fltmc load` → 抓事件） |
| `RB-deploy-306.cmd` | **回滚装 V11** |

**全部纯 ASCII / CRLF / 块内无裸括号。**

### 6.3 已知坑

| 坑 | 现象 | 处理 |
|---|---|---|
| **`C:\Program1`** | `msvcRoot` 是 `C:\Program1\VC\Tools\MSVC\14.44.35207` | 真实存在的目录，不是笔误 |
| **`PSModulePath` 污染** | `.cmd` 里调 `powershell -Command` 继承 pwsh 7 模块路径，5.1 找不到 `Get-FileHash` | 验证改用 `certutil -hashfile` 或 `signtool verify` |
| **`.cmd` 分号** | `set "VAR=a;b"` 在 `if` 后被当多条命令 | 拆成两个 `set`，或用延迟展开 |
| **`.cmd` 块内括号** | `echo … (x86) …` 在 `if (…)` 块内破坏配对 | 用 `[` `]` 替 |
| **`fltmc filters` 需提权** | 非管理员报 `0x80070005` | 脚本内已提权 |
| **卡死无 dump** | 挂死不触发蓝屏，`Minidump` 无新文件 | 只能强断电 |

### 6.4 轮询与守护

**`o9_watch.ps1`**（在 `C:\Users\Public\o9\`，**不在仓库**）—— 已过期（自动化 `d7ac4ec2-…` 于 `validUntil=2026-11-16` 失效），**当前无人看守**。

---

## §7 未闭环项

### 7.1 阻塞级

| # | 项 | 状态 | 下一条动作 |
|---|---|---|---|
| **1** | **B2a 未测** | **待测** | 跑 `RB-diag-v12.cmd`，看卡不卡 |
| **2** | **`L2Init` / `PortInit` 谁挂死** | **未知** | 靠 B2a 区分 |
| **3** | **刷脏线程挂死根因** | **已确认元凶，未定位到行** | 可疑点：`KeWaitForMultipleObjects(nWaits=3, …, WaitBlockArray=NULL)` —— `NULL` 时 `Count` 上限 `THREAD_WAIT_OBJECTS`（=3），正好卡边界 |

### 7.2 功能级（不阻塞加载）

| # | 项 | 影响 |
|---|---|---|
| 4 | 控制面端口未通（`PortInit` 关） | 用户态 `GET_STATS` / `SET_CONFIG` / `SHRINK` 不可用 |
| 5 | 定时刷脏未通（线程关） | **直写模式下冗余**（`Flags=0` 不产生脏块），`PreFlush` + `InstanceTeardownStart` 仍能刷 |
| 6 | L2 未启用（`ContainerPath=NULL`） | 只在内存建索引，不持久化 |

### 7.3 验证级（从未做过）

| # | 项 | 说明 |
|---|---|---|
| **7** | **V12 是否真能加速普通 `ReadFile`** | **V12 存在的唯一理由，至今零证据** |
| 8 | `FLT_PREOP_COMPLETE` 能否绕过 `Cc` 的 APC 排队边界 | V11 卡在这里（`SyncReadFill=2` 崩 5 轮），V12 的理论优势 |
| 9 | `mmap` / Oplock 交互 | 完全未测 |
| 10 | `.inf` 结构合规性 | `InfVerif` 不可用，只靠 `pnputil` 兜底 |

---

## §8 清理清单（**仅扫描，未删除任何文件**）

### 8.1 `deliverables\` 旧归档（约 **434 MB**）

| 项 | 体积 | 内容 |
|---|---|---|
| `recovery-candidate-2026-10-29/` | **70 MB** | 10-29 恢复候选目录 |
| `recovery-candidate-2026-10-26/` | **70 MB** | 10-26 恢复候选目录 |
| `RAMBlockCache-RecoveryCandidate-2026-10-29.zip` | **64 MB** | 同上，zip |
| `RAMBlockCache-RecoveryCandidate-2026-10-26.zip` | **64 MB** | 同上，zip |
| `recovery-candidate-net10-20261031/` | **63 MB** | 10-31 net10 候选 |
| `RAMBlockCache-RecoveryCandidate-net10-20261031.tar.gz` | **57 MB** | 同上，tar.gz |
| `c-plan-baseline/` | **31 MB** | C 方案基线 |
| `ui-recovery-2026-10-26/` | **9 MB** | 旧 UI 恢复 |
| `RAMBlockCache-V10.4.3-build19-src-2026-11-16.zip` | **6 MB** | 11-16 旧源码快照 |

**判断**：都是 10 月底的恢复候选，`341-handover` 与 `dist\` 已覆盖当前状态。

### 8.2 构建产物（可随时重建）

| 项 | 体积 |
|---|---|
| `src/ui/installer/RAMBlockCache.Setup/obj/` | **123 MB** |
| 各处 `obj/` 合计 | ~130 MB |
| `tests/*/build/` | 待查 |

### 8.3 不建议删

| 项 | 体积 | 原因 |
|---|---|---|
| `src/ui/installer/` | **774 MB** | 含安装器 payload，删了要重新打包 |
| `src/ui/web/` | **521 MB** | 主要是 `node_modules`，删了 `npm install` 可恢复 |
| `.nuget/` | **355 MB** | 构建依赖，删了要重新还原 |

**注意**：`src/ui/installer/…/Assets/payload/RAMBlockCache.sys` 是 **11-10 陈旧件**
（186,080 B / `66d37ada…`），**重新打包会装回旧驱动** —— 已知隐患（见 `337`）。

### 8.4 状态

**本节只是扫描结果。按 `personal_files_safety` 要求，未执行任何删除操作，等待用户逐项确认。**
