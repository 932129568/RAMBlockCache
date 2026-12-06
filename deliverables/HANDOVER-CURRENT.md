# HANDOVER-CURRENT — 活交接（任何时刻都是当前真相）

> 本文件是**活文件**：每完成一个可验证步骤就原地更新，不攒到最后。
> 上下文被压缩时，接手人只读本文件 + `AGENTS.md` 即可继续，无需历史对话。
>
> **上一版完整快照** = `deliverables/307-handover-2026-11-30.md`（279,115 B / sha256 `5131e3d3…`，
> 内含 11-22 → 11-30 全部时间倒序段与旧 §0–§7，需追溯历史时读它）。
>
> **下一个可用编号 = 341**

---

## §0 一句话状态

> **最新状态 = 2026-12-06 16:40 → 见 §0.59**：**V12 签名必须提权** ——
> 私钥在 **`LocalMachine\My`**（`CN=RAMBoostFS Root` / `EKU=代码签名` / `HasPrivateKey=True`），
> **不需要 `.pfx`**；但**非提升进程读不到机器库私钥** ⇒ `signtool`（No certificates found）与
> `Set-AuthenticodeSignature`（没有为存储或对象指定提供程序）双双失败。
> **解法**：`deliverables/RB-sign-v12.cmd`（自提权，一次 UAC）。
> **签名前状态干净**：`CachePagingIo=0` / `SyncReadFill=0` / `BootFailCount=0` /
> 已部署 V11 `9991E395` / 待签 V12 `9688e125` / `testsigning=True`。
> **签名后**：`.inf` 安装（Altitude 370030，**从未验证过**）→ 虚拟机验 `ReadFile`/`mmap`/Oplock；
> **装 V12 前必须卸 V11**（重复缓存 + `RB-friend-deploy` 已实现互斥）。
>
> **（2026-12-06 04:10 → §0.58）** V12 minifilter 首次编译成功（`RAMBlockCacheFlt.sys` 54,272 B）。
> **（2026-12-06 03:35 → §0.57）** V12 首次真编卡在 WDK 缺 FSFilter 头。
> **（2026-12-06 03:05 → §0.55）** 337：自签名方案（不用申请签名）。
> **（2026-12-06 01:45 → §0.52）** 334：全程全部问题与根因总表。
> **（2026-12-06 01:40 → §0.51）** `=1` 成功（5.54x）/ `=2` 不可行。
> **（2026-12-05 11:50 → §0.25）** 11.0.301 覆盖 + `RbL2RecPut` 自递归 / 记录池泄漏已修。

**（以下为 2026-12-04 01:46 存档，已被 §0.25 取代。）**

**2026-12-04 01:46（最新）= V11 覆盖已到 v5，链路全部打通并已部署。**
`build\build.ps1 -Target all` → **BUILD OK / exit 0 / 347.7s**，9 个目标全过；
驱动已签名 **`ba6606d4…` / 205,024 B / Valid** 并落到 `System32`（同尺寸同哈希），
服务 `BOOT_START` / `Running`、`DeploySeq=63`、`FilterArmed=1`、
`UpperFilters=volsnap,RAMBlockCache`、`Features\Flags=0`、`ExcludeDirs=D:\加速`。
**11-30 记录的 14 个 TS 错误与 3 处构建链断裂已随 v1–v5 全部解决**
（`web` tsc+vite 通过、`ui` 4 工程 0 警告 0 错误）。详见 §0.6。

**残留（未修）**：3 个门禁与 V11 架构冲突 —— `check_xaml_resources.py` 硬失败（controller dir not found）、
`check_proto_sync.py` 在 C# 侧缺失时打 `Models.cs: 0 structs` **仍判 PASS**（空集不得判 PASS）、
`check_l2_contract.py` 仅 WARN 容忍。

**（以下为 11-30 存档状态，已被上段取代，仅供追溯。）** ⚠ 2026-11-30 21:42 起仓库已执行 V11.0 完整覆盖（详见 §0.5）：38/38 文件落地、SHA256 全验、4 项 V10 遗留已隔离；当时 web 侧 14 个 TS 错误 + 3 处构建链断裂（sln / tsconfig.bridge / package.json bridge 脚本）属预期接线缺口，未修，未提交。

**（V11 覆盖之前的状态）Setup 安装包已修掉两个用户点名缺陷并重新签名：`dist\RAMBlockCache-Setup.exe` = 279,057,752 B / sha256 `e5376f50b08f383eb5df60e4d135cf4bfaf2d0e7cb966be1358ec25fd3039764` / 签名 Valid；payload 四件全部 Valid。目标机（11-30 报「引擎退出码 1」那台）**尚未用新包验证**。`0x7F` 原始触发负载（删 901 MB + 同量级复制×2 轮）仍未跑——低 IO 版 11-28 已测出 `P4=100%` / `crash=False`，口径是「未复现」而非「已修复」。现场 `ResumeLetters=D` 残留待收尾。**

现场实测（2026-11-30 20:3x，boot = 11-30 20:17:27）：
`FilterArmed=0`（已被 `logon_disarm` 自动清零，无需人工恢复）/ `DeploySeq=DeployAck=62` /
`BootFailCount=0` / `Features\Flags=0` / `WriteBack=0` / `CachePagingIo=0` / `BlockSize=4096` /
`UpperFilters=volsnap,RAMBlockCache` / 服务 `Running` / `ResumeLetters=D`（**残留**）。

---

## §0.5 V11.0 覆盖包已执行（2026-11-30 21:42）

用户令「完全覆盖，你只需要执行」。包 = `C:\Users\陈\Downloads\RAMBlockCache_V11_0_Complete_Override_Package-v2.zip`
（38 文件 / 162,145 B），经包自带 `tools/v11/apply_v11_migration.ps1 -RepoRoot . -PackageRoot <解压目录>` 执行。

**结果（逐项实测，非自述）**

| 项 | 结果 |
|---|---|
| zip 完整性 | `SHA256SUMS.txt` 37 条 → **OK=37 / BAD=0 / MISSING=0** |
| 覆盖落地 | **38/38 文件到位，哈希逐字节匹配（OK=38 / DIFF=0）** |
| 编码契约 | V11 的 38 文件 **零违规**（`.ps1` BOM+CRLF / `.cmd` ASCII 无 BOM+CRLF / `.py` 无 BOM+LF） |
| V10 隔离 | 4 项移入 `_legacy_quarantine_v10_20261130_214230/`，原位置已清空（4/4 核对） |

隔离的 4 项 V10 遗留：
`src/ui/controller/RAMBlockCache.Controller`（WPF 工程）· `src/ui/web/bridge/server`（Node 桥接）·
`src/ui/web/src/components/LiquidGlassFilter.tsx` · `src/ui/web/src/hooks/useLiquidWave.ts`

**校验器已知缺陷（不是包问题）**：`tools/v11/verify_encoding_contracts.py <RepoRoot>` 递归扫全仓，
把 `archive/` 下历史文件（非本次覆盖）判成 FAIL 并 `throw`。对 V11 的 38 文件单独校验 = **0 违规**。

**当前断链（架构替换的预期代价，**未修**，属接线范围）**

| 位置 | 现象（实测） |
|---|---|
| `src/ui/web` `tsc --noEmit` | **14 个 TS 错误**：`App.tsx` 3 处（`LiquidGlassFilter`/`useLiquidWave` 模块缺失 + `useNativeGlassSync(rootRef)` 签名不匹配）；4 个 V10 测试文件引用已隔离模块 |
| `tsconfig.bridge.json` | `include=['bridge/server','bridge/bridge-env.d.ts']` 路径已空 ⇒ `npm run typecheck:bridge` 必失败 |
| `build\RAMBlockCache.sln:6/:8` | 引用已隔离的 `RAMBlockCache.Controller` 与 `.Tests` ⇒ `build.ps1 -Target ui` 必失败 |
| `package.json` `bridge` 脚本 | 指向已隔离的 `bridge/server/index.ts` |
| `appWiring.contract.test.ts` W1–W3 | 绑定 V10 API（`useNativeGlassSync(rootRef)` + `rbc-host-dcomp`）与 V11 新签名不符 |
| **`build.ps1 -Target gates`** | **FAIL：32 条**，全部来自 `check_proto_sync.py` —— 它仍在找已隔离的 V10 文件（`Models.cs` ↔ `RB_EVENT_LIST`、`DriverService.cs` ↔ `RB_STATS2`/`RB2_VOLSTATUS_LIST`、`bridge/server/index.ts`、`log-sink.ts`、`Controller\Version.cs`、`RbFeature.cs` 的 `VolReasonText` reason 6–10）。**`check_ps_syntax` PASS（files 96 / fail=0）、Gate22 PASS（max=307 next=308）** |

**V11 引入的架构替换**：WPF controller → `src/host-native/`（C++ D3D11+DComp+WebView2 宿主）；
Node `bridge/server` → `src/bridge-daemon/`（Rust，监听 127.0.0.1:5199）；
前端 `useNativeGlassSync` 改为只发 `RBC_GLASS_ROI_SYNC` 与收 `RBC_APCA_POLARITY`，渲染移交原生层。

**隔离目录已删除**（2026-11-30 21:49，用户指令）：`_legacy_quarantine_v10_20261130_214230`
（376 MB / 1,530 文件）。删前逐项核实：**85 个是源码/配置（全部在 git HEAD 1254e57 里）**，
1,445 个是 `bin/`（1,189）+ `obj/`（256）构建产物，**OTHER = 0**（无源码、无配置）。
`.gitignore:111` 已加 `_legacy_quarantine_v10_*/`。

**回滚方式**：`git checkout -- .` —— 85 个 V10 源码可直接恢复（已核 `git ls-tree` 计数 = 85）；
或 `git reset --hard 1254e57`。**不再需要移动隔离目录**（已删）。
**未提交**（R1）。

---

## §0.6 V11 覆盖 v1→v5 + 编译/签名/部署打通（2026-12-01 → 12-04）

> 本节补记 12-01 → 12-04 的工作。此前 HANDOVER 停留在 11-30，导致这段上下文只能从
> `git log` 与 `.workbuddy/memory/2026-12-01.md` 还原。**现已回填，本文重新等于当前真相。**

用户先后提供 v1 / v2 / v3 / v4 / v5 五个覆盖包，逐轮收敛到「可编译 + 可签名 + 可部署」。

| 轮次 | 提交 | 关键内容 |
|---|---|---|
| v1 | `11ea0e7`（12-02 00:48） | 476 条目覆盖；**bootguard 接线**（`rbdriver.c` 组装 `RB_V11_BOOTGUARD_STATE` → `RbV11EvaluateBootGuard`）；**3 处 32 位溢出修复**（`1024*1024*1024` 在 int 域 UB → `<<30` / `<<20`，涉及 `cache.c` / `rbattach.c` / `rbio_budget.c`） |
| v2 | `e881f54`（12-02 01:04） | 修包内 **3 处编译错误**：两个 V11 头 `#include <fltKernel.h>` 改为 `<ntddk.h>`（`ntifs.h` 与本驱动 `ntddk.h` 在 `PEPROCESS`/`PETHREAD` 重定义，C2371/C2375）、`rbio_budget.c:170` 残留 `(void)cur_b;`；删 5 个 V10 孤儿测试共 1,258 行 |
| v3 | `a6a43a4`（12-02 01:14） | 安装器改**裸机可装**（管理员检查 / OS build ≥19045 / `SHA256SUMS` 逐文件比对 / Secure Boot 直接 throw / `bcdedit` 开 testsigning / 证书导入 Root+TrustedPublisher / SYSTEM 计划任务 / 探活 `5199/api/health`）；同轮记录 5 条安装器问题 |
| v4 | `9738f06`（12-02 01:34） | `host-native-v11` 加 WinRT include + `runtimeobject.lib`；`build_setup.ps1` 在 ctl 缺失时**委派**给 `setup\Build-OfflineInstallerBundle.ps1`；发现 Rust 8 个错误（破损转义 + E0432 feature 门控） |
| v5 | `d54302a`（12-04 01:46） | `bridge-daemon` 改**零依赖裸 FFI**，v4 的 8 个 Rust 错误从根消失；再修 3 处包内错误：`controls.tsx:7` TS6192 无用 import、`dcomp_compositor.cpp:71` `IDCompositionVisual::SetStretch` 不存在、`main.rs:163/183` `"\\.\RAMBlockCache"` 中 `\R` 非法转义 |

### v5 验收（2026-12-04 01:46，实测）

- **`-Target all` → BUILD TARGET 'all' OK / exit 0 / 347.7s**，9 个目标全过：
  `driver` 202,752 B（未签基线）· `core` compiled=68 RUN_FAIL=0 · `ctl` 212,480 + 160,768 ·
  `ui` 4 工程 0 警告 0 错误 · `web` tsc+vite · `native-host` 261,120 ·
  `host-native-v11` 287,744 · `bridge-daemon` · `setup` 184,832
- **签名 + 部署（01:35，一次 UAC）**：`dist\RAMBlockCache.sys` = **205,024 B /
  `ba6606d40979562c430ca22d71a54147925529fc92f4bec5225caa104168c87f` / Authenticode Valid**，
  签发者 `CN=RAMBoostFS Root`（`DF1A0ADA…`）
- 三锚点同步：`deploy.ps1:42` / `verify_deploy_signature.ps1:27` / `dist .sha256` sidecar
- `System32` 副本同尺寸同哈希 / Valid
  —— **2026-12-04 01:57 独立复核：`dist` 与 `System32` 均为 `ba6606d4…` / 205,024 B**
- 服务 `BOOT_START(0)` / `Running` · `FilterArmed=1` · `DeploySeq=63` · `BootFailCount=0`
- `UpperFilters = volsnap,RAMBlockCache` · `Features\Flags = 0` · `ExcludeDirs=D:\加速`
- `verify_deploy_signature.ps1` exit 0；`check_signature.ps1` PASS (0 fail, 0 warn)

### 12-01 的两件事（GitHub 瘦身 + 源码包）

- **两轮瘦身**：跟踪文件 1105 → 693 → **478**，树 33.51 → 9.67 → **5.24 MB**（文件 −57%、体积 −84%）
  - 政策定调：**GitHub 只作源码镜像**（只留可编译文本 + 入口三件）
  - 回滚点：`tag pre-cleanup-20261201` = `fe29cc5`（清理前完整树）；`e14e3e5` = 第一轮后
  - 未 force-push，历史保留（旧 blob 仍在，仓库 size 回收会滞后）
- **源码 zip**：`C:/Users/陈/Desktop/RAMBlockCache-V10.4.3-build19-src-full-20261201.zip`
  10.90 MB / 936 条目 / 解压 29.42 MB / sha256 `8cda6a56…bade710`；CRC 与逐文件 SHA256 比对 0 差异

### 重要更正（v5 轮，推翻 v1–v4 的判断）

`src/ui/controller/RAMBlockCache.Controller/` 缺失是 **V11 架构设计，不是漏打包**。
`build/RAMBlockCache.sln` 只含 `RAMBlockCache.Setup` + `rbbench`/`rbprobe`/`rbtempguard`；
`build_setup.ps1:22/:58` 以该目录缺失作为**分流到 V11 原生路径的条件**。
v1–v4 三轮把它记作「缺件」，是判断错误（已在 12-04 提交里更正）。

### 残留门禁问题（v5 轮记录，**未修**）

| 门禁 | 现象 | 性质 |
|---|---|---|
| `check_xaml_resources.py` | 硬失败：`controller dir not found` | 与 V11 架构冲突，需改判据或废弃 |
| `check_proto_sync.py` | C# 侧缺失时打印 `Models.cs: 0 structs` 仍判 **PASS** | **「空集不得判 PASS」风险** —— 判据已失效却报绿 |
| `check_l2_contract.py` | 以 WARN 容忍缺失 | 降级容忍，非通过 |

---

## §0.7 门禁修复（2026-12-04 02:0x）

用户令「把残留那 3 条问题修掉，然后提交」。**修 4 条、留 1 条**（留的是真缺陷，需架构决策）。

### 已修（4 条，全部带正反例或变异验证，不是"变绿就算"）

| # | 脚本 | 原症状 | 修法 | 验证 |
|---|---|---|---|---|
| 1 | `check_xaml_resources.py` | `FAIL: controller dir not found`（硬失败） | 区分「架构替换」与「源码缺件」：`src/host-native` 存在 → **SKIP 并打印 NOT A PASS**；两者都缺 → 仍 FAIL | 正反例 **3/3**：A(都缺) rc=1 · B(有替代) rc=0 · C(真实布局) rc=0 |
| 2 | `check_proto_sync.py` | V11 模式下标 C# 侧 `0 structs / 0 组镜像` 却判 **PASS** | ① V11 代偿校验从 2 项字符串存在性 **加强为 4 项 ABI 数值锚点**（`RB_MSG_SIZE=8224` / `RB_MSG_HEADER_SIZE=16` / `IOCTL_RB_REQUEST=0x222000` / `RB_BOOTCFG_SIZE=80`）；② 输出改显式 `N/A（V11 native mode）`，不再显示误导性的 "0 structs" | **变异测试**：`RB_MSG_SIZE` 8224→8225 被抓住（rc=1），恢复后 sha 逐字节一致 |
| 3 | `check_l2_contract.py` | 打印 4 条 WARN 却报 `(0 fail, 0 warn)` | ① 新增 `n_absent` 计数并如实输出 `(0 fail, N skipped)`；② 缺失原因区分 `V11 native mode` 与 `source-only mirror` | 实跑：`(0 fail, 4 skipped)`，措辞正确 |
| 4 | `check_layout.py` | 根白名单缺 V11 的 3 个文档 → FAIL | 白名单加入 `INTEGRATION_ANCHORS.md` / `ITERATION_10_CHANGELOG.md` / `SHA256SUMS.txt`（与 `AGENTS.md` 同样显式登记并注明理由） | `GATE15 PASS` |

### 仍红 1 条（真实缺陷，**未掩盖**）

**`check_installer_contract.py`（Gate11）**：`[FAIL] missing tracked source: src/ui/web/bridge/server/index.ts`

取证结论：
- `src/ui/web/bridge/` 现在只剩 `native/` + `bridge-env.d.ts`，**`server/` 已随 V11 隔离删除**
- 但 payload 的 `webconsole.zip` **仍含** `bridge/server/index.ts` + `log-sink.ts`（3,933 条目 / 48.1 MB）
  ⇒ **当前交付物 `e5376f50…` 仍然可用**
- `build_setup.ps1:103/:165-176` 与 `start-webconsole.cmd` **仍指向 `bridge\server\index.ts`**
  ⇒ **重新跑 `build_setup.ps1` 会打不出完整包**（源码树已无该文件）

**性质**：交付链**可重建性**缺陷，不是当前产品缺陷。**需用户决策**：
- (a) 承认 V11 替代 → Gate11 改判据 + 废弃/改造 `build_setup.ps1`
- (b) 保 V10 链可重建 → 回填 `bridge/server` 源码（与 V11 架构冲突）

**门禁现状：18 个门禁中 17 绿、1 红（Gate11）**。

---

## §0.8 V11 宿主启动即崩 —— 根因已定位（2026-12-04 02:1x，报告 `309`）

**用户令**「不要 v10，只要 v11，启动不了，把问题写完一起推送上去」。

**现象**：双击 `src\host-native\build\RAMBlockCacheHost.exe` 启动即闪退，无窗口。
事件日志 `Application Error Id=1000`：`0xc0000005`，模块 = 自身，偏移 **`0x4813`**。

**根因（确定性，非推测）**：`DCompCompositor::Resize()` 缺空指针守卫。
`CreateWindowExW`（`main.cpp:266`）同步派发 `WM_SIZE` → `MainWndProc:179` 调
`compositor.Resize(1280,820)`，而 `compositor.Initialize()` 在 `main.cpp:291` **之后**才跑。
`AppState state{}` 零初始化 ⇒ `context_ == nullptr`。

反汇编 `0x140004813`：
```asm
mov rcx,qword ptr [rcx+28h]   ; context_（成员布局 +0x28，已逐项核对）
mov rax,qword ptr [rcx]       ; ← 崩溃：NULL
call qword ptr [rax+108h]     ; vtable 第 33 项 = ID3D11DeviceContext::OMSetRenderTargets
```
三实参 `(0, nullptr, nullptr)` 与 `OMSetRenderTargets(0,nullptr,nullptr)` 完全一致。

**与 V10 的差异**（为什么 V10 能跑）：
```cpp
// V10 glass_window.cpp:421   if (... || !swapChain_ || shuttingDown_) return;   ← 有守卫
// V11 dcomp_compositor.cpp:95 if (width==0||height==0||(宽高相等)) return;       ← 丢了
```

**修复**（一行，报告 §7）：`dcomp_compositor.cpp:95` 守卫补 `!context_ || !swapChain_ ||`。

**影响面**：仅此一处。`WebViewHost::Resize`（`:371`）与 V10 `LiquidGlassWindow::Resize` 均有守卫。

**未做**：未改源码（用户只要求写问题）；未编译验证补丁。
验收判据应为「出现窗口 + 事件日志无 Id=1000」，不是编译通过。

**`deliverables/RB-v11-open-console.cmd`**（提权启动 daemon + 开控制台）已就绪，**待 309 补丁修好后才有意义**。

---

## §0.9 v6 覆盖包已应用 —— **309 崩溃已修好并实测确认**（2026-12-04 23:1x）

用户令「覆盖」。包 = `C:\Users\陈\Downloads\RAMBlockCache_V11_0_Complete_Overwrite_v6.zip`
（477 条目 / 5.27 MB，**不含 SHA256SUMS.txt**，故逐文件自验）。

### 变更范围（逐字节比对，非自述）

| 项 | 数 |
|---|---|
| 与工作树完全相同 | 464 |
| **变更** | **13** |
| 新增 | 0 |

13 个变更文件：

```
src/bridge-daemon/src/main.rs              48,686 -> 60,021 B   (+11,335)
src/core/cache.c                           30,265 -> 30,265 B   (同大小/内容变)
src/driver/rb_common.h                     48,435 -> 48,892 B
src/driver/rbattach.c                      91,075 -> 92,246 B
src/driver/rbctl.c                         78,684 -> 79,437 B
src/driver/rbdriver.c                      77,863 -> 77,889 B
src/driver/rbio_budget.c                    9,299 -> 10,086 B
src/driver/rbio_worker.c                   79,581 -> 80,220 B
src/driver/rbmsg.c                         50,027 -> 50,141 B
src/driver/rbpref.c                        12,468 -> 12,468 B   (同大小/内容变)
src/host-native/src/dcomp_compositor.cpp    4,730 ->  4,853 B   (309 修复)
src/host-native/src/main.cpp               14,732 -> 14,984 B   (309 §7 建议)
src/scripts/buffer_write_baseline.txt       4,963 ->  4,965 B
```

覆盖后 13/13 与包内**逐字节一致**；编码保持原契约（`git diff` = 438 行真实内容变更）。

### v6 完整采纳了 309 报告的两条建议

```cpp
// dcomp_compositor.cpp：报告 §7 的补丁，原文照录
// [FIX 309] WM_SIZE arrives synchronously inside CreateWindowExW before Initialize() runs
if (!context_ || !swapChain_ || width == 0 || height == 0 || (width == width_ && height == height_)) return;

// main.cpp：报告 §7 的「顺带建议」——两个 Initialize 的返回值不再被忽略
if (!state.capture.Initialize(...))  { OutputDebugStringW(L"...capture Initialize failed..."); }
if (!state.renderer.Initialize(...)) { OutputDebugStringW(L"...renderer Initialize failed..."); }
```

### 编译（全部通过）

| 目标 | 产物 | 结果 |
|---|---|---|
| `driver` | `RAMBlockCache.sys` **204,288 B / `248494ee…`**（未签名） | BUILD OK；栈帧预算 OK（dispatch ≤230 B） |
| `host-native-v11` | `RAMBlockCacheHost.exe` **288,256 B / `d5b385d9…`** | HOST-NATIVE-V11 BUILD OK |
| `bridge-daemon` | `rbc-bridge-daemon.exe` | BUILD OK（6 warning，无 error） |

### 309 修复**实测验证通过**（关键）

| 判据 | 修复前 | v6 实测 |
|---|---|---|
| 窗口句柄 `MainWindowHandle` | 0（无窗口） | **1640286 / 5177944**（有窗口） |
| 内存占用 | 23 MB（起即崩） | **113 MB**（WebView2 + D3D 已初始化） |
| 存活时长 | < 1 s | **持续 20.3 s 未退出** |
| 事件日志 `Id=1000` | `0xc0000005 @0x4813` | **无** |

⇒ **309 根因已闭环**。窗口确实出现、进程稳定。

### 门禁

**18 个：17 ok / 1 FAIL**。唯一红仍是 `check_installer_contract.py`（Gate11，
`missing tracked source: src/ui/web/bridge/server/index.ts`）——**既有问题，与 v6 无关**。

### 新增工具

`deliverables/RB-v11-start.cmd`（ASCII + CRLF + 无 BOM）：双击 → 一次 UAC →
提权启动 daemon → 等 5199 → 启动 `RAMBlockCacheHost.exe`。幂等、只读。

### 未做

- **未提交**（R1：用户只说「覆盖」，未说提交）
- 未签名、未部署新 sys（`248494ee…` 仍是未签名件，dist/System32 仍是 `ba6606d4…`）
- Gate11 未处理（需架构决策，见 §0.7）

---

## §0.10 v6(1) 覆盖 —— 宿主功能增强 + 修 3 处包内编译错误（2026-12-04 23:3x）

用户令「覆盖」。包 = `RAMBlockCache_V11_0_Complete_Overwrite_v6 (1).zip`（477 条目 / 2.12 MB）。
（原 `v6.zip` 已不在 Downloads，新包比旧包大 1,496 B。）

### 覆盖 8 个，**刻意跳过 2 个**

| 覆盖（8） | 字节变化 | 性质 |
|---|---|---|
| `build/build.ps1` | 40,132 → 41,833 | 构建调整 |
| `setup/Build-OfflineInstallerBundle.ps1` | +235 | 安装包 |
| `src/host-native/shaders/liquid_glass.hlsl` | +140 | 着色器 |
| `src/host-native/src/glass_renderer.cpp` | +432 | 渲染 |
| `src/host-native/src/main.cpp` | 14,984 → 16,848 | **功能增强（见下）** |
| `src/host-native/src/webview_host.cpp` | 19,250 → 19,777 | WebView2 |
| `src/ui/web/src/hooks/useNativeGlassSync.ts` | 3,681 → 4,437 | 前端 |
| `src/ui/web/vite.config.ts` | +1 | 配置 |

**跳过（保留本地版本，否则会回退我的工作）**：

| 文件 | 本地 | 包内 | 覆盖后果 |
|---|---|---|---|
| `deliverables/HANDOVER-CURRENT.md` | 33,559 B | 29,960 B | **丢失 §0.9（v6 覆盖记录）** |
| `.gitignore` | 5,127 B | 5,096 B | **丢失 `!deliverables/RB-v11-start.cmd` 白名单** |

### v6(1) 的功能增强（`main.cpp` +148 行实质代码）

- **F9 热键切换"捕获排除"**：`RegisterHotKey(hwnd, 1, 0, VK_F9)` + `WM_HOTKEY` →
  `SetCaptureExclusion(!IsCaptureExcluded())`，解决玻璃窗口拍到自己
- **WebView2 缺失时降级**：`webview.Initialize` 失败 → `MessageBoxW` 提示
  + `ShellExecuteW` 用默认浏览器打开 `http://127.0.0.1:5199/`（不再黑屏无提示）
- **多显示器**：`MonitorFromWindow` 变化时重新 `QueryMonitorColorInfo` + `capture.Initialize`
- **`WM_NCCALCSIZE`** 返回 0（自绘无边框标题栏）
- 捕获排除时缓存"最后干净帧"（`s_lastCleanSrv`）

### 包内 3 处编译错误（已修，见 §4 新增 D-10）

`webview_host.cpp` 首编译失败，cl 报 3 处 C2664 —— **包作者未编译验证**：

| 行 | 错误 | 修法 |
|---|---|---|
| `:230` | `MoveFocus(0)` 不能把 `int` 转 `COREWEBVIEW2_MOVE_FOCUS_REASON` | 改 `COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC` |
| `:234` | `add_WebMessageReceived(WebMessageHandler*)` 不匹配 | `WebMessageHandler` 改继承 `ICoreWebView2WebMessageReceivedEventHandler`，`QueryInterface` 认对应 IID，`Invoke` 加 `override` |
| `:287` | `CreateCoreWebView2CompositionController(HWND, CompositionControllerHandler*)` 不匹配 | `CompositionControllerHandler` 改继承 `ICoreWebView2CreateCoreWebView2CompositionControllerCompletedHandler`，同上 |

**为什么改继承而不是 `reinterpret_cast`**：加 cast 能编过，但 `QueryInterface` 只认 `IID_IUnknown`，
COM 侧按派生 IID 查询会拿到 `E_NOINTERFACE` → 运行期静默失效。改继承才能保证契约正确。

### 编译 + 运行验证

| 目标 | 结果 |
|---|---|
| `host-native-v11` | **BUILD OK**；`RAMBlockCacheHost.exe` = **313,344 B / `ea13057b…`**（原 288,256） |
| `web` | **BUILD OK**（2.86s；仅 chunk>500kB 警告） |

**启动实测**（daemon 在 5199）：

| 判据 | v6 | v6(1) |
|---|---|---|
| hwnd | 1640286 | **1902220** |
| 内存 | 113 MB | **163.4 MB**（新功能已加载） |
| 存活 | 20.3 s | **15.1 s**（观察窗口内未退出） |
| `Id=1000` | 无 | **无** |

### 未做

- **未提交**（用户只说「覆盖」）
- 未签名、未部署（driver 本轮无改动，`248494ee…` 仍是未签名件）
- 未跑全门禁（只编译了受影响的两个 target）

---

## §0.11 v7 覆盖 —— 修好「WebView 挂不上」+ 渲染循环重构（2026-12-04 23:4x）

用户令「覆盖」。包 = `RAMBlockCache_V11_0_Complete_Overwrite_v7.zip`（478 条目 / 2.12 MB）。

**只变 2 个文件**（476 个与工作树相同，0 新增），且都是 C++ 源码 —— **无活文件冲突，直接全覆盖**。

| 文件 | 变化 | 性质 |
|---|---|---|
| `src/host-native/src/main.cpp` | 16,848 → 17,915（+1,067） | 渲染循环重构 |
| `src/host-native/src/webview_host.cpp` | 20,154 → 20,463（+309） | **修 WebView 挂载** |

### 关键修复：`dcompDevice` 被忽略 → WebView 视觉从未 Commit

```cpp
// v7 之前（参数名被注释掉 = 传进来就丢掉）
bool WebViewHost::Initialize(HWND hwnd, IDCompositionDevice* /*dcompDevice*/, ...)

// v7
bool WebViewHost::Initialize(HWND hwnd, IDCompositionDevice* dcompDevice, ...)
//   并把 dcompDevice 传进 CompositionControllerHandler / EnvironmentHandler，
//   在 put_RootVisualTarget(webVisual) 之后调用 dcompDevice_->Commit();
```

**DComp 的更改必须 `Commit()` 才生效**。不 Commit ⇒ WebView 的 visual 挂不到合成树上 ⇒
窗口存在但内容是空的。这是 v6/v6(1) 都没解决的那一层。

### `main.cpp` 渲染循环重构

- 抽出 `RenderOneFrame(AppState&, HWND, bool forceMoveDirty)`（原来内联在消息循环里）
- 新增 `inRender` **重入保护**（`if (state.inRender || IsIconic(hwnd)) return;`）
- 新增拖拽定时器 `kDragTimerId = 101`，拖动时强制出帧
- 新增 `lastWinX/lastWinY` 跟踪窗口位移（`moved` → `forceMoveDirty`）
- `dt` 加 clamp：`if (dt < 0 || dt > 0.1f) dt = 0.016f`（防异常跳帧）

### 编译

`host-native-v11` **BUILD OK**；`RAMBlockCacheHost.exe` = **313,344 B / `1731b84a…`**
（大小与 v6(1) 相同，哈希不同）。

### 运行验证（比 v6/v6(1) 更强的判据）

| 判据 | v6(1) | **v7** |
|---|---|---|
| 宿主 hwnd | 1902220 | 526962 |
| 宿主内存 | 163.4 MB | 149.8 MB |
| **`msedgewebview2.exe` 子进程** | 未测 | **22 个** ← WebView 真加载 |
| `Id=1000` | 无 | 无 |

**22 个 WebView2 子进程**（渲染器 / GPU / utility）⇒ 界面确实在渲染，不是空壳窗口。

### 未做

- **未提交**（用户只说「覆盖」）
- 未跑全门禁（只编译受影响 target）
- 驱动未变（`248494ee…` 仍未签名）

---

## §0.12 v7(1) 覆盖 —— 鼠标水波交互 + 修 3 处破损转义（2026-12-05 00:0x）

用户令「覆盖」。包 = `RAMBlockCache_V11_0_Complete_Overwrite_v7 (1).zip`（478 条目）。
473 相同 / **5 变化** / 0 新增。

### 覆盖 4 个，跳过 1 个活文件

| 文件 | 变化 | 处理 |
|---|---|---|
| `src/host-native/src/main.cpp` | 17,915 → 18,223（含本轮修复） | 覆盖 |
| `src/ui/web/src/styles/liquid-glass-v11.css` | 2,327 → 3,283（+956） | 覆盖 |
| `src/ui/web/src/hooks/useNativeGlassSync.ts` | 4,437 → 4,547（+110） | 覆盖 |
| `src/host-native/shaders/liquid_glass.hlsl` | 7,965 → 7,966（+1） | 覆盖 |
| `deliverables/HANDOVER-CURRENT.md` | 本地 39,559 vs 包内 37,160 | **跳过**（包内缺 §0.11 的 v7 记录） |

### 新增交互：鼠标划过玻璃注入水波

```cpp
state->renderer.InjectWaveImpulse(nx, ny, 0.075f, 0.72f);   // 前端发坐标 → 注入波脉冲
// 定义在 glass_renderer.cpp:286 / hpp:30（符号存在，非未定义引用）
```
配套：窗口消息增加别名兼容（`rbc-window-drag`，以及 `"minimize"`、`"maximize"`、`"close"` 带引号形式）；
maximize 后回发 `{"type":"rbc-window-state","maximized":...}` 给前端同步 UI；`DefWindowProcW` 兜底。

### 包内错误 2 类（均已修）

**① 3 处破损转义（C3688，首次编译即失败）**

```cpp
L""minimize""   →  L"\"minimize\""      (:414)
L""maximize""   →  L"\"maximize\""      (:419)
L""close""      →  L"\"close\""         (:428)
```
包生成时 JSON 转义 `\"` 被吞（与 v4 的 Rust `contains(""on":true")` 同类）。

**② 链接失败 LNK1104（不是代码问题）**

```
LINK : fatal error LNK1104: 无法打开文件 ...\RAMBlockCacheHost.exe
```
根因：**上一轮启动的 host 进程仍持有 exe**。
处置：`Stop-Process -Name RAMBlockCacheHost` → 再编译即过。

> **编译纪律（新增）**：重编 `RAMBlockCacheHost.exe` 前先确认无 `RAMBlockCacheHost` 进程在跑，
> 否则必然 LNK1104。这不是代码缺陷，别浪费时间查符号。

### 编译 + 运行

`host-native-v11` **BUILD OK**；`RAMBlockCacheHost.exe` = **314,368 B / `2aa68c13…`**
`web` **BUILD OK**（2.46s）

| 判据 | v7 | **v7(1)** |
|---|---|---|
| 宿主 hwnd | 526962 | 723168 |
| 宿主内存 | 149.8 MB | 161.7 MB |
| `msedgewebview2.exe` 子进程 | 22 | **22** |
| `Id=1000` | 无 | 无 |

### 未做

- **未提交**（用户只说「覆盖」）
- 未跑全门禁；驱动未变

---

## §0.13 v8 覆盖 —— 画质分级 + 用户透明度（2026-12-05 00:3x）

用户令「覆盖」。包 = `RAMBlockCache_V11_0_Complete_Overwrite_v8.zip`（478 条目）。
472 相同 / **6 变化** / 0 新增。**本包 main.cpp 无破损转义（干净）**。

### 覆盖 5 个，跳过 1 个活文件

| 文件 | 变化 | 说明 |
|---|---|---|
| `src/host-native/src/glass_renderer.cpp` | 18,538 → 19,883（**+1,345**） | 渲染主体扩展 |
| `src/host-native/src/glass_renderer.hpp` | 3,668 → 3,974（+306） | 新接口 |
| `src/ui/web/src/styles/liquid-glass-v11.css` | 3,283 → 4,342（**+1,059**） | 样式 |
| `src/host-native/src/main.cpp` | 18,223 → 18,616（+393） | 消息/参数 |
| `src/host-native/shaders/liquid_glass.hlsl` | 7,966 → 7,974（+8） | 着色器 |
| `deliverables/HANDOVER-CURRENT.md` | 本地 42,076 vs 包内 39,559 | **跳过**（包内缺 §0.12） |

### 新增公开接口（`glass_renderer.hpp`）

```cpp
void UpdateCards(const std::vector<GlassCardInput>& cards);
void InjectWaveImpulse(float normX, float normY, float radius, float strength);   // v7(1)
void SetQualityTier(QualityTier tier) noexcept;                                   // v8 新增
void SetUserTranslucency(float t) noexcept;                                       // v8 新增
```

⇒ 画质分级 + 用户可调透明度。

### 编译 + 运行

`host-native-v11` **BUILD OK**；`RAMBlockCacheHost.exe` = **341,504 B / `864ef4c8…`**
（v7(1) 为 314,368 B，本版 +27 KB）
`web` **BUILD OK**（2.91s）

| 判据 | v7(1) | **v8** |
|---|---|---|
| 宿主 hwnd | 723168 | 1705788 |
| 宿主内存 | 161.7 MB | 162.7 MB |
| `msedgewebview2.exe` 子进程 | 22 | **22** |
| `Id=1000` | 无 | 无 |

### 编译坑（复发一次，已记入纪律）

编译前若 `RAMBlockCacheHost.exe` 仍在运行 → `LNK1104 无法打开文件`。
本次**先 `Stop-Process -Name RAMBlockCacheHost` 再编，一次通过**。

### 工作树现状（重要：v7(1) 与 v8 未分批提交）

`v7(1)` 的 5 项改动**当时未提交**，v8 直接覆盖在其上。因此当前工作树 = **v7(1) + v8 合并**：
`glass_renderer.cpp/.hpp`、`main.cpp`、`liquid_glass.hlsl`、`liquid-glass-v11.css`、
`useNativeGlassSync.ts`（仅 v7(1)）、`HANDOVER-CURRENT.md`。
**若需分开追溯，v7(1) 的内容见本节 §0.12。**

### 未做

- **未提交**（用户只说「覆盖」）
- 未跑全门禁；驱动未变

---

## §0.14 v9 覆盖 —— 无边框窗口边缘拖拽调整 + 遮挡检测优化（2026-12-05 00:4x）

用户令「覆盖」。包 = `RAMBlockCache_V11_0_Complete_Overwrite_v9.zip`（480 条目）。
471 相同 / **7 变化** / **2 新增（均为 `__pycache__/*.pyc`，已跳过）**。

**本包质量最好**：`main.cpp` 无破损转义；`HANDOVER-CURRENT.md` 与本地**逐字节相同**
（44,521 B）——说明包是用最新交接册打的，不用跳过也不用改。

### 覆盖 7 个

| 文件 | 变化 | 性质 |
|---|---|---|
| `src/host-native/src/main.cpp` | 18,616 → 21,619（**+3,003**） | 边缘拖拽 + 遮挡检测 |
| `src/host-native/src/glass_renderer.cpp` | 19,883 → 20,648（+765） | 渲染 |
| `src/host-native/src/glass_renderer.hpp` | 3,974 → 4,062（+88） | 接口 |
| `src/host-native/src/desktop_capture.cpp` | 7,107 → 7,352（+245） | 捕获 |
| `src/host-native/shaders/blur_lds_1d.hlsl` | 1,447 → 1,551（+104） | 模糊 |
| `src/ui/web/src/styles/liquid-glass-v11.css` | 4,342 → 4,455（+113） | 样式 |
| `src/host-native/src/dcomp_compositor.cpp` | 4,853 → 4,833（**−20**） | 精简 |

### 新增：无边框窗口可拖边缘改变大小

```cpp
case WM_NCHITTEST:   // 非最大化时才允许
    constexpr LONG kBorder = 5;
    if (top && left)  return HTTOPLEFT;
    if (top && right) return HTTOPRIGHT;
    if (bottom && left)  return HTBOTTOMLEFT;
    if (bottom && right) return HTBOTTOMRIGHT;
    if (left)   return HTLEFT;
    if (right)  return HTRIGHT;
    if (top)    return HTTOP;
    if (bottom) return HTBOTTOM;
    return HTCLIENT;
```

配套：`RenderOneFrame(..., bool syncPresent = true, bool knownOccluded = false)` 增加两参数；
拖动时 `RenderOneFrame(*state, hwnd, true, false)`。
遮挡检测改为 `GetWindowRect(prev)` **矩形相交预筛**，跳过与自身不重叠的窗口（减少无效枚举）。

### 编译 + 运行

`host-native-v11` **BUILD OK**；`RAMBlockCacheHost.exe` = **343,552 B / `01549157…`**
`web` **BUILD OK**（2.53s）

| 判据 | v8 | **v9** |
|---|---|---|
| 宿主 hwnd | 1705788 | 3344434 |
| 宿主内存 | 162.7 MB | 104.8 MB |
| `msedgewebview2.exe` | 22 | **21** |
| `Id=1000` | 无 | 无 |

> 21 vs 22 是 WebView2 子进程合并/波动，不影响"WebView 已加载"的判定。

### 包质量观察（可复用的判断）

v9 是这六轮里第一版**同时满足**「无破损转义 + HANDOVER 与本地同步 + 无活文件冲突」的包。
前几轮每次都要处理其中至少一项。**逐文件比对这一步不能省**，但 v9 证明包作者在收敛。

### 未做

- **未提交**（用户只说「覆盖」）
- 未跑全门禁；驱动未变

---

## §0.15 v10 覆盖 —— 图标资源 + 修 cargo 缺 --offline（2026-12-05 01:0x）

用户令「覆盖」。包 = `RAMBlockCache_V11_0_Complete_Overwrite_v10.zip`（482 条目）。
474 相同 / **4 变化** / **4 新增**（2 个是 `.pyc`，跳过）。

### 覆盖 3 个 + 新增 2 个资源

| 文件 | 变化 | 处理 |
|---|---|---|
| `src/host-native/src/main.cpp` | 21,619 → 23,445（**+1,826**） | 覆盖 |
| `src/bridge-daemon/src/main.rs` | 60,021 → 60,213（+192） | 覆盖 |
| `src/host-native/CMakeLists.txt` | 3,883 → 3,898（+15） | 覆盖 |
| `src/host-native/src/app.ico` | **新增** 25,015 B | 覆盖 |
| `src/host-native/src/app.rc` | **新增** 19 B（`101 ICON "app.ico"`） | 覆盖 |
| `deliverables/HANDOVER-CURRENT.md` | 本地 47,231 vs 包内 44,521 | **跳过**（缺 §0.14） |
| `__pycache__/*.pyc` ×2 | — | **跳过**（编译缓存） |

### 🔴 发现 1：`cargo build` 缺 `--offline` → 构建卡死 9 分钟（已修）

`build.ps1:695` 原为 `& $cargoExe build --release`。
本项目 `Cargo.toml` 的 `[dependencies]` **为空**（零外部 crate），但 cargo 默认仍会尝试
访问 registry 索引；本机代理间歇 502 ⇒ **bridge-daemon 构建挂起 9 分 19 秒**（本次实测卡住）。
处置：加 `--offline`，实测 **0.7 秒**完成。

```diff
- & $cargoExe build --release
+ & $cargoExe build --release --offline
```

### 🟠 发现 2：`app.rc` 未被构建链接入 —— 图标当前不生效（未修，需决策）

v10 新增 `app.ico`（25 KB）+ `app.rc`（`101 ICON "app.ico"`），但：

- `build/build.ps1` 里 `.rc` 只出现在**日志文件名**（`"$($h.name).rc.log"`），**没有 `rc.exe` 调用**
- 也就是说这两个文件目前是**死资源**：exe 不会带图标
- `CMakeLists.txt` 虽然 +15 行（可能加了 .rc），但我们的构建走 `cl+fxc`，**不走 cmake**

⇒ 要真正生效需要给 `build.ps1` 的 `host-native-v11` 段加一步：
`rc.exe /fo app.res app.rc` → link 时把 `app.res` 加进 `$objs`。
**本轮未做**（超出「覆盖」范围，且改构建链需单独验证）。

### 编译 + 运行

| 目标 | 结果 |
|---|---|
| `host-native-v11` | **BUILD OK** — `RAMBlockCacheHost.exe` **347,648 B / `3af7212b…`** |
| `bridge-daemon` | **BUILD OK**（`--offline` 后 0.7s）— `rbc-bridge-daemon.exe` 342,016 B |

| 判据 | v9 | **v10** |
|---|---|---|
| 宿主 hwnd | 3344434 | 1968132 |
| 宿主内存 | 104.8 MB | 94.9 MB |
| `msedgewebview2.exe` | 21 | **21** |
| `Id=1000` | 无 | 无 |

### 未做

- **未提交**（用户只说「覆盖」）
- **`app.rc` 未接入构建**（见发现 2）
- 未签名、未部署；driver 未变

---

## §0.16 图标接入构建（2026-12-05 01:1x）

用户令「图标接上，加 rc.exe 那步」。§0.15 的发现 2 已闭环。

### 改动：`build/build.ps1` host-native-v11 段（link 之前插入 rc 编译）

```powershell
# [2026-12-05] app.rc -> app.res：链接后 exe 才带图标
# rc.exe 取与 fxc 同一 SDK 版本；rc 对 ICON 的相对路径按 cwd 解析，
# 故先 Push 到 src 目录再编（app.rc 内写的是 "app.ico"）。
$appRc = Join-Path $wd 'src\app.rc'
if (Test-Path -LiteralPath $appRc) {
    $rcExe = Join-Path $WinSdk "bin\$SdkVer\x64\rc.exe"
    Assert-Path $rcExe 'rc.exe (icon resource compiler)'
    $appRes = Join-Path $od 'app.res'
    Push-Location (Join-Path $wd 'src')
    try {
        $rc = Invoke-Native $rcExe (@('/nologo', "/fo$appRes", 'app.rc')) (Join-Path $env:TEMP 'rbc-v11-rc.log')
    } finally { Pop-Location }
    if ($rc -ne 0) { Fail 'host-native-v11 resource compile failed (app.rc)' }
    $objs += $appRes
}
```

**两个必须注意的点**（都是踩过才知道的）：

1. **`rc.exe` 名与脚本已有的 `$rc` 变量冲突**——脚本里 `$rc` 是 cl/link 的返回码。
   故变量名用 `$rcExe`，否则会把路径写进返回码变量、后续 `-ne 0` 判断永远为真。
2. **rc 对 `ICON "app.ico"` 的相对路径按 cwd 解析**，不是按 `.rc` 所在目录。
   `app.rc` 位于 `src\host-native\src\`，而构建 cwd 是 `src\host-native\`，
   直接编会报 `RCC1010 cannot open file app.ico`。必须先 `Push-Location` 到 `src`。

### 验证

| 判据 | 接入前 | **接入后** |
|---|---|---|
| exe 体积 | 347,648 B | **373,248 B**（+25,600，≈ app.ico 的 25,015 B + 资源头） |
| `.rsrc` 段 | 无 | **有**：`59000 [6358] RVA [size] of Resource Directory` |
| sha256 | `3af7212b…` | **`99fd0b08…`** |
| 启动 | 正常 | **hwnd=3738204 / 98.0 MB / 21 个 WebView2 / 无 `Id=1000`** |

独立预验：`rc.exe /nologo /fo app_test.res app.rc`（cwd=src）→ `rc=0`，产物 25,272 B。

### 未做

- **未提交**（用户只说「图标接上」，未说提交）
- 未签名、未部署；driver 未变

---

## §0.17 Gate11 改造完成 —— 18/18 全绿，且**更正了 §0.15 的一处误判**（2026-12-05 01:1x）

用户令「先按 (a) 改 Gate11，把 build_setup.ps1 也改造」。

### ⚠️ 先更正我自己的错误判断

§0.15 我写过「重新跑 `build_setup.ps1` 会静默打出缺 bridge/server 的坏包」——**这个结论是错的**。

`build_setup.ps1:58-63` 本来就有 V11 委派分支：

```powershell
if (-not (Test-Path -LiteralPath $ctl)) {
    Write-Host "== V11 native mode: delegating to setup\Build-OfflineInstallerBundle.ps1 =="
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $v11Bundle
    exit $LASTEXITCODE
}
```

`$ctl = src\ui\controller\RAMBlockCache.Controller` **不存在** ⇒ 脚本立即委派并 `exit`，
**根本走不到 `:86` 的 `Copy-Item bridge`**。而委派目标 `:39-40` 明确
`Copy-Item ... rbc-bridge-daemon.exe`。

⇒ **`build_setup.ps1` 不需要改造，交付链本来就是通的。**
我当时只看了 `:86` 就下结论，没检查 `:58` 的前置 `exit`。

### 改造内容：只改 `check_installer_contract.py`（7 个检查中动 2 个）

**V11 模式判定**（两边都要有证据，不能"index.ts 不在就默认 V11"）：

```python
RUST_DAEMON = ROOT / "src" / "bridge-daemon" / "src" / "main.rs"
V11_NATIVE_MODE = (not INDEX_TS.exists()) and RUST_DAEMON.is_file()
V11_LAUNCHER = "rbc-bridge-daemon.exe"
```

**检查 3（launcher）**：从「要求 `build_setup.ps1` 自己 emit 启动器」改为**证明委派链**：

| 断言 | 锚定动作 |
|---|---|
| `build_setup.ps1` 必须委派 | 文本含 `Build-OfflineInstallerBundle.ps1` |
| 委派目标存在 | `setup/Build-OfflineInstallerBundle.ps1` + `Install-RAMBlockCache.ps1` |
| 真的打包 daemon | `Copy-Item[^\n]*rbc-bridge-daemon\.exe` |
| 真的启动 daemon | `Start-Process[^\n]*(\$daemonExe\|rbc-bridge-daemon)` |
| 就绪探针仍在 | `5199/api/health` |
| `start-webconsole.cmd` | **SKIP**（V10 payload 遗留，V11 不用；不判 FAIL 也不判 PASS） |

**检查 4（SPA 托管）**：从 `index.ts` 的 `import.meta.url` 改为 daemon 的不变量：

| 断言 | 值 |
|---|---|
| `fn resolve_web_root()` 存在 | 静态根解析器 |
| `env::current_exe()` 出现 | **锚在 exe 路径，不依赖 cwd** |
| `RBC_WEB_ROOT` 出现 | 显式覆盖 |
| `fn sanitize_rel_path` + `Component::CurDir` | **路径穿越防护** |

其余 5 个检查（payload 文件名集合、README 模板、engine_c WARN、wrappers、ci.yml）**未动**。

### 判据收紧（关键：从"名字出现"到"动作存在"）

首版写成 `if V11_LAUNCHER not in bt` —— 太松：bundle 里 `Write-Host "Building rbc-bridge-daemon.exe..."`
这种**日志**也能满足，哪怕 `Copy-Item` 被删。已改为正则锚到动词本身。

### 验证：变异测试 **4/4 KILL**

| 变异 | 结果 |
|---|---|
| bundle 的 `Copy-Item` 破坏 | rc=1，抓 `has no Copy-Item` ✅ |
| install 的 `Start-Process` 破坏 | rc=1，抓 `has no Start-Process` ✅ |
| install 删 `5199/api/health`（3 处） | rc=1，抓 `lost its /api/health` ✅ |
| `build_setup.ps1` 删委派目标（2 处） | rc=1，抓 `does not delegate` ✅ |

baseline PASS；所有文件变异后逐字节恢复（sha 校验通过）。

### 全门禁：**18/18 全绿（本仓首次）**

```
check_repo / proto_sync / xaml / node / geom / stats / ctl_freshness / blocksize
check_installer_contract(ok) / config_decode / poolcopy / buffer_write
check_layout / build_manifest / ioctl_registry / proto_codegen / ts_proto_sync / l2_contract
红: 无
```

### 一条要记住的变异测试陷阱

首轮变异用了**超串替换**（`rbc-bridge-daemon.exe` → `rbc-bridge-daemonX.exe`），
结果 `"…exe" in "…exeX"` 恒为 True ⇒ 变异根本没生效 ⇒ "没 KILL" 是**假信号**。
**变异必须让被检字符串彻底消失**（替换成不含原串的内容，或破坏动词），
否则测的是替换动作不是判据。

### 未做

- **未提交**（用户只说「改」，未说提交）
- `start-webconsole.cmd` 仍留在 payload（属 V10 的 13 件之一，删它会让检查 1 红）

---

## §0.18 驱动签名部署已执行 —— 驱动 5 项全过，guard 任务缺失待判（2026-12-05 01:2x）

用户令「做吧，驱动签名部署走一遍」→「选 1，先跑 RB-v11-sign-deploy.cmd 复查任务」→「把这些问题写出来推送上去，等待判断」。

**完整报告 = `deliverables/310-driver-sign-deploy-result-and-guard-task-gap-2026-12-05.md`**

### 已通过（5 项，逐项实测）

| 项 | 值 |
|---|---|
| 磁盘哈希 | `dist` = `System32` = **`edd565b4c132b97a…`** / 206,560 B（签名前 204,288） |
| 三锚点 | `deploy.ps1:42` / `verify_deploy_signature.ps1:27` / sidecar 全部 MATCH |
| Authenticode | 两处均 **Valid**，signer `CN=RAMBoostFS Root`，exp 2126-10-10 |
| 服务 | `Start=0` BOOT_START / `Group=System Bus Extender` / Running |
| 武装+红线 | `FilterArmed=1` / `DeployAck=0` / `DeploySeq=64→65` / `Features\Flags=0` / `UpperFilters=volsnap,RAMBlockCache` |

### ~~未闭环：guard 任务缺失~~ **【已更正：任务一直存在，见 §0.20】**

`RAMBoostBootGuard` / `RAMBoostLogonDisarm` 在 211 个任务里**查不到**（`Get-ScheduledTask` 工具正常，能列 NVIDIA/OneDrive）。

但 `DeploySeq` 变 65 且未回滚 ⇒ 按 `deploy.ps1:605` 的 `AssertTaskOnDisk` 逻辑，回滚没发生说明**断言没抛** ⇒ **任务 XML 应在磁盘**。

⇒ 两种可能均未证实：**A** 文件在但调度器不认（断言只验文件存在＝盲区）；**B** `Test-Path` 误判。

非管理员读不了 `C:/Windows/System32/Tasks/`（ACCESS DENIED），`schtasks.exe` 被安全策略禁止，故未当场定案。

### 已就绪但未执行

`deliverables/RB-diag-guard.cmd`（**只读**，自提权，10 秒）：输出任务 XML 存在性 / 调度器可见性 / Schedule 服务 / guard 脚本 / 武装状态。不部署、不签名、不写注册表。

### 若现在重启的代价

`Seq≠Ack` ⇒ 宽限生效，首次启动大概率正常。但：
- 无 `boot_guard` ⇒ 启动失败**不会**自动退回 `UpperFilters=volsnap-only`，只能 WinRE 跑 `offline_rollback.cmd`
- 无 `logon_disarm` ⇒ 成功后**不会**清 `FilterArmed`，将持续为 1

### 待判断（3 条，见报告 §6）

**J-1** 是否先跑只读诊断区分 A/B；**J-2** 若为 A，修法（删 XML 重建 vs 其他）；**J-3** guard 缺失下是否重启。

### 现状

- **驱动文件已就位、已签名、已武装，但内存中是旧映像**（启动 22:09 / 文件 01:22）
- **未重启**（R8）
- 未改 `deploy.ps1`（发现断言盲区，改动需先判断）

---

## §0.19 v11 覆盖 —— 报告 310 的两个问题都被包修掉了（2026-12-05 01:4x）

用户令「覆盖」。包 = `RAMBlockCache_V11_0_Complete_Overwrite_v11.zip`（484 条目）。
475 相同 / **7 变化** / **2 新增（`.pyc`，跳过）**。

### 覆盖 7 个

| 文件 | 变化 | 性质 |
|---|---|---|
| `src/scripts/deploy.ps1` | 37,022 → 39,264（**+2,242**） | **修 [310] guard 盲区** |
| `src/scripts/sync_anchors.ps1` | 4,968 → 6,522（**+1,554**） | **修 [310 J-4] README 同步** |
| `src/host-native/src/main.cpp` | 23,445 → 24,182（+737） | UI |
| `src/host-native/src/webview_host.cpp` | 20,463 → 20,622（+159） | WebView2 |
| `src/host-native/src/glass_renderer.hpp` | 4,062 → 4,095（+33） | 接口 |
| `src/host-native/src/webview_host.hpp` | 871 → 889（+18） | 接口 |
| `src/host-native/src/glass_renderer.cpp` | 20,648 → 20,633（−15） | 清理 |

**跳过**：2 × `__pycache__/*.pyc`。

### ✅ 包直接印证了报告 310 的假设 A，并给了兜底

`deploy.ps1` 新增段标注 `# [310]`：

```powershell
# [310] Also verify Task Scheduler service visibility (not just file presence)
$schedTask = Get-ScheduledTask -TaskPath '\' -TaskName $Name ...
if (-not $schedTask) {
    Write-Host "[warn] task ... on disk but not visible to Get-ScheduledTask; re-registering via Schedule.Service"
    $svc = New-Object -ComObject Schedule.Service; $svc.Connect()
    $td = $svc.NewTask(0); ... $rootFolder.RegisterTaskDefinition($Name, $td, 6, 'SYSTEM', $null, 5)
}
```

⇒ **确认是「XML 在磁盘但调度器不认」**（假设 A 成立），原 `AssertTaskOnDisk` 只验文件存在 = 盲区。
⇒ 新逻辑：COM `Schedule.Service` 直接 `RegisterTaskDefinition` 兜底重注册。

### ✅ `sync_anchors.ps1` 已把根 README.md 纳入同步（J-4 闭环）

新增 `:86-103`，正则 `^\|\s*`dist/RAMBlockCache\.sys`\s*\|\s*`<64hex>`` `...`，标注 `[310 J-4]`。

**实测**（dist 已是签名件 `edd565b4`）：

```
sha256: edd565b4c132b97a1b468df53cea2203e574cd7d8a59edfc82b175421525425b
status: Valid (CN=RAMBoostFS Root, O=RAMBoostFS, C=CN)
  [ok] already in sync: deploy.ps1
  [ok] already in sync: verify_deploy_signature.ps1
  [ok] already in sync: README.md
rc=0
```

⇒ 三处自动同步，与我 §0.18 的手工结果一致（幂等成立）。

### 编译 + 门禁

| 项 | 结果 |
|---|---|
| `host-native-v11` | **BUILD OK** — `RAMBlockCacheHost.exe` **373,248 B / `fe038190…`**（图标仍在） |
| 18 门禁 | **18/18 全绿** |
| Gate22 | **rc=0** |

### 由此带来的下一步（重要）

`deploy.ps1` 现在自带 guard 任务兜底 ⇒ **只需重跑一次 `RB-v11-sign-deploy.cmd` 即可修好 guard 任务**，
不必再单独诊断（J-1 / J-2 已被包解决）。跑完可复查任务是否落盘，再决定是否重启（J-3）。

### 未做

- **未提交**（用户只说「覆盖」）
- ~~未重跑部署（guard 任务仍是缺失状态）~~ **【已更正：任务存在，见 §0.20】**

---

## §0.20 更正 + 签名部署最终状态 —— **可重启**（2026-12-05 01:46）

用户跑 `RB-diag-guard.cmd`（自提权、只读）后定案。**这是对 §0.18/§0.19 与报告 310 的更正。**

### ⚠️ 更正：guard 任务从来就存在，之前是误判

提权实测：

```
[FILE] RAMBoostBootGuard   EXISTS  3,520 B  mtime 2026/12/05 01:44
[FILE] RAMBoostLogonDisarm EXISTS  3,532 B  mtime 2026/12/05 01:44
TaskName : RAMBoostBootGuard    State : Ready    TaskPath : \
TaskName : RAMBoostLogonDisarm  State : Ready    TaskPath : \
另有第四个：RAMBlockCacheBridge
```

**误判原因**：我所有 `Get-ScheduledTask` 查询都跑在**非管理员会话**。两个任务以 `SYSTEM`
注册，默认 ACL 只给 SYSTEM + Administrators 读 ⇒ **普通用户枚举时根本不出现**。
把「我看不到」当成「不存在」。

### 🔑 判据纪律（新增，必须遵守）

**判断计划任务是否存在，必须在提权上下文执行，或直读 `C://Windows//System32//Tasks//<n>`**
（该目录普通用户 ACCESS DENIED）。**低权限会话的枚举结果不能证明「不存在」**。
这条与「空集不得判 PASS」同源：**权限受限导致的空集，不是空集，是不可见**。

### 最终状态（完整，可重启）

| 项 | 值 |
|---|---|
| 驱动 | `System32` = `edd565b4c132b97a…` / 206,560 B / **Valid**（CN=RAMBoostFS Root） |
| 服务 | `Start=0` BOOT_START / `System Bus Extender` / Running |
| 武装 | `FilterArmed=1` / `DeployAck=0` / `DeploySeq=66`（Seq≠Ack ⇒ 宽限生效）/ `BootFailCount=0` |
| boot guard | **Ready**（AtStartup，SYSTEM）⇒ 启动失败可自动退回 `volsnap-only` |
| logon disarm | **Ready**（AtLogOn，SYSTEM）⇒ 启动成功会清 `FilterArmed` |
| 红线 | `Features\Flags = 0`；`UpperFilters = volsnap,RAMBlockCache` |
| 内存映像 | 仍是旧的（启动 22:09 / 文件 01:22）⇒ **需重启才加载新驱动** |

### 重启后应验的四条

1. 正常进桌面（非 WinRE）
2. `Get-Service RAMBlockCache` = Running
3. `FilterArmed` 被 `logon_disarm` 清成 **0**
4. `UpperFilters` 仍是 `volsnap,RAMBlockCache`；`C://ProgramData//RAMBoost//boot_guard.log` 新增今天一行

### 报告 310 已同步更正

`deliverables/310-…-2026-12-05.md` §0 顶部加了更正块，§3.2/§4/§5/§6 均标注更正状态；
J-1..J-4 **全部关闭**（J-4 由 v11 包修复并实测）。

---

## §0.21 重启后验证 —— **签名部署整条链路走通**（2026-12-05 01:58）

用户重启后令「把这四条发我」→「写进 HANDOVER 并推送」。

### 四条验证（逐项实测）

| # | 判据 | 实测 | 结论 |
|---|---|---|---|
| ① | 正常进桌面（非 WinRE） | 上次启动 `2026-12-05 01:55:18`，启动模式=正常，已运行 1.7 min | **PASS** |
| ② | 服务 Running | `Status=Running` / `Start=0`(BOOT_START) / `Driver State=Running Started=True` | **PASS** |
| ③ | `FilterArmed` 清 0 | `FilterArmed=0` / `DeployAck=66`(=Seq) / `BootFailCount=0` / `LastBootHealthy=1` | **PASS** |
| ④ | `UpperFilters` 完整 | `volsnap,RAMBlockCache` | **PASS** |

### ⚠️ 第 4 条原判据不可执行（已换判据）

我原先给的判据是「`boot_guard.log` 新增今天一行」——**这条不可执行**。

读全文确认：`logon_disarm.ps1`（13 行）与 `boot_guard.ps1`（4,423 B）**都不写任何日志**，
两个脚本里没有一处 `Add-Content` / `Out-File` / `Set-Content`。
`C://ProgramData//RAMBoost//boot_guard.log`（175 B）与 `logon_disarm.log`（88 B）
mtime 都停在 **2026-10-13**，是**旧版本脚本**的遗留产物。

> 这与本项目历史上的 `c` 那个坑完全同类（§1.4.6 曾写「看日志里的 `c`」，
> 但 `rbthermal.c:106/:108` 从不输出 `c`）。**判据必须对着真实存在的信号写。**

**替代判据（硬证据）**：`Parameters\BootReachedUser = 1`。
`boot_guard.ps1:59` 只在「健康路径 + 服务 Running + UpperFilters 仍含 RAMBlockCache」时发这张票据。
`FilterArmed=0` + `UpperFilters` 完整 + `BootReachedUser=1` 三者同时成立 ⇒ 两个 guard 都正常工作。

### 完整状态快照（重启后）

```
驱动文件   : edd565b4c132b97a… / 206,560 B / Valid (CN=RAMBoostFS Root)
驱动文件时间: 2026-12-05 01:44:22
系统启动   : 2026-12-05 01:55:18   ← 新件已加载（文件早于启动 11 分钟）
TestSigned : 1    Signer : <C>CN</C><O>RAMBoostFS</O><CN>RAMBoostFS Root</CN>

Parameters:
  FilterArmed=0  DeploySeq=66  DeployAck=66  BootFailCount=0
  LastBootHealthy=1  BootReachedUser=1  BootSeq=15
  BlockSize=4096（白名单内）  WriteBack=0  CachePagingIo=0
  CacheSizeMB=0  Enabled=1  ResumeLetters=D  InstallLocation=D:\加速
Features\Flags = 0
UpperFilters   = volsnap,RAMBlockCache
```

### 结论

**签名 → staging → 三锚点同步 → 部署 → 重启 → 新驱动运行，整条链路首次完整走通。**
`RAMBlockCache.sys` 从 `ba6606d4`(205,024 B 旧签名件) 换成 `edd565b4`(206,560 B 新签名件)，
BOOT_START 加载成功，两个 guard 任务均执行，武装状态被正确清除。

### 无崩溃

本次启动以来 System 日志无 `Kernel-Power(41)` / `BugCheck` / `WER` 错误。

---

## §0.22 功能测试 + V11 离线安装包（2026-12-05 02:10）

用户令「先测试功能，然后打包 setup」→「把测试结果和打包信息写进 HANDOVER 推送」。

### 功能测试：6 项全过

前置：用 `deliverables/RB-v11-start.cmd` 自提权启动（daemon 必须管理员才能打开 `\.\RAMBlockCache`；
非管理员会降级为 `user-mode-standby`，`driverConnected=false`）。

| # | 项目 | 实测 |
|---|---|---|
| 1 | daemon 连驱动 | `driverConnected: **true**` / `mode: **kernel-active**` |
| 2 | `/api/stats` × 30 压测 | **30/30 全 200**，平均 11 ms，全程 `kernel-active` |
| 3 | 卷枚举 | 5 个卷，**仅 `D:` Attached=1**（其余 C/E/F/N Attached=0） |
| 4 | **数据完整性** | 写 22 MB 随机 → 读回 **SHA256 逐字节一致** |
| 5 | IO 统计正确性 | `Δ WriteBytes = 23,167,488 B` = 实际写入的 **100.4%** |
| 6 | 崩溃 | **无 BugCheck(1001) / Kernel-Power(41)** |

**两个必须解释清楚的现象（都不是缺陷）**：

1. **`ReadReq` 恒为 1**：读了 23 MB 的 `D:\加速` 下 DLL，读计数不动。
   原因 = 这些文件早被 V10 运行过，数据在 **Windows 系统文件缓存**里，FSD 不下发 IRP ⇒ 驱动看不到。
   **要测读路径必须绕过系统缓存**（`FILE_FLAG_NO_BUFFERING`）或读缓存已淘汰的大文件。
2. **`WriteBytes` 先只涨 6.3 MB，3 秒后补齐到 23.2 MB**：**延迟刷盘**。
   终值 100.4%（多出的 0.4% 是 NTFS 元数据/日志写）。**不是丢数据。**

`DirtyBytes=0` / `WriteCached=0` / `WbFlush=0` 与 `WriteBack=0`、`CacheSizeMB=0` 一致 ⇒
当前为**直写透传姿态**，符合 R3 默认安全配置。

### 打包：V11 离线安装包

```
setup\Build-OfflineInstallerBundle.ps1  →  rc=0，14.3 秒，[1/5]..[5/5] 全过
产物目录 : dist\RAMBlockCache_V11_0_Offline_Setup   （44 文件 / 2.84 MB）
产物 ZIP : dist\RAMBlockCache_V11_0_Offline_Setup.zip（1,227,275 B / a451e198…）
```

**打包必须先停 `RAMBlockCacheHost` + `rbc-bridge-daemon`**，否则 `[1/5]`/`[2/5]` 编译撞
`LNK1104`（exe 被占用）。停下来后界面会关闭，需重新双击 `RB-v11-start.cmd`。

**关键校验（打包最易出错处）**：

| 项 | 值 |
|---|---|
| `driver\RAMBlockCache.sys` | **206,560 B / `edd565b4…` / Valid** |
| 与 `dist` 一致 | **YES** |
| 是否误打未签名源码件（204,288 B） | **否** |

Bundle 内容：`bin\`（Host 373,248 / daemon 342,016 / ramboostctl 212,480 / rbfeatctl 160,768）、
`bin\shaders\`（8 个 .cso）、`bin\shaders_src\`（5 个 .hlsl）、`certs\`、`driver\`（sys+inf）、
`scripts\`（boot_guard / logon_disarm / offline_rollback）、`setup\`（Install/Uninstall/OneClick×2）、
`web\`（13 assets + index.html）、`SHA256SUMS.txt`（44 行，逐文件 SHA256）。

### ⚠️ 缺口：包内未带 redist

`setup\redist\` **为空** ⇒ 包内不含 `vc_redist.x64.exe` 与 `MicrosoftEdgeWebview2Setup.exe`。
本机已有 VC++ v14.51 / WebView2 v158 所以能跑，**目标机可能缺**。

补法：`-IncludeRedistributables` 会从微软官网下载（`:98-108`），但**当前网络 502 不稳**；
或手动把两个 exe 放入 `setup\redist\` 后重打（`:96-97` 会复制本地 redist）。

### 未做

- **未提交**（用户未说提交）
- 未补 redist
- 未测读路径（受系统缓存限制，需换方法）

---

## §0.23 两个 bug 的修复 + 重新打包放桌面（2026-12-05 02:17）

用户令「重新打包放桌面上」→「可以，把两个 bug 一起提交」。

### Bug 1（代码，`setup\Build-OfflineInstallerBundle.ps1:96`）：`-LiteralPath` 不支持通配符

原文：

```
if (Test-Path -LiteralPath $localRedist) {
    Copy-Item -LiteralPath "$localRedist\*" -Destination (Join-Path $OutBundle "setup\redist") -Recurse -Force
}
```

`-LiteralPath` 把 `*` 当**字面字符** ⇒ 去找名为 `*` 的文件 ⇒ 报
`找不到路径 "...\setup\redist\*"`。

**为什么一直没暴露**：之前 `setup\redist\` 目录不存在，`Test-Path` 直接跳过这行。
本次把 VC++/WebView2 放进去后（目录非空）才第一次踩到。

**修法**：改为枚举后逐个复制

```
Get-ChildItem -LiteralPath $localRedist -File -Force |
    Copy-Item -Destination (Join-Path $OutBundle "setup\redist") -Force
```

⇒ **教训**：`-LiteralPath` 永不配通配符；需要通配用 `-Path` 或 `Get-ChildItem`。
这个错误信息指向"路径不存在"，极易误判成目录被删。

### Bug 2（文档，HANDOVER §0.21/§0.22）：`D:\加速` 被 heredoc 吃成 `D://加速`

两处（`:1036` / `:1073`）。写 md 时在 bash heredoc 里写反斜杠，双反斜杠被处理成 `//`；
`str.replace()` 因此出现「`in` 为 True 但 `replace` 无效」的假象。

**修法**：用 `chr(92)` 拼接构造反斜杠，写完立即 `repr()` 回读校验。

### 重新打包结果（含 redist）

网络恢复，两个运行时下载成功并进包：

| 文件 | 大小 |
|---|---|
| `setup\redist\vc_redist.x64.exe` | 25,635,768 B |
| `setup\redist\MicrosoftEdgeWebview2Setup.exe` | 1,846,536 B |

```
rc=0 / 14.4 s
bundle : dist\RAMBlockCache_V11_0_Offline_Setup   46 文件 / 29.05 MB
zip    : dist\RAMBlockCache_V11_0_Offline_Setup.zip   28,365,067 B (27.1 MB)
```

**关键校验**：bundle 内 `driver\RAMBlockCache.sys` = 206,560 B / `edd565b4…` / **Valid**，
与 `dist` 一致，**不是** 204,288 B 未签名源码件。

### 桌面产物

| 路径 | 大小 |
|---|---|
| `C:\Users\陈\Desktop\RAMBlockCache_V11_0_Offline_Setup.zip` | 27.1 MB |
| `C:\Users\陈\Desktop\RAMBlockCache_V11_0_Offline_Setup\`（已解压） | 46 文件 / 29.05 MB |

解压版关键文件：`OneClick_Install.cmd` 1,481 B / `driver\RAMBlockCache.sys` 206,560 B /
`setup\redist\vc_redist.x64.exe` 25.6 MB / `SHA256SUMS.txt` 4,454 B。

### `setup/redist/` 已加入 .gitignore

27 MB 第三方二进制**不入库**（仓库膨胀且可随时重下）。
下次需要时：手动放入 `setup\redist\`，或打包脚本加 `-IncludeRedistributables` 自动下载。

### 现状

- 界面**仍是停的**（打包前停了 host/daemon）；要看得双击 `RB-v11-start.cmd`
- 驱动未变（`edd565b4` 运行中）

---

## §0.24 v11.0.300 覆盖 + 包内 4 处缺陷修复 + 端到端验证（2026-12-05 03:24）

用户令「覆盖」→「第 3 处那个错位先改过来，别影响别处」→「签名部署」→「现在重启，先别等」
→「现在打开界面看看」→「就这样收工，把这次验证结果整理成文档，带源码提交」。

**完整报告 = `deliverables/311-v11-0-300-overwrite-defect-fixes-and-e2e-verification-2026-12-05.md`**

### 覆盖：26 个（456 相同 / 2 个 .pyc 跳过）

| 类别 | 内容 |
|---|---|
| 版本号同长度替换（6） | `100`→`300`：Cargo.toml / version.h / package.json / README / INF / CMakeLists |
| **内核（4）** | **`cache_read.c` +34 行新路径**（4K 单子块快路径）/ `cache_internal.h` +208 / `cache.c` +35 / `rbpref.c` −1 |
| 前端（9） | `App.tsx` **+5,678** / `liquid-glass-v11.css` **+2,643** / Benefit +1,738 / Settings +1,079 / Status +1,034 / Diagnostics +830 / settings-features +581 / benefit-charts +395 / icons +25 |
| 宿主 / 脚本（7） | `main.cpp` +462 / dcomp −2 / check_signature +30 / qa_geom_gate +62 / qa_teeth +23 / sync_setup_hash +15 / payload 模板 |

### 🔴 包内 4 处编译缺陷（首次 `npm run build` 直接失败，8 个 TS 错误）

| # | 位置 | 问题 | 修复 | 依据 |
|---|---|---|---|---|
| 1 | `BenefitPage.tsx:5` | import 缺 `Button, Icons` | 补进 import | `@components/ui` 的 `export * from './icons'` / `'./controls'` |
| 2 | `SettingsPage.tsx:297/303/309` | `reset({...})` 缺 `form.` 前缀 | 3 处改 `form.reset` | 同文件 `:105` / `:150` 即用 `form.reset` |
| 3 | **`settings-features.tsx:167-179`** | **「快捷添加」块错放进 `L2Manager`**（它用 `entries` 和 3 参数 `call`，两者只在 `ExclManager`） | 整块移到 `ExclManager` | `ExclManager` 里**只有** `entries` 定义，无这段 → 是错位不是重复 |
| 4 | `icons.tsx:18` | `<svg>` 里 `aria-hidden="true"`(:9 新增) 与 `aria-hidden`(:18 旧) 重复 | 删 :18 | 保留作者新增写法 |

**第 3 处的验证**：相对包内 diff 仅 2 hunk（删 13 插 13）；文件行数 **312 = 312**（纯移动）；`L2Manager` 区间 0 处、`ExclManager:268` 1 处；`npm run build` rc=0。

⇒ 这 4 处**不是包原样**，是本次修复。后续包对比时若已含等价修复，不应视为回退。

### `cache_read.c` 新路径（唯一未闭合的验证缺口）

`/* [V11.0.300 OPT-4K] 单子块（4K/随机读）零循环超快路径 */` —— 加锁→lookup→ref+1→解锁→
loaded 位→seq 偶检→FENCE→memcpy→FENCE→**复核 seq**→统计→unref，每个失败出口都配 `chunk_unref`。

⚠️ **`tests/core/` 没有该路径的断言用例**（`bench_5g.c:163` 的 `i += 4096` 只是 benchmark 循环）。
⇒ `RUN_FAIL=0` 只证明**未破坏既有行为**，**不证明新路径正确**。

### 编译 / 回归 / 门禁

| 目标 | 结果 |
|---|---|
| driver | `8cd4b55e` / 204,800 B（未签名） |
| core | **68 编译 / RUN_FAIL=0**（281.7 s） |
| host | 373,760 B / `3102500c` |
| daemon | 342,528 B |
| ctl | ramboostctl 212,992 / rbfeatctl 160,768 |
| web | **rc=0** / 14 文件 / 1.51 MB（CSS 59,589→**61,778**） |
| **18 门禁** | **18/18 全绿** |

（中途 `check_repo.py` 因 `cache.obj` 早于 `cache_testhook.inc` 红过一次，重编 core 消除。）

### 签名部署

`8cd4b55e`(204,800 未签名) → **`06e54eb1` / 207,072 B / Valid**（dist = System32）；
三锚点全 MATCH；`DeploySeq` 66→**67**；`FilterArmed` 0→**1**；`Features\Flags=0`。

### 重启验证（5 项全过）

| # | 判据 | 实测 |
|---|---|---|
| 1 | 正常进桌面 | 启动 03:19:47 |
| 2 | 服务 Running | Start=0 BOOT_START / Driver Started=True |
| 3 | `FilterArmed=0` | 0；`DeploySeq=DeployAck=67`；`LastBootHealthy=1` |
| 4 | `System32=06e54eb1` | **06e54eb1… / 207,072 B / Valid** |
| 5 | `BootReachedUser=1` | **1** |

**关键**：驱动文件 `03:16:49` **早于**系统启动 `03:19:47` ⇒ 新映像确实被加载（上一轮 `edd565b4` 是“文件比启动新”，只是写到磁盘）。无 BugCheck / Kernel-Power。

### 界面与 API（数据可读）

daemon 20108 / host 20712(hwnd 132808) / 5199 LISTENING / WebView2 23 个。
`/api/health` **driverConnected=true**；`/api/stats` **mode=kernel-active** + `driverStats` 有值；
`/api/volumes` ok:true / 5 卷。

```
ReadReq=1 ReadHit=0 ReadBytes=8,192 ReadHitBytes=0
WriteReq=236 WriteBytes=1,455,104 DirtyBytes=0 WriteBackMode=0
```

### 遗留（3 条）

- **L-1** 4K 快路径未验证（回归无该断言；当前 `ReadReq=1` 无足够 IO 触发）
- **L-2** `/api/health` 版本号仍显 `11.0.0`（Cargo.toml 已改 11.0.300）。疑似 `main.rs` 硬编码。**未查证**
- **L-3** §2.3 那处「快捷添加」的语义归属是推理判断（`entries`/3 参数 `call` 是硬证据，但“该放哪个组件”属产品意图）

---

## §0.25 v11.0.301 L2_IO 覆盖 + 2 处包内缺陷修复（含 1 处蓝屏级）（2026-12-05 11:50）

**§1 / §2 / §4 中 311 期的待办与下一步已被本节取代，接手请以本节为准。**

用户令「覆盖」→「直接覆盖」（跳过逐项确认）。完整报告 =
`deliverables/312-v11-0-301-l2-io-overwrite-review-and-rbl2-p0-fix-2026-12-05.md`

### 覆盖结果：6 个实质变更（475 一致 / 0 新增 / 0 缺失）

| 文件 | 内容 |
|---|---|
| `src/driver/rbL2.c` +95 −13 | CRC32 → slicing-by-4；**新增 16 槽记录池**；`s_Stamp` 改原子自增 |
| `src/driver/rbio_worker.c` +27 −13 | 直读快路径**去掉 64KB 下限**（改 ≤32MB + `me<=DiskSize`）；出队改批量摘 ≤8 |
| `src/driver/rbio.c` +14 −5 | 命中路径 `RbFeatOnRead` 改为条件调用 |
| `src/scripts/buffer_write_baseline.txt` +4 −1 | Gate14 基线同步 |
| `src/core/cache.c` −2 | 删嵌套重复 `#ifdef` |
| `src/ui/web/.../icons.tsx` 0 | 仅 CRLF→LF；311 的 `aria-hidden` 修复未回退 |

### 修复的 2 处缺陷（均在 `rbL2.c`）

- **P0 蓝屏级**：`RbL2RecPut()` 尾部原本是 `RbL2RecPut(rec)` **自递归**。`RbL2RecGet` 在 16 槽全占时走 fallback 返回**池外指针**，该指针永远匹配不到槽 ⇒ 无限递归 ⇒ `0x7F`/`0x1A`。
  本包另放开 64KB 下限后 **4K 读每次进 L2 取槽**，QD>16 必耗尽 ⇒ 从罕见变必现。已改 `Rb2Free(rec)`。
- **P1 泄漏**：`RbL2RecPoolDrain()` 原**无任何调用点**，16×(24+64KB)≈**1 MB** 非分页池每次关闭/卸载漏一份；
  且原实现先 `Rb2Free` 后置 NULL（UAF 窗口）。已改原子摘指针 + 接入 `RbL2CloseIntEx`（在 `s_Ops` 排空、`s_Idx` 摘除之后）。

### 验证（未上机）

| 项 | 结果 |
|---|---|
| CRC slicing-by-4 vs `zlib.crc32` | **57 例 0 失配**（含 0–17 全边界、残字节 0~3、64KB、100003 B 随机） |
| `check_buffer_write_contract` | **PASS**（修复前后各一次） |
| `build.ps1 -Target driver` | **BUILD OK** / `8c0e1fbc…` / **204,800 B** / 未签名 / 栈帧预算过 |
| `build.ps1 -Target gates` | **ALL GATES PASS** |
| `rbL2.c` 编码 | 无 BOM / CRLF=0 / 1,365 行全 LF / 82,745 B |

`dist\RAMBlockCache.sys` **未动**，仍是运行中的已签名 `06e54eb1` / 207,072 B / Valid。

### 下一步（按优先级）

1. **判定 J-1**（唯一需产品决策项）：`rbio.c` 命中路径不再调 `RbFeatOnRead` ⇒ `RB2F_PREFETCH` 开启时全命中读不再喂预取器。
   thermal 有 `|| RB2F_THERMAL` 兜住不受影响。要保留原语义就把它改回无条件调用。
2. 要取运行时证据：签名（三锚点同步）→ `RB-v11-sign-deploy.cmd` 自提权（**一次 UAC**）→ **一次重启** → 验 5 项。
3. **J-2 不得当结论**：4K 读走 L2 时每次读 64 KB 记录（读放大 16×），净收益必须实测。

---

## §0.26 v11.0.302 覆盖：24 项安全/健壮性加固（2026-12-05 12:30）

**§1 与 §0.25 的「下一步」已被本节取代。** 完整报告 =
`deliverables/313-v11-0-302-overwrite-security-hardening-2026-12-05.md`

### 覆盖：24 个（455 一致 / 0 缺失）

| 分组 | 要点 |
|---|---|
| 部署/安装（7） | 证书按指纹去重 + 补 TrustedPublisher；manifest 拒 `..`/绝对路径；zip 解包前缀越界校验；计划任务删除 COM 兜底；**`Copy-DirWithRetry` 根治 `-LiteralPath` 通配符坑（报告 310 的 I-4）**；部署后校验 host/daemon 存在；5199 占用者清理 |
| daemon（1） | **`is_loopback_host_or_origin` = DNS rebinding 防护**；`nosniff`/`X-Frame-Options: DENY`/`no-referrer`；读写各 5 s 超时；新增 `/api/shutdown`、`/api/metrics` |
| 原生宿主（2） | CMake 加 `/GS /guard:cf /SDL /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA /GUARD:CF /CETCOMPAT`；WebView2 初始化失败两条 MessageBox |
| **内核（1）** | `cache_flush.c` **唯一改动**：`(int)eng->teardown_discard` → `eng->teardown_discard ? 1 : 0`，分支语义不变 |
| 门禁（4） | `assert (...) ` → `if not (...): sys.exit(1)`（**`python -O` 会剥离 assert ⇒ 门禁静默失效**）；另 3 个 `except: pass` → 打 `[WARN]` |
| 前端（7） | fetch 全加 `AbortSignal.timeout(8000)`；`Number.isFinite` 兜 NaN；`files!` → `files ?? []`；测试事件 `+=` 补 `-=` |

### 🔴 包名 302 ≠ 版本号

`version.h` = `10.4.1.300`、`Cargo.toml` / `package.json` = `11.0.300`、INF `DriverVer` = `10.4.1.300`。
**本包不含版本号升级**。`/api/health` 若显 `11.0.300` 是正确值，不是漏改。

### 排除的 3 个"新增"

包内 `gitattributes` / `gitignore` / `github/` —— 打包工具剥掉了前导点，内容与仓库点文件
（`.gitattributes` 226 B / `.gitignore` 5,447 B / `.github/workflows/ci.yml` 13,877 B）逐字节相同。
落地会在仓库根造 3 个无点垃圾文件，**已排除**。打包工具缺陷**未修**（不在本次范围）。

### 验证

| 项 | 结果 |
|---|---|
| `-Target all` | **`BUILD TARGET 'all' OK`**（8 目标全过） |
| `-Target gates` | **`ALL GATES PASS`**（跑两次） |
| 驱动（未签名） | `713118c1…` / 204,800 B |
| `dist\RAMBlockCache.sys` | 未动：`06e54eb1…` / 207,072 B / Valid |
| 编码契约 | `.ps1` BOM+全 CRLF；`.cmd` 无 BOM+全 CRLF+纯 ASCII —— 4 文件全符 |

### 观察项

- **O-1** `OneClick_Install.cmd` 提权分支去掉 `-ArgumentList '%*'` ⇒ 静默参数链断开（`findstr Silent` 在提权分支拿不到），实际路径由 SetupEngine 以管理员启动，少走该分支。
- **O-2** 安装器强杀 5199 端口占用者（仅排除 PID ≤ 4）。
- **O-3** `Origin: null` 放行（供 `file://` 页面；跨源无法伪造）。

### 下一步

1. **J-1 仍未定**（312 遗留）：`rbio.c` 命中路径不喂 `RbPrefStream`。本包未动 `rbio.c`，**维持现状**。
2. 签名 + 部署 + 一次重启 —— 见 §0.27。

---

## §0.27 签名部署 + setup 打包已完成 —— **待重启**（2026-12-05 12:35）

**当前姿态：已武装，等一次重启。** 报告细则 = `deliverables/313-...md` §8。

### 签名

| 项 | 值 |
|---|---|
| 送签源 | `713118c1a9cbb8da…` / 204,800 B |
| **签名后（当前 dist / System32 / 三锚点）** | **`ed55cbd5fd7be3df…` / 207,072 B** |
| Authenticode | `Successfully verified` / `Issued to: RAMBoostFS Root` / 0 errors |
| 证书 | 指纹 `DF1A0ADA…`，HasPrivateKey=True，NotAfter=2126-10-10 |

**五值一致**（同一时刻读）：dist = sidecar = `deploy.ps1:42` = `verify_deploy_signature.ps1:27` = `System32\drivers`。

### 部署后状态

`Start=0`(BOOT_START) / `Group=System Bus Extender` / `UpperFilters=volsnap,RAMBlockCache` /
`FilterArmed=1` / **`DeploySeq=68`**（67+1） / `DeployAck=0` / `BootFailCount=0` /
`LastBootHealthy=0` / `BootReachedUser=0` / `TestSigned=1` / `BlockSize=4096` /
`CachePagingIo=0` / `WriteBack=0` / **`Features\Flags=0`**。

> ⚠ **`Features\Flags` 的正确路径是 `...\Services\RAMBlockCache\Features`，不在 `Parameters` 下。**
> 我第一次查 `Parameters\Features` 得 `Test-Path=False`，差点按「键不存在」记录——**是我路径写错**。
> `deploy.ps1:73` 用 `"$svcReg\Features"`，驱动 `Rb2Query()` 以 `RB2_SVC` 为基路径，两侧同源。
> 另外 `Rb2GetDW()` 先 `*Out = Def` 再查询，键缺失也等价 0。

### setup 离线包

- 目录 `dist\RAMBlockCache_V11_0_Offline_Setup`（**46 文件**，含 `setup\redist` 2 个）
- ZIP `dist\RAMBlockCache_V11_0_Offline_Setup.zip` = **28,373,035 B**
- **桌面副本** `C:\Users\陈\Desktop\RAMBlockCache_V11_0_Offline_Setup.zip`，sha256 `ddcdae70c2849169…`（与 dist 一致）
- payload 驱动 = `ed55cbd5…` / 207,072 B —— **与已部署件逐字节相同**
- redist：`vc_redist.x64.exe` 25,635,768 B + `MicrosoftEdgeWebview2Setup.exe` 1,846,536 B

### 下一步（唯一动作）

**重启一次**，然后验 5 项：

1. `DeployAck` 是否追平 `DeploySeq=68`（`Seq==Ack` ⇒ 宽限期结束）
2. `BootReachedUser=1`（`boot_guard.ps1:59` 健康路径票据）
3. 无 BugCheck（`Get-WinEvent` 查 1001 / 0x7F / 0x7B）
4. `FilterArmed` 被 `logon_disarm` 清零（=0）
5. `LastBootHealthy=1` + 驱动文件 mtime **早于**系统启动时间（⇒ 新映像已加载，而非仅写到磁盘）

**重启前不要再跑 deploy**（R8：一次部署只重启一次）。

---

## §0.28 覆盖包回退事故 + 比对工具入库（2026-12-05 13:30）

### 事故

用户投喂 `RAMBlockCache_V11_0_302_Complete_Overwrite (1).zip`（2,219,897 B），
**它是在本日全部修复完成之后、用旧快照打的包**。逐文件比对结果：14 个 MODIFIED 中
**只有 5 个是真正新增**，另外 9 个全是回退：

| 回退项 | 包内值 | 仓库实际 | 若照抄的后果 |
|---|---|---|---|
| `deploy.ps1` / `verify_deploy_signature.ps1` | 锚点 `06e54eb1` | **`ed55cbd5`** | `check_signature` 红；部署 fail-closed |
| `AGENTS.md` | 312 / 313 | 313 / 314 | Gate22 红 |
| `HANDOVER-CURRENT.md` | 81,487 B | 87,262 B | 丢 §0.25–§0.27 |
| `setup/Install-RAMBlockCache.ps1` | 26,608 B | 27,494 B | `Get-FileHash` 崩溃复活 |
| `setup/OneClick_Install.cmd` | 1,500 B | 2,080 B | PSModulePath 污染复活 |
| `setup/Build-OfflineInstallerBundle.ps1` | 7,472 B | 8,520 B | 安装说明不再入包 |
| `src/scripts/build_setup.ps1` | 22,270 B | 23,130 B | 委托链 `Split-Path` 空值复活 |
| `README.md` | 旧锚点 | `ed55cbd5` | 文档与实体不符 |

`NEW` 三项照旧是打包伪影（`gitattributes` / `gitignore` / `github/`，前导点被剥离）。

**处置**：只采 `src/host-native/` 5 个文件（真正新增），其余 9 个保留仓库版本。
编译 `cf92934b…` / 375,296 B（原 374,272）；`ALL GATES PASS`，锚点仍 `ed55cbd5`。

### 采到的 5 个文件是什么（UI 健壮性）

- `DCompCompositor::SetSuspended(bool)` —— 最小化时把 DComp 根视觉置 null + Commit，释放 GPU 资源
- `WM_MOVE` / 移动结束 → `WebViewHost::NotifyMoved()` → `NotifyParentWindowPositionChanged()`
  ⇒ 修「拖窗口时 WebView2 内容脱节」
- `WM_ACTIVATE` 失焦 → `ReleaseCapture()` ⇒ 修「拖拽后鼠标被吸住」
- 最小化 → `WS_EX_TRANSPARENT` + 隐藏 WebView；`IsIconic` → `HTTRANSPARENT`
- 窗口样式补 `WS_SYSMENU` ⇒ 修「无边框窗口 Alt+F4 / 系统菜单关不掉」

### 新增防线（这是本次最重要的产出）

1. **`tools/overwrite_pkg_diff.py`** —— 覆盖包比对 + 回退自动检测，只读。
   - `python tools/overwrite_pkg_diff.py --zip <包>` 或 `--stage <已解压目录>`
   - **退出码 1 = 检出回退信号 ⇒ 禁止整体 `unzip -o`**
   - 四类哨兵：锚点不符 / 编号倒退 / HANDOVER 缩水 / `[FIX 日期]` 标记缺失
   - 自动把无点伪影单列，不混进「真正新增」
   - **反向验证**：拿本次回退包跑，8 条信号全部命中，`TOOL_EXIT=1`
2. **`AGENTS.md` §8「覆盖包纪律」** —— 强制动作、四类信号表、打包伪影、覆盖后三件事、本案案例。
   §0 开机动作加了指向 §8 的告示。
3. 约定：**以后每处修复都在注释里留 `[FIX YYYY-MM-DD]`** —— 这是让哨兵 4 生效的前提。

### 本轮另外两个交付物

- `deliverables/RB-swap-host.cmd` —— 一次 UAC 完成「停 Host → 备份 `.old` → 换新 exe →
  打两处哈希 → 启动」，用于**不重装、不重启**地验证 Host 改动。
- `setup/安装说明.txt` 已在包内双份（根 + `setup\`），纯文本中文名、UTF-8 BOM + CRLF。

### 当前系统状态（截至 13:30）

| 项 | 值 |
|---|---|
| 驱动 | `ed55cbd5…` / 207,072 B / Valid（`System32` 与 dist 同哈希） |
| daemon | PID 26832 运行中，`/api/health` `driverConnected=true`、`mode=kernel-active` |
| 安装目录 Host | **仍是旧的** `88F13A60…` / 374,272 B（尚未跑 `RB-swap-host.cmd`） |
| `/api/volumes` | **0 卷** —— 安装器把 `HasConfiguredVolumes` 置 0，需在界面重配加速卷 |
| `FilterArmed` / `DeploySeq` | 不存在（安装器重置为基线，见 §0.27 后续待查项） |

### 待办（按优先级）

1. 跑 `deliverables\RB-swap-host.cmd` 看 Host 四处修复效果（不动驱动/daemon）。
2. 重打包 setup（把新 Host 375,296 B 带进包）；打包前必须先重算清单。
3. 在界面里重新配置加速卷（否则一直 0 卷）。
4. **待查**：安装后 `Parameters` 只剩 4 个基线值，原 50+ 配置消失 —— 责任方未定位
   （安装器零 `Remove-ItemProperty`、驱动无删键调用、日志无卸载步骤）。
5. **待判定**：`FilterArmed` 路径分裂 —— `deploy.ps1` 写 `Parameters\FilterArmed`，
   `boot_guard.ps1:68` 写服务键根 `$svc\FilterArmed`，驱动读 `Parameters\`。
6. **L-2 已确认**：`/api/health` 的 `version` 硬编码 `11.0.0`，应改 `env!("CARGO_PKG_VERSION")`。
7. **J-1 仍未定**（312 遗留）：`rbio.c` 命中路径不喂 `RbPrefStream`。

---

## §0.29 BootGuard disarm 缺陷：根因 + 修复 + **真机验证通过**（2026-12-05 14:05）

### 缺陷（真机事故，非理论）

13:51 重启后：驱动 `ed55cbd5` 已加载，但 **`UpperFilters` 被摘成只剩 `volsnap`**，
`ReadReq=0` / `EffectiveCacheMB=0` → 缓存完全不工作，且用户侧无任何报错。

### 根因：安装器只写孤立基线值，两个判定方同时落空

`Install-RAMBlockCache.ps1` 的 `Initialize-BootGuardSafeBaseline` 原只写
`HasConfiguredVolumes=0` / `BootFailCount=0` / `BootGuardVersion=11`，
把 `FilterArmed` / `DeploySeq` / `DeployAck` 留成「键缺失 = 0」。

| 判定方 | 需要的条件 | seq/ack 缺失时 | 后果 |
|---|---|---|---|
| `boot_guard.ps1`「未武装」分支 | `seq > 0 && seq == ack` 才算健康已确认 | 判为**真半装 B-2** | **摘 `UpperFilters`** + `FilterArmed=0` |
| `rbdriver.c` `RbBootFailLoad` | `depSeq != 0 && depSeq != depAck` 才宽限 | 不进 grace，且无 `healthy`/`ticket` 票 | 落 `else` → **`BootFailCount += 1`** |

`BootFailCount=1` 又让 guard 拒绝置 `BootReachedUser` 票 ⇒ **自我维持的失败循环**
（每次引导 +1，三次进 SafeMode + self-disable）。

### 修复

安装器基线改成与 `deploy.ps1` 同型的**自洽武装态**：
`FilterArmed=1` / `DeploySeq=(上次+1)` / `DeployAck=0`（一次宽限）/
`BootFailCount=0` / `LastBootHealthy=0` / `BootReachedUser=0`。

### 真机验证（`RB-recover-cache.cmd` → deploy.ps1 → 重启 13:59:45）

deploy 写的是同一套值，故这次恢复即为对该修复的验证。重启后六项判据：

| 判据 | 实测 | 结论 |
|---|---|---|
| `UpperFilters` | **`volsnap,RAMBlockCache`** | ✔ 没被摘 |
| `BootFailCount` | **0** | ✔ 没 +1 |
| `BootReachedUser` | **1** | ✔ 票写上了 |
| `LastBootHealthy` | **1** | ✔ |
| `DeploySeq` / `DeployAck` | **2 / 2** | ✔ 收敛到健康态 |
| `SafeMode` / `Enabled` | 0 / 1 | ✔ |

驱动 mtime `12:31:28` < 启动 `13:59:45`，哈希 `ed55cbd5` ⇒ 新映像已加载。
**⇒ 该缺陷的修复方向已验证成立。**

### 但缓存仍未工作：**引擎未初始化**（与上者独立的第二个缺陷）

```
EngineBlockSize = 0   ← 0 ⟺ eng == NULL，引擎根本没建
EffectiveCacheMB = 0 / ChunkCount = 0 / ReadReq = WriteReq = 0
/api/volumes = 0 卷
```

原因：建引擎要读 `CacheSizeMB` / `AutoMemory` / `MemReserveMB` / `AutoUsePct`，
而安装器重置后 `Parameters` 只剩 4 个基线值 ⇒ 引擎大小算成 0 ⇒ 不建引擎。
（13:06 时 `EffectiveCacheMB=39365`，因为当时配置还在。）

**这是「安装后不工作」的真正主因，比 BootGuard 更根本。本轮未修**（用户选择直接打包）。

### 处置选择：不补默认配置，改为强制手动配置

安装说明新增**「五、安装后的首次配置（必做）」**（后续章节顺延至十一）：
四步 = 打开界面 → 设置缓存大小（引擎初始化开关）→ 勾选加速卷 → 按
`EngineBlockSize != 0` / `ChunkCount > 0` / `ReadReq·ReadHit` 增长 三条判据确认。
并写明「这不是故障，是还没配置」。

### 包（本次重打）

`28,387,856 B` / `28383ce898bae55a46e01f22dd10c675…`，桌面副本已同步。
`SHA256SUMS.txt` **47 项 0 mismatch**；驱动 `ed55cbd5`；Host `3e4e551c` / 375,808 B。

### 新增工具

`deliverables/RB-recover-cache.cmd` —— 一次 UAC：打印前后 `UpperFilters` 与六项基线 →
跑 `deploy.ps1`（哈希+签名闸 fail-closed）→ 提示必须重启。
下次再遇 `UpperFilters` 被摘，用它恢复。

### 待办（更新）

1. **本机仍未配卷** —— 界面里设缓存大小 + 勾卷，否则 `EngineBlockSize` 恒 0。
2. **待查（仍未定位）**：`Parameters` 原有 50+ 配置在安装后消失，安装器零
   `Remove-ItemProperty`、驱动无删键调用、日志无卸载步骤。
3. **可选**：安装器补默认配置（`AutoMemory=1` / `AutoUsePct=80` / `BlockSize=4096`），
   把「装完要手动配」变成「装完即用」。
4. **FilterArmed 路径分裂**：`deploy.ps1` 写 `Parameters\FilterArmed`，
   `boot_guard.ps1:68` 写服务键根 `$svc\FilterArmed`，驱动读 `Parameters\`。
5. **L-2 已确认**：`/api/health` `version` 硬编码 `11.0.0` → 应改 `env!("CARGO_PKG_VERSION")`。
6. **J-1 仍未定**（312 遗留）：`rbio.c` 命中路径不喂 `RbPrefStream`。

---

## §0.30 全功能测试 + 速度测试：**读缓存零参与**（2026-12-05 14:20）

完整问题报告 = `deliverables/314-read-cache-bypass-2026-12-05.md`

### 结论（一句话）

用户态功能全通；但 **RAMBlockCache 的读缓存对实际 IO 零参与**，
测到的 13.18× 加速**全部来自 Windows 页缓存**，与本产品无关。
⇒ 当前版本**不具备读加速能力**，不能作为加速器交付。

### 速度测试（200 MB @ `D:\下载\…RealVisXL_V4.0.safetensors` 偏移 1000 MB）

| 轮次 | 耗时 | 吞吐 | 驱动统计增量 |
|---|---|---|---|
| 冷读 | 0.419 s | 477 MB/s | `dReadReq=0 dReadBytes=0 dReadHit=0 dChunk=0` |
| 重读同段 | 0.032 s | **6,288 MB/s** | **全部 0** |

4 KB × 4,000 次冷读两遍同样 `ReadReq=0` ⇒ 不是「大读直通」，是小读也不进缓存。

### 反证：读路径曾经工作

| 时点 | 统计 |
|---|---|
| 13:06 安装后首次健康检查 | `ReadReq=3 / ReadHit=2 / ReadHitBytes=16384` |
| 14:16 本次重启后静态 | `ReadReq=1 / ChunkCount=1` |

⇒ 读路径**通**，只是业务 IO 进不去 ⇒ 某条准入闸把绝大多数读拦掉。

### 已排除（6 项，均有代码或实测依据）

`CacheSizeMB=8192`+`EngineBlockSize=4096`（引擎已建）/ `ReadCacheEnabled=1` /
`MaxCacheIoKB` 默认 65536 KB=64 MB（`rb_common.h:68`，IRP 4 MB 远小于门值）/
D `Attached=1 Bound=1`（PnP 挂载，`ResumeLetters=D`+巡检）/
服务 Running+`mode=kernel-active` / 上一轮「手动 attach 不建 Stream」已绕开。

### 三个候选根因（需内核证据）

- **C-1** `rbio.c:425-433` 旁路条件之一为真。`ext->Stream` / `ext->GeometryValid`
  **无法从用户态读取**；`rbattach.c:911` 记录过「首次几何实测跑在卷 ready 之前 ⇒ FALSE」。
  注意 `GeometryRebuildCount=0` **不能**据此判 GeometryValid 为假（首次实测不计数）。
- **C-2** `RbFeatAdmit()` 进程准入（`rbio.c:478` 有 System 进程重判的病史）。
- **C-3** 读 IRP 未到达过滤设备（`InstanceCount=8` 是驱动内部状态，≠ Filter DO 在栈上）。

### P1：`SET_CONFIG` 对缺失字段不保留现值

只传 5 字段（`Enabled/WriteBack/CacheSizeMB/BlockSize/TinyLFU`）后，
`ReadCacheEnabled` 与 `WriteCacheEnabled` **被重置为 0**，`rbio.c:437` 立即让读全透传。
前端传完整 `RbConfig` 故 UI 不踩；**脚本/第三方必踩**。
建议驱动对缺失字段保留现值，或协议层把两字段设为必填在缺失时报错。

### 下一步（推荐 A+D 合并一次部署）

把 `RbNoteBypass` 的 `RB_BYPASS_*` 原因码导出（`/rb/logs` 或 `GET_STATS` 保留字段），
同时给 `RbDispatchPassthrough` 的 `IRP_MJ_READ` 加一次性对照计数 →
重编 → 重签 → 部署 → 重启一次，即可一次性回答「读走到哪一步」。

### 未验证（R7）

- 测速**未绕过 OS 页缓存**（无 `FILE_FLAG_NO_BUFFERING`，需管理员+512 对齐）
  ⇒ **6,288 MB/s 与 13.18× 不得作为产品性能数字**。
- 未测 `WriteBack=1`（R9 杀软在场不开回写）、未测 L2/预取/热区/4K 随机（依赖读路径先通）。

---

## §0.31 303 包处置 + **L-2 闭合**（2026-12-05 15:00）

### 303 包是第一个干净覆盖包

`RAMBlockCache_V11_0_303_Complete_Overwrite.zip`，`tools/overwrite_pkg_diff.py` → **`TOOL_EXIT=0`，零回退信号**。
4 个 MODIFIED 中 **3 个真改 + 1 个假改**：

| 文件 | Δ | 判定 |
|---|---|---|
| `src/bridge-daemon/src/main.rs` | +9 −2 | 采：**L-2 修复**（`version` 两处 11.0.0→11.0.300）+ `GET_CONFIG` raw 回包填充 |
| `setup/Install-RAMBlockCache.ps1` | +112 −2 | 采：驱动注册改为专用引擎优先 |
| `setup/Build-OfflineInstallerBundle.ps1` | +7 | 采：拷贝 `ramboostsetup.exe` 到 `driver\` |
| `setup/安装说明.txt` | 13,992→13,672 B | **不采**：内容逐字相同，仅包内 LF / 仓库 CRLF（320 行各差 1 字节） |

> 说明文件的大小差异**只可能是换行符**：`norm()` 去 BOM + CRLF→LF 后逐字节相等。
> 这类「假 MODIFIED」以后按同样方法判：先归一化换行再比。

### L-2 **已闭合**（真机验证）

`deliverables/RB-swap-daemon.cmd`（一次 UAC，6 步，只换 daemon 不改驱动）执行结果：

```
installed sha = 0AE17D7CAAE110DAAAE7F1CC3669529799EB9C274553219295685A763EDF994C
expected  sha = 0AE17D7CAAE110DAAAE7F1CC3669529799EB9C274553219295685A763EDF994C
health.version  = 11.0.300
stats.version   = 11.0.300
driverConnected = True
ok              = True
L2_VERDICT      = PASS
```

两处独立格式串都是 `11.0.300` ⇒ **311 遗留 L-2 关闭**。旧 daemon 备份在
`rbc-bridge-daemon.exe.old-20261205`（`341CE1D3…`），可回滚。

### 驱动注册方式的两套策略（**不要混用**）

`Install-RAMBlockCache.ps1` 新增分支：`$isPnpInf` → `pnputil`，否则 `ramboostsetup.exe /S`，
再回落 `sc.exe create ... start= demand`。本仓 INF 是 **metadata-only**（文件头明确写「纯参考文档，
不可用于安装，已移除全部可安装段」），故 `$isPnpInf = $false`，走引擎路径。

| 路径 | 启动类型 | 依据 |
|---|---|---|
| 离线包 / Setup.exe | **DEMAND_START** | INF 注释明写「注册 DEMAND_START 服务」 |
| `deploy.ps1` | **BOOT_START** | 现有签名部署链 |

⇒ 用 `deploy.ps1` 装完再跑离线包（或反之）会改写服务启动类型。**两者择一，不要混用。**

### 读缓存问题（314）**仍未解决**

303 包**没有**改动 `rbio.c` / `rbio_worker.c` / `cache_read.c`，读缓存零参与的现象与 §0.30 完全一致。
`deliverables/314-read-cache-bypass-2026-12-05.md` 保持开放。

### 新增工具

`deliverables/RB-swap-daemon.cmd` —— 一次 UAC：停 Host→停 daemon→备份→覆盖→**回读哈希不一致自动回滚**
→启动→查 health/stats 双版本→打印 `L2_VERDICT`。界面用 `explorer.exe` 降权启动（与 `HKLM\Run` 权限一致）。

### 待办

1. **重打包 setup**（带 303 的三处改动）。
2. **提交** 303 的三个文件 + `RB-swap-daemon.cmd` + `.gitignore`。
3. **读缓存零参与**（314）：下一步推荐「导出 `RB_BYPASS_*` 原因码 + 透传读计数」，一次部署定论。
4. 安装器的驱动注册改动**尚未真机验证**（风险等级高于 UI 改动）。
5. `FilterArmed` 路径分裂（`deploy.ps1` 写 `Parameters\`，`boot_guard.ps1:68` 写服务键根）。
6. `Parameters` 在安装后被重置为 4 个基线值，责任方仍未定位。
7. **J-1 仍未定**（312 遗留）：`rbio.c` 命中路径不喂 `RbPrefStream`。

---

## §0.32 **内核崩溃事故**：`CachePagingIo=1` 必现 0xA（2026-12-05 15:28）

完整分析与 dump 取证 = `deliverables/315-paging-io-bsod-2026-12-05.md`
（**该文件 §10 起是「剩余问题总清单」—— 全部 P0/P1/P2 未闭环项 + §11 风险登记 + §12 收口顺序，
查"现在还有什么问题"读那一个文件即可**）

### 事故

15:24 测试者把 `CachePagingIo` 0→1（`SET_CONFIG` 精确只改该字段），15:26 读 200 MB → **蓝屏**。
15:28:12 重启，用户已改回 0。

**dump 解析（`DUMP_HEADER64`）**：

```
BugCheckCode = 0x0A (IRQL_NOT_LESS_OR_EQUAL)
P1 = 0xFFFFAB0D00000000   <- 内核 paged 区域，低 32 位全 0（截断指纹）
P2 = 2                    <- DISPATCH_LEVEL
P3 = 0                    <- 读
P4 = 0xFFFFF8057194567D   <- FAULTING_MODULE nt 基址 0xFFFFF80571700000，偏移 0x24567D
```

dump 文件：`C:\Windows\Minidump\120526-32906-01.dmp` 6,464,220 B / `3D0FF4F5…`；
另有 `MEMORY.DMP` 3,084,477,619 B（**未分析**）。

### 结论：读缓存这条路在架构上是断的

| 配置 | 结果 |
|---|---|
| `CachePagingIo=0`（默认/当前） | 普通文件读全是分页 IO ⇒ **全部透传 ⇒ 读缓存不存在** |
| `CachePagingIo=1` | **2 分钟内必崩**（IRQL 2 读 paged 地址） |

`rbio.c:446` 的注释早已写明「**根因未定位**，先移出爆炸半径」——本次是可复现的暴露，不是偶发。

### 候选根因（并列，未排他，未定位到函数/行）

- **H1 paged-at-DISPATCH**：`rbattach.c:65` 的 `POOL_FLAG_PAGED` 注册表字符串副本（`ResumeLetters` 等）
  在 DISPATCH 级被触及。驱动其余 pool 全为 `POOL_FLAG_NON_PAGED`。
- **H2 指针 32 位截断**：P1 低 32 位全 0 是截断的典型指纹。
- 崩溃指令在 ntoskrnl（`FAULTING_MODULE=nt`）⇒ 是**调用方传错参数**，不是系统自身缺陷。

### 证据缺口（为何没出栈）

`STACK_TEXT` 空 + 无 ntoskrnl 符号（`IMAGE_NAME: ntoskrnl.wrong.symbols.exe`）。
我们的 PDB（`src\driver\x64\Release\RAMBlockCache.pdb` 1,167,360 B）可用但栈里无可解析帧。
**补齐路径**：分析 3 GB `MEMORY.DMP`（需联网符号）/ 在 `:451` 后记录 IRQL / Debug 构建加断言。

### 态度

**本次未改一行代码**（用户要求「只分析」）。上一轮"开启 `CachePagingIo` 验证读缓存"是危险操作，
在主力机上直接开启未验证的内核路径属判断错误 —— 后续任何复现必须在可回滚环境进行。

### 待办（更新）

1. **读缓存**：在修掉 paged-at-DISPATCH 之前**不可开启**，产品不具备读加速能力。
2. 分析 `MEMORY.DMP` 补齐栈（需联网符号服务器）。
3. 安装器 `reboot` 后 `CachePagingIo` 必须保持 0（默认已是）。
4. 客户机签名策略（`TestSigned=1` + 家庭版 + Secure Boot）仍是下一个坎。
5. `Parameters` 安装后被重置为基线值，责任方未定位。
6. `FilterArmed` 路径分裂（`deploy.ps1` 写 `Parameters\`，`boot_guard.ps1:68` 写服务键根）。

---

## §0.33 304 覆盖：修了 0xA 的 H1 侧，但 H2 未动（2026-12-05 16:05）

**逐条详解（8 处改动 / 16 个问题 / 未解决清单）= `deliverables/316-304-review-full-issues-2026-12-05.md`**

### 采了什么

`TOOL_EXIT=0`，8 个 MODIFIED → **7 采 + 1 不采**（`安装说明.txt` 归一化后逐字节相同，仅 LF/CRLF）。

驱动编译：**205,312 B / `9fcb4bb9…`（未签名）**，旧件 207,072 / `ed55cbd5`。
栈帧预算 OK；`ALL GATES PASS`（新件未进 dist，锚点仍 `ed55cbd5` 属正常）。

### 304 修好的

| 项 | 内容 |
|---|---|
| **H1（PAGED at DISPATCH）** | 驱动内 3 处 `POOL_FLAG_PAGED` → `NON_PAGED`（`rbattach.c:65`、`rbdriver.c:126/140`）⇒ **PAGED 分配降为 0** |
| IRQL 守卫 | `rbio.c`：分页 IO 高 IRQL 跳过 `RbFeatAdmit`；内联快路径对分页 IO 要求恰好 PASSIVE；`rbpref.c:181` 加 PASSIVE 早退 |
| MDL 加固 | `RbGetSysAddr` 修"先解引用后判空"的顺序错 + `MdlMappingNoExecute` |
| 安装器默认配置 | 写 `Enabled/ReadCacheEnabled/WriteCacheEnabled=1`、`AutoMemory=1`、`CacheSizeMB=2048`（仅缺失时写） |
| 自签名检测 | `$isSelfSigned = Subject == Issuer` ⇒ 自签名也要求 testsigning（**P0-2 的修复**） |
| 清 driver 残留 | 复制前 `Remove-Item *.inf/*.sys/*.cat`（**P0-1 的二重保险**） |
| 任务自愈 | 计划任务加 5 分钟 TimeTrigger + `IgnoreNew` + `ExecutionTimeLimit=PT0S` |

### 304 没修的（关键）

| 项 | 说明 |
|---|---|
| **`CachePagingIo` 全透传闸** | `rbio.c:452` **一字未改** ⇒ 默认配置下读缓存**依然不存在** |
| **H2（指针 32 位截断）** | **完全未动** ⇒ 即使 H1 修好，开 `CachePagingIo=1` **仍可能崩** |
| **`initMb` 改动无效** | `RB_DEFAULT_CACHE_MB=0`（`src/ctl/rb_proto.h:96`），两分支都是 0，与改前完全等价 |
| `SET_CONFIG` 不保留缺失字段 | 未修（脚本调用仍会静默关功能） |
| `FilterArmed` 路径分裂 | 未修 |
| `AutoMemory` vs `CacheSizeMB` 优先级 | 未定义（两者同时设时行为不明） |

### 本轮未做

**未签名、未部署、未重启、未开 `CachePagingIo`** —— 内核改动按 R2 必须签名才能部署。

### 下一步

1. **签名 + 部署 304 驱动，但不开 `CachePagingIo`** —— 先证 304 本身不引入新问题。
2. 开 1 之前**必须先排除 H2**（否则重复 15:26 事故）。
3. 修 `SET_CONFIG` 保留现值（成本最低、收益最高）。

---

## §0.34 306 覆盖：上游逐项回应了 316 的 U-1..U-9（2026-12-05 16:50）

上游报告 = `deliverables/317-full-root-cause-closure-2026-12-05.md`（**包里自带，已采**）

### 采了什么

`TOOL_EXIT=0`，11 MODIFIED + **1 NEW**。采 9 文件：
`cache_internal.h` / `rbio.c` / `rbattach.c` / `rbconfig.c` / `rbfeat.c` / `rbquiesce.c` /
`bridge-daemon/src/main.rs` / `Install-RAMBlockCache.ps1` / `AGENTS.md`（仅编号同步）+ 317 文档。
不采 `安装说明.txt`（归一化后逐字节相同）。**不采包里的 HANDOVER**（会丢 §0.33）。

编译：驱动 **205,312 B / `086a1ce2…`**（未签名）；daemon BUILD OK。

### 306 最有价值的一处：`ERESOURCE` 补临界区

`cache_internal.h` 把**所有** `RB_M_*` / `RB_RW_*` 宏包进
`KeEnterCriticalRegion()` / `KeLeaveCriticalRegion()`：

```c
static FORCEINLINE VOID rb_k_m_lock(ERESOURCE *m) { KeEnterCriticalRegion(); (void)ExAcquireResourceExclusiveLite(m, TRUE); }
static FORCEINLINE VOID rb_k_m_unlock(ERESOURCE *m) { ExReleaseResourceLite(m); KeLeaveCriticalRegion(); }
```

**这是真根因**：`ERESOURCE` 不在 critical region 内获取时，线程可在持锁期间被挂起
（换出分页内存）⇒ 在 DISPATCH 级访问分页内存 ⇒ 0xA。**比"把 PAGED 改成 NON_PAGED"更深**。
（304 改的是池类型，306 改的是持锁纪律，两者互补。）

### 306 的其余修复（对上 316 的编号）

| 316 编号 | 306 的修法 |
|---|---|
| U-1 | **新增 `CachePagingIo=2`**：`0`=全透传 / `1`=全分页 / **`2`=仅 PASSIVE 分页进缓存**。这正是 316 §3.1 说的"缺第三档" |
| U-2 (H2) | 上游称全仓检索 `(ULONG)/(LONG)/(DWORD)` 强转**未发现**指针截断 |
| U-3/U-6 | 删掉无效的 `RB_DEFAULT_CACHE_MB` 回落，改显式 `2048ull << 20`；写明 `AutoMemory` vs `CacheSizeMB` 优先级契约 |
| U-4 | daemon `encode_config_payload` 先 `GET_CONFIG` 预填充现值（修 `SET_CONFIG` 清字段） |
| U-7 | 核实直读准入只在 miss 路径，仍走 `RbFeatOnMiss` + 回填，不旁路缓存 |
| U-8 (J-1) | 内联命中出口在 `RB2F_PREFETCH | RB2F_THERMAL` 时调 `RbFeatOnRead` |
| U-9 | 安装器清理残留改为捕获锁文件异常即中止 + `.inf`/`.sys` 双向 SHA-256 |
| V-6/X-4 | 端口独占即单实例；新增 `daemon.log` 持久化（修"零字节日志盲区"） |

### 我们独立核实的结论（不盲信）

| 项 | 核实结果 |
|---|---|
| **316 的 P2-2（`FilterArmed` 路径分裂）** | **❌ 我们错了**。`boot_guard.ps1:9` 定义 `$svc = '...\Services\RAMBlockCache\Parameters'`，**本来就含 Parameters**。我当时凭变量名推断，没读定义。**316 已就地更正并标注误判** |
| **H2（指针 32 位截断）** | 接受"未发现强转截断"，但**保留疑点**：`P1=0xFFFFAB0D00000000` 低 32 位全 0 仍无解释。分页池分配按 4 KB 对齐，不会 4 GB 对齐。§见下 |

### 仍未解决（明确）

| # | 问题 | 状态 |
|---|---|---|
| N-1 | **`CachePagingIo` 默认仍是 0** | 安装器**没有**把默认设成 2 ⇒ **装完读缓存依然不存在**。第三档存在但未启用 |
| N-2 | 开 `CachePagingIo=2` 是否真不崩 | **未验证**。ERESOURCE 修复是正确方向，但没有真机证据 |
| N-3 | `P1` 的 4 GB 对齐仍未解释 | 保留 H2 疑点，不宣称"根因已完全闭合" |
| N-4 | 全部修复未经真机验证 | 驱动未签名、未部署、未重启 |
| N-5 | 客户机 INF + 签名策略 | 仍未在客户机复验（P0-1/P0-2） |

### 下一步

1. **签名 + 部署 306 驱动，仍先把 `CachePagingIo` 留 0** —— 证 306 本身稳定。
2. 稳定后再**单点设 `CachePagingIo=2`**（不是 1）复验 —— 这是风险最低的功能验证路径。
3. 若 2 仍崩，则 H2 疑点升级为主攻方向。

---

## §0.35 318：全问题清单 + 一次性解决路径（2026-12-05 17:30）

**`deliverables/318-all-issues-and-closure-plan-2026-12-05.md`**
（用户称"317 文档"，但 317 已被上游 `317-full-root-cause-closure` 占用，故记 318）

### 核心结论（回答"修了为什么还没用"）

**306 修的是"开读缓存会崩"的根因，不是"打开读缓存"。**

读缓存三条件：① 驱动+卷+Stream ✔ ② 引擎 ✔（`EngineBlockSize=4096`）
③ **`CachePagingIo` 允许分页 IO 进缓存 → 仍是 0 ❌**。

普通文件读全是 `IRP_PAGING_IO`，`=0` 时 `rbio.c:452` 全部 `RbDispatchPassthrough`
⇒ `ReadReq/ChunkCount` 恒 0。**这是设计，不是缺陷。**

实测铁证：读 128 MB → 447 MB/s → 6,810 MB/s（15×），但 `dReadReq=0/dReadHit=0/dChunk=0`
⇒ 加速全来自 Windows 页缓存。

### 当前状态（17:15 重启后）

驱动 `4BF9B015` / 207,584 B（签名后）；锚点三处一致；`BootFailCount=0`；
`CachePagingIo=0`；`EngineBlockSize=4096`；卷 `C:a0 E:a1 F:a1 N:a1 D:a0`；
**`ResumeLetters='EFND'`**（手动 attach D 后写入 ⇒ 下次重启 D 应能挂）。

### 全部问题 18 项（318 §3）

P0 2 项（INF 复制已修待复验 / 自签名策略待客户机验）
P1 6 项（**读缓存需 =2 未开** / H2 未排他 / Parameters 重置 / 引擎 NULL 真因 /
daemon 自愈本机任务未重注册 / **新：`ResumeLetters` 17:15 后变空，原因未定位**）
P2 7 项（`SET_CONFIG` 驱动侧仍清字段 / ~~FilterArmed 误判~~ / AutoMemory 优先级 /
两套安装路径 / J-1 已修待验 / 直读准入已核实 / 安装器静默点已修待验）
D 4 项（红线目录 / 禁开 1 / PSModulePath / **只认驱动统计**）

### 一次性解决 8 步（318 §5）

0 验 306 稳定 → 1 **重启让 D 挂上**（`ResumeLetters='EFND'` 已就位）→ 2 **备 PE/WinRE 退路**
→ 3 设 `CachePagingIo=2` 验 `ReadReq/ReadHit/ChunkCount` → 4 通过后写进安装器默认 →
5 客户机复验 → 6 查三条未知原因（Parameters / 引擎 NULL / ResumeLetters）→ 7 分析 3GB
`MEMORY.DMP` 排 H2 → 8 打包分发。

**任何一步失败都停在原地；没有第 2 步的退路，不要做第 3 步。**

### 关键操作纪律

- 设 `=2` 必须 `SET_CONFIG` **传全量 23 字段**，否则 P2-1 会把读写方向清 0。
- **永不用 `=1`**（315 已证 2 分钟内 0xA）。
- 判据只认 `ReadReq`/`ReadHit`/`ChunkCount`，**不认吞吐比**。

---

## §0.36 307 覆盖：`CachePagingIo=2` 成默认 + 内核熔断 + ResumeLetters 修复（2026-12-05 17:45）

上游报告 = `deliverables/319-paging-io-safe-default-and-bsod-hardening-2026-12-05.md`（包里自带，已采）

### 这一版改变了结论：读缓存默认开启

| 项 | 307 的做法 | 位置 |
|---|---|---|
| **默认值** | `g_Rb.Config.CachePagingIo = 2` | `rbdriver.c:1317` |
| **引导失败熔断** | `if (fails >= 1 && !grace && 注册表值 != 0) { 写 0 }` | `rbdriver.c:440-442` |
| **SafeMode 强制 0** | `g_Rb.Config.CachePagingIo = 0` + 日志 | `rbdriver.c:274-275` |
| **BootLoopGuard 强制 0** | 同上（`:463`） | `rbdriver.c` |
| **钳位** | `RbClampConfig` 钳 0..2 | `rbctl.c` |
| **P1-6 ResumeLetters** | `s_ResumeLoaded` 仅在 `ZwOpenKey` 成功或 `STATUS_OBJECT_NAME_NOT_FOUND` 时置 1 | `rbattach.c` |
| **0x7A/0xEF 风险** | `RbMapIrpBuffer` 失败不再 `STATUS_INSUFFICIENT_RESOURCES`，改透传原始 MDL | `rbio_worker.c` |
| 安装器 / setup 引擎 | 键缺失时写 `CachePagingIo=2` | `Install-RAMBlockCache.ps1` / `ramboostsetup.c` |

### 为什么熔断消解了我之前的拒绝理由

318 §5 第 3 步我拒绝设 `=2`，理由是"崩了会循环崩、可能进不了系统"。
307 的 `RbBootFailLoad` 熔断**改变了这个前提**：引导失败（`fails>=1 && !grace`）时
**自动把注册表 `CachePagingIo` 复位为 0**，下一次引导必定是安全值。
⇒ 循环崩的路径被切断。

**残留边界**：`fails` 只统计**引导期**失败。运行期崩溃（用户读文件时）不会 `fails+1`，
所以不在熔断覆盖内 —— 但 `=2` 只让 PASSIVE 级分页进缓存，且 `ERESOURCE` 已修（306），
运行期风险显著低于 `=1`。

### 编译与门禁

| 项 | 值 |
|---|---|
| 驱动 | **205,824 B / `f8a64fdb…`**（未签名；306 是 205,312，+512 B 来自熔断与 MDL 透传） |
| 栈帧预算 | OK（dispatch ≤ 230 B） |
| daemon | BUILD OK |
| 门禁 | **ALL GATES PASS**（编号已同步 319/320） |

### 下一步：这次部署等于"功能上线"

1. **签名 + 部署**（`RB-deploy-306.cmd`，脚本通用；或跑 `sign_driver.ps1` + `deploy.ps1`）
2. **重启**
3. 重启后**默认就是 `CachePagingIo=2`** ⇒ 读缓存应开始工作
4. 判据（三条同时）：`/api/stats` 的 `ReadReq` 增长 / `ChunkCount>0` / 二次读 `ReadHit>0`
5. **若引导期崩** ⇒ 熔断自动复位 0，第二次引导安全；此时跑 `RB-restore-paging.cmd` 确认

### 仍需注意

- 307 的改动**未经真机验证**（上游明确写"本环境无 WDK/MSVC，需在 Windows 端重编并签名"）。
- `ResumeLetters` 修复未验证（重启后看 `D` 是否挂上）。
- 客户机 INF + 签名策略仍未复验（318 P0-1/P0-2）。
- H2（`P1` 的 4 GB 对齐）仍未解释，但 `=2` 的上线不再依赖它先解决（熔断提供兜底）。

---

## §0.37 320：IRQL 边界说明 + 307 残留风险 6 条（2026-12-05 17:50）

**`deliverables/320-irql-boundary-and-307-risks-2026-12-05.md`**

### 核心问答：`> PASSIVE_LEVEL 的分页 IO 被拦死` 是什么意思

`=2` 的判据（`rbio.c:452`）：`IRP_PAGING_IO && CachePagingIo==2 && IRQL != PASSIVE` ⇒ 透传。

- **PASSIVE(0)**：用户态 `ReadFile`、加载 DLL、`mmap` 缺页读 ⇒ **✅ 进缓存**
- **APC(1)**：`Cc` lazy write、部分 readahead 完成回调 ⇒ 透传
- **DISPATCH(2)**：几乎不发起分页 IO

**物理依据**：PASSIVE 级线程可被挂起、可分页内存可访问 ⇒ 能安全操作缓存；
APC/DISPATCH 不可挂起 ⇒ 碰分页内存直接 0xA ⇒ 只能透传。

**影响**：漏掉的几乎全是**写回**，而当前 `WriteBack=0` 直写，写本来就不缓存 ⇒ **零影响**。
**读缓存的全部价值（用户读）都在 PASSIVE 级，覆盖完整。**

**能不能解决**：技术可行，但**收益为零、风险已被 15:26 蓝屏标定**（`=1` 就是全放行）⇒ **不做**。
将来若开 `WriteBack=1`，届时必须重新评估 APC 级路径（那是独立工程）。

### 307 残留风险 6 条（320 §4）

| # | 风险 | 严重度 |
|---|---|---|
| **R1** | **熔断只覆盖引导期失败**：`fails` 来自 `BootFailCount`，运行期崩溃不触发复位 ⇒ 重启后仍是 2 | **最高** |
| R2 | 307 全部改动**未经真机验证**（上游自述无 WDK/MSVC，只编译未运行） | 高 |
| R3 | `ResumeLetters` 修复未验证 | 中 |
| R4 | MDL 透传是新分支，内存极端紧张时才走到，历史未跑过 | 中 |
| R5 | `AutoMemory` vs `CacheSizeMB` 优先级仍无运行证据 | 中 |
| R6 | 客户机 P0-1/P0-2 从未成功装过 | 高 |

### 验证判据（320 §5，只认驱动统计）

1. `GET_CONFIG.CachePagingIo == 2`
2. 读冷区大文件后 `ReadReq` **增长**
3. `ChunkCount > 0` / `CurBytes > 0`
4. **二次读同一区段 `ReadHit > 0`**

**四条全过才算读缓存真的工作。**

### 退路（320 §6）

引导期崩 → 熔断自动复位 0 → 第二次引导安全 → 跑 `RB-restore-paging.cmd` 确认。
运行期崩（熔断不覆盖）→ **先跑 `RB-restore-paging.cmd`（改 0 + `Enabled=0`）再重启**。
完全进不了系统 → WinRE/PE 改离线 hive。

---

## §0.38 309 覆盖：闭环 320 的三条（APC 预读 + 运行期熔断 + PendingIrp）（2026-12-05 18:05）

上游报告 = `deliverables/321-apc-readahead-and-runtime-guard-2026-12-05.md`（包里自带，已采）

### 三项修复，逐条对上 320

**① 闭环 §2.1 / §3.3：APC 级 readahead 放行（但下推 worker）**

`rbio.c:458-460`：

```c
(g_Rb.Config.CachePagingIo == 2 &&
 !(curIrql == PASSIVE_LEVEL ||
   (curIrql == APC_LEVEL && sp->MajorFunction == IRP_MJ_READ)))   // ← 透传条件
```

- **放行**：`PASSIVE`（任意 IO）+ **`APC` + `IRP_MJ_READ`**（`CcScheduleReadAhead`）
- **仍透传**：`APC` + 写、所有 `DISPATCH`
- **关键**：`rbio.c:526` 的内联守卫要求**恰好 PASSIVE** ⇒ APC 读**被下推到 PASSIVE worker 池**执行，
  **不在 APC 级碰缓存** ⇒ 既恢复预读，又不冒 0xA 风险

**② 闭环 §4 R1（最高风险）：运行期崩溃熔断**

`rbdriver.c:441-448`：

```c
BOOLEAN uncleanRuntime = (healthy == 1 || ticket == 1) && clean == 0 && (LastCleanWithheld == 0);
if ((fails >= 1 || uncleanRuntime) && !grace && 注册表值 != 0) {
    RbRegSetDW("CachePagingIo", 0);   // 注册表 + 内存同步复位
}
```

⇒ **到过用户态 + 未干净关机** = 运行期崩溃/异常掉电 ⇒ 自动复位 0
⇒ **彻底切断运行期蓝屏重启循环**（这正是我 320 里标"最高"的那条）

**③ 闭环 §4 R4：Pending IRP 栈隔离**

`rbdev.c:122` 新增 `RbForwardPendingIrp`：用 `IoCopyCurrentIrpStackLocationToNext`
（**替代** `IoSkipCurrentIrpStackLocation`）保护 `SL_PENDING_RETURNED`；
`rbio_worker.c:426/595/613` 三处透传出口全部改用它。

### 编译

| 项 | 值 |
|---|---|
| 驱动 | **205,824 B / `065d781b…`**（未签名；307 是 `f8a64fdb`，体积相同 —— 逻辑替换不改体积） |
| 栈帧预算 | OK |
| 门禁 | 待跑 |

### 320 的风险清单现状

| # | 风险 | 309 后 |
|---|---|---|
| **R1** | 运行期崩溃不在熔断范围 | ✅ **已闭环**（`uncleanRuntime`） |
| R2 | 未经真机验证 | ❌ 仍成立（需部署） |
| R3 | `ResumeLetters` 修复未验证 | ❌ 仍成立 |
| R4 | MDL 透传 IRP 生命周期 | ✅ **已闭环**（`RbForwardPendingIrp`） |
| R5 | `AutoMemory` 优先级 | ❌ 仍成立 |
| R6 | 客户机未复验 | ❌ 仍成立 |

### 下一步

**部署 309（`RB-deploy-306.cmd` 签的是当前 Release 件）+ 重启**，然后按 320 §5 四条判据验：
`CachePagingIo=2` / `ReadReq` 增长 / `ChunkCount>0` / 二次读 `ReadHit>0`。

**风险比 307 更低**：运行期崩溃现在也有熔断兜底。

---

## §0.39 **第二次蓝屏**：`0x133 DPC_WATCHDOG_VIOLATION`（2026-12-05 19:22）

完整分析 = `deliverables/322-dpc-watchdog-0x133-2026-12-05.md`

### 事故

19:22 测试者 `SET_CONFIG` 把 `CachePagingIo` 0→2（回读确认仅此字段变化），
随即读 160 MB 冷区 ⇒ **`DPC_WATCHDOG_VIOLATION (0x133)`**。
dump `120526-38421-01.dmp` 10,600,900 B / 19:22:03。
之后系统进启动修复（截图「15% 完成」），修复途中同一故障再现。

### 根因：APC 级 `RbSubmitIo` 自旋锁

```
Cc 在 APC 级发预读 IRP（CcScheduleReadAhead）
 → 309 放行 APC 读（rbio.c:458）⇒ 分发例程在 APC 级接住
  → RbSubmitIo(ctx)（rbio.c:470）
   → KeAcquireSpinLock(&w->Lock)（rbio_worker.c:1246 起）
    → 锁持有者是 PASSIVE 级 worker；若其被抢占
     → APC 级在 DISPATCH 自旋 ≥ 2 s ⇒ DPC watchdog ⇒ 0x133
```

**高 IRQL 自旋等低 IRQL 持锁者** —— 自旋锁设计前提是持锁者同 IRQL 且很快释放，
一旦持锁者在 PASSIVE 被抢占，自旋方无让出手段，只能等 watchdog。

**`=0` 时不崩**：APC 读直接 `RbDispatchPassthrough`，不进 `RbSubmitIo`，没有这把锁。

### 熔断：**生效了**（唯一正面收获）

| 项 | 值 |
|---|---|
| `CachePagingIo` | **0**（被自动复位） |
| `LastCleanShutdown` | 0（未干净关机） |
| `LastCleanWithheld` | 0 |
| `BootReachedUser` / `LastBootHealthy` | 1 / 1 |

`rbdriver.c:441` 的 `uncleanRuntime` 判据按设计工作 ⇒ **307 引入的运行期熔断真实救回了这台机器**。
没有它，重启后仍是 2 ⇒ 启动期再次 APC 预读 ⇒ 真无限循环。

### `ResumeLetters` 又变空（P1-6 未闭环）

19:15 是 `EFND`，崩溃后变 `''`。309 的 `RbLoadResumeLetters` 修复**没有阻止这次清空**。
可能路径：崩溃时 `ShutdownPersist` 写空（`ShutdownPersistWhy=255` 异常值）/ `RbResumeTrack` 清空。

### 结论

| 项 | 判定 |
|---|---|
| 309 的 APC 预读放行 | ❌ **不可用**（APC 级自旋锁 → 0x133） |
| 307 的运行期熔断 | ✅ **有效**（真实事故验证） |
| 309 的 PendingIrp | 未验证 |
| 309 的 ResumeLetters | ❌ 未生效 |
| 读缓存 | ❌ 仍不可用 |

### 硬约束（写进 322 §8）

1. **`CachePagingIo` 保持 0**，直到 `RbSubmitIo` 有 APC 安全版本。
2. 修法三选一：无锁队列投递（`InterlockedPushEntrySList`）/ APC 级先降 IRQL / APC 读继续透传（等于回退）。
3. 每次改 `CachePagingIo` 前确认熔断在位 + `RB-restore-paging.cmd` 可用 + **只改这一个字段**。
4. **不要在启动修复（WinRE）阶段继续实验**。

### 证据缺口（R7）

**未拿到 0x133 调用栈** —— dump 在 `C:\Windows\Minidump`，普通权限读不了。
本次分析基于**代码路径 + 错误码语义 + 时间线**，不是栈证据。
补齐：跑 `deliverables\RB-collect-dump.cmd` 复制 `120526-38421-01.dmp`，
解析 `BugCheckCode / P1 / P2 / P3` 可算出**实际自旋时长**。

---

## §0.40 310 覆盖：无锁 SLIST 根治 0x133（322 §6.2 方案 A 落地）（2026-12-05 21:15）

上游报告 = `deliverables/323-lockfree-submitio-and-resume-fix-2026-12-05.md`（包里自带，已采）

### ① 0x133 的根治：自旋锁 → 无锁 SLIST

| 项 | 改动 | 位置 |
|---|---|---|
| 节点 | `RB_IOCTX` 加 `SLIST_ENTRY sle`（16 字节对齐，首字段） | `rb_common.h:169` |
| 队列头 | `LIST_ENTRY QueueHead + KSPIN_LOCK Lock` → **`DECLSPEC_ALIGN(16) SLIST_HEADER LockFreeQueue`** | `rb_common.h:192` |
| 投递 | `RbSubmitIo` 改 **`InterlockedPushEntrySList`**（零自旋锁、零 IRQL 抬升）+ `KeSetEvent` 异步唤醒 | `rbio_worker.c:1277/1298` |
| 消费 | `RbIoWorkerLoop` 在 PASSIVE 用 `InterlockedFlushSList` 批量取 + 反转 FIFO | `rbio_worker.c` |
| 窃取 | `RbStealOne` 改 `InterlockedPopEntrySList` | 同上 |
| 停机 | 原子 `Alive=0` + `QueryDepthSList` 排空 | 同上 |

**效果**：APC 级的 `CcScheduleReadAhead` 预读 IRP 投递**全程无锁、不自旋** ⇒ 从架构上杜绝 0x133。
`InterlockedPushEntrySList` 是 `lock` 前缀原子指令，不抬 IRQL；`KeSetEvent` 异步唤醒。

**注释债务（不影响功能，但会误导）**：`rbio_worker.c:29` 仍写着「入队必经 RbSubmitIo 的
KeAcquireSpinLock」——代码里已无该调用（`grep` 仅命中注释）。该注释是 `issued` 可见性论证的一部分，
论证本身仍成立（`InterlockedPushEntrySList` 同为 LOCK 类指令，同样清 store buffer），但**引用的函数名过时**。

### ② `ResumeLetters` 写前保护（322 §5 P1-6）

`rbattach.c`：`RbResumeTrack` 在 `ZwOpenKey` / `ZwQueryValueKey` 遇**非** `STATUS_OBJECT_NAME_NOT_FOUND`
的瞬态错误时**直接中止 + 记录日志**，绝不用空串覆写既有 `Parameters\ResumeLetters`。

### 编译

| 项 | 值 |
|---|---|
| 驱动 | **206,848 B / `87d8ec83…`**（未签名；309 是 205,824，+1,024 B 来自 SLIST 结构与无锁逻辑） |
| 栈帧预算 | OK |
| `buffer_write_baseline.txt` | -52 B（门禁基线，已同步采） |

### 这条路径的完整演进（三个错误码）

| 配置 | 结果 | 修法 |
|---|---|---|
| `=1` | 0xA（`ERESOURCE` 缺临界区 + PAGED） | 306 修 `ERESOURCE`、304 改 NON_PAGED |
| `=2`（309 放行 APC 读） | **0x133**（APC 级 `RbSubmitIo` 自旋锁） | **310 改无锁 SLIST** |
| `=0` | 无功能（分页 IO 全透传） | — |

### 下一步

**部署 310 + 重启**，然后按 320 §5 四条判据验：
`CachePagingIo=2` / `ReadReq` 增长 / `ChunkCount>0` / 二次读 `ReadHit>0`。

**风险**：仍未经真机验证（上游自述无 WDK/MSVC）；但这次改动直接在 `RbSubmitIo`，
若有效，0x133 应不再出现。**熔断仍在**（`uncleanRuntime` 已验证有效）。

---

## §0.41 第三次 0x133：`P1=1` 系统级 7.68 秒（322 归因被证伪，新根因未定位）（2026-12-05 21:30）

完整分析 = `deliverables/324-third-0x133-system-wide-2026-12-05.md`

### 事故

21:26:45 `0x133`，驱动 **310（无锁 SLIST）**，`CachePagingIo=2`，dump 10,536,356 B。

```
P1 = 1              → 系统累计在 DISPATCH 及以上 7.68 秒（阈值 2 秒），不是单 DPC
P2 = 0x1E00 (7680)  → 7.68 s
P3 = nt!DPC_WATCHDOG_GLOBAL_TRIAGE_BLOCK
FAULTING_MODULE: nt / MODULE_NAME: nt_wrong_symbols（无 ntoskrnl 符号，栈未展开）
```

### 322 的归因被证伪

310 已把 `RbSubmitIo` 改成 `InterlockedPushEntrySList`（`rbio_worker.c:1277/1298`），
`grep KeAcquireSpinLock` **只命中一行注释**。⇒「自旋锁是 0x133 根因」**不成立**。

### 已排除三条（有代码证据）

| # | 项 | 排除依据 |
|---|---|---|
| 1 | `RbSubmitIo` 自旋锁 | 310 无锁；代码无 `KeAcquireSpinLock` |
| 2 | `RbMapIrpBuffer` 在 APC 级 | 4 个调用点中，`rbio.c:504` 需 `WriteBack=1`（当前 0 不可达）、`:543` 需 PASSIVE、另两处在 worker |
| 3 | 缓存层自旋锁 | `grep KSPIN_LOCK` 在 `src/core` **零命中**；用 `ERESOURCE`（306 已补临界区），不抬 DISPATCH |

### 未定位（R7：不编根因）

7.68 秒 DISPATCH 累计的来源**没有证据**。候选 A（worker 占 CPU）/ B（FastMutex）/ C（KeSetEvent
风暴）/ D（worker 队列爆炸）/ E（外部）**都不能确认**。

### 下一步（按代价）

1. **拿 ntoskrnl 符号出栈**（`.symfix; .reload; !analyze -v`，联网 ~40-60 MB PDB）
   —— 唯一能定性的路，`STACK_COMMAND: .cxr; .ecxr ; kb` 就能看到真实栈。
2. 给 `GET_STATS` 加 `IoWorkerPending` / `MaxDepth`（证伪候选 D）。
3. 分发入口加 IRQL + 耗时采样（区分"分发慢"还是"worker 慢"）。
4. `!dpcs` / `!cpuinfo` 看逐 CPU DPC 队列。

### 硬约束

- **`CachePagingIo` 保持 0**（当前已是，熔断复位）。
- **缺符号时不再开 `=2`** —— 每次只换来同样的无符号 dump。
- 熔断仍在工作（`uncleanRuntime` 已两次复位成功）。
- **`ResumeLetters` 第三次被清空 ⇒ 310 的 P1-6 加固无效**（324 §7 详解）：
  全驱动唯一写入点是 `rbattach.c:639/:641`（`RbResumeTrack`）。
  310 只拦「读错误时中止」，**没拦两条真正路径**：
  ① `add=FALSE`（detach）且列表只剩该字母 ⇒ `j==0` ⇒ **合法写空**；
  ② 崩溃导致 hive 丢失 ⇒ 读到 `NAME_NOT_FOUND` ⇒ 310 明确允许继续 ⇒ 写空。
  修法：`RbResumeTrack` 加日志定位 / detach 在关机崩溃路径不写空 / `RbRegSetValue` 后
  `ZwFlushKey` / **空列表时回退 `AutoAttach` 扫描**（产品层止损，避免"一次崩溃=永久不自动挂载"）。

### 三次蓝屏演进（教训）

| 次序 | 配置 | 错误码 | 参数 | 归因 | 结果 |
|---|---|---|---|---|---|
| 1 | `=1` | `0xA` | IRQL2 读 paged | `ERESOURCE`+PAGED | 306/304 修 |
| 2 | `=2`(309) | `0x133` | `P1=0` 单 DPC | `RbSubmitIo` 自旋锁 | 310 改无锁 |
| **3** | **`=2`(310)** | **`0x133`** | **`P1=1` 7.68s** | **未定位** | **待符号** |

**第 2 次的归因被第 3 次证伪** ⇒ 单点归因 + 立即修，容易修错对象。**下次先拿栈再改代码。**

---

## §0.42 **0x133 已定性**：`=2` 把缺页上下文的同步读异步化（2026-12-05 22:05）

完整分析 = `deliverables/325-0x133-root-cause-proven-2026-12-05.md`

### 证据

`C:\Windows\MEMORY.DMP`（kernel dump，2,664,986,658 B，21:26:21）
+ `ntkrnlmp.pdb`（`D9499DA34CF930A1AE6C5B9B7D5BB9FB1`，11,554,816 B，联网取得）
⇒ **完整符号栈已展开**（见 325 §1）。

### 根因（有栈帧支撑的因果链）

```
NtQueryAttributesFile → IopParseDevice → FLTMGR → Ntfs 深层 8 层
 → CcMapData → CcMapAndRead          ← Cc 的**同步**读
  → MmAccessFault                    ← 缺页（APC 级上下文）
   → 我们（=2）放行 APC 级 IRP_MJ_READ（rbio.c:458）→ 接住
    → 投递 PASSIVE worker（rbio.c:526 守卫禁内联）→ 返回 STATUS_PENDING
     → Cc 的同步读期望"返回即完成"，却拿到 STATUS_PENDING
      → 缺页路径无法在被打断的上下文里等异步完成
       → 该 CPU 累计 DISPATCH ≥ 7.68 秒 → KeAccumulateTicks 判超时 → 0x133
        （同时另一 CPU worker 才完成：IopCompleteRequest + KeSetEvent 就在栈上）
```

**`=0` 不崩**：APC 读直接 `RbDispatchPassthrough`，`Cc` 拿到同步完成的 IRP，没有错位。

### 为什么 310 的无锁没解决

310 改的是**投递机制**（自旋锁→`InterlockedPushEntrySList`）；
根因是**契约错位**（`Cc` 要同步，我们给 `STATUS_PENDING`）。
**无论有无锁，返回 `STATUS_PENDING` 就已经破了契约。** 322 看错了层。

### `volmgr.sys` 的 blame 不可采信

`!analyze` 报 `IMAGE_volmgr.sys`，但：① 栈上**没有一帧 `volmgr`**；
② `volmgr.pdb` 加载失败（`mismatched timestamp`）；③ 它只是 `IopParseDevice` 的关联方。

### 修法（325 §5）

- **方案 B（推荐）**：`rbio.c:458` 把 APC 级读的放行**撤回**，改回"仅 PASSIVE 进缓存"。
  一行条件回退 ⇒ 立刻消除 0x133，且 `=2` 对**用户态 PASSIVE 读**的覆盖保留。
- 方案 A：APC 级读**就地同步处理**（需重新验证 APC 级安全）。
- **待验证的更精确方案**：识别 `IRP_PAGING_IO | IRP_SYNCHRONOUS_PAGING_IO` 组合，强制透传。
- **禁止**：再改锁 / 开 `=1` / 相信 `volmgr` blame。

### 方法论教训（325 §7）

- minidump 只有崩溃 CPU；**kernel dump 才有全部**（`!allstacks` 在该 kd 版本不可用，用 `~*` 需注意语法）
- 本机 pdb 若 `mismatched timestamp` ⇒ 必须联网下匹配版本
- 真实 GUID 用 `lmvm nt` 取（不是 kd 拼的 `CB94C270…`）
- **没有符号栈时只记录观察，不下根因结论** —— 322→310 白改一轮的教训

### 下一步

1. 改 `rbio.c:458`（方案 B）
2. 编译 + 签名 + 部署 + 重启
3. **保持 `CachePagingIo=2`**，验 `ReadReq` 是否增长
4. 若涨且不崩 ⇒ **读缓存第一次真正可用**

### **325 已扩为「全问题与发现汇总」（§8–§11）**

| 节 | 内容 |
|---|---|
| §8 | **全部问题清单**：产品能力 6 项（C-1..C-6）/ 稳定性 3 项（S-1..S-3）/ 配置持久化 5 项（P-1..P-5）/ 安装签名 4 项（I-1..I-4）/ 运维工具 5 项（O-1..O-5）/ 纪律 5 项（D-1..D-5） |
| §9 | **今天全部关键发现**：时间线 13 个节点 + 六个最有价值的发现 + 三次蓝屏归因演进 |
| §10 | **未闭环汇总**：U 类 8 项（代码没修）/ V 类 6 项（已修未验证）/ X 类 5 项（根本没定位，含 D 卷挂不上、引擎 NULL、ResumeLetters 走 A 还是 B） |
| §11 | **唯一优先级**：先改 `rbio.c:458` → 部署 → 验三条；**在此之前不要同时改 `ResumeLetters` 或 D 卷逻辑**（一次只改一个变量） |

**§8 里新登记的两条**：
- **C-4 / X-3：D 卷挂不上**（E/F/N 可挂，D 几何正常，`ResumeLetters` 无 D）—— 未定位
- **O-2 / U-8：`daemon.log` 从未产生**（306 加了 `log_daemon_event`，但 `C:\ProgramData\RAMBlockCache\logs\daemon.log` 不存在）

---

## §0.43 311 覆盖：**方案 B 落地**（APC 读不再放行）+ 诊断日志（2026-12-05 22:45）

上游报告 = `deliverables/326-0x133-paging-contract-fix-2026-12-05.md`（包里自带，已采）

### ① 核心修复：`rbio.c:452-462` 方案 B（一行条件）

```c
// 改前（309 引入）
(g_Rb.Config.CachePagingIo == 2 &&
 !(curIrql == PASSIVE_LEVEL ||
   (curIrql == APC_LEVEL && sp->MajorFunction == IRP_MJ_READ)))

// 改后（326 / 325 §5.1 方案 B）
(g_Rb.Config.CachePagingIo == 2 && curIrql != PASSIVE_LEVEL)
```

- **APC 级分页读重新走 `RbDispatchPassthrough`** ⇒ 同步完成，不再返回 `STATUS_PENDING`
  ⇒ **契约错位消除** ⇒ 0x133 根因被移除
- **`=2` 对 PASSIVE 用户态读的覆盖完全保留**（普通 `ReadFile` 仍是 PASSIVE）
- **损失的只有 APC 级 readahead** —— 而它正是 0x133 的来源

### ② `rbattach.c` +18 行：**纯诊断日志，零逻辑变更**

| 位置 | 日志 | 解决哪个盲区 |
|---|---|---|
| `:493` | `engine create FAILED` | X-2 引擎 NULL 真因 |
| `:597` | `resume track: enter`（含 `add` 位） | **X-5：能看走 add 还是 detach** |
| `:771-780` | `auto-attach sweep: attach failed` / `skipped (geometry invalid)` / `skipped (diskSize==0)` | **X-3：能看 D 为什么被跳过** |
| `:1224-1227` | `attach refused: volume geometry invalid` | 同上 |

**这符合 325 §11 的变量隔离纪律**：不改逻辑，只加观测点。

### 编译

| 项 | 值 |
|---|---|
| 驱动 | **207,360 B / `3baded9d…`**（未签名；310 是 206,848，+512 B 来自日志与条件） |
| 栈帧预算 | OK |
| 门禁 | 待跑 |

### 下一步（325 §11 的第 1–3 步）

1. **签名 + 部署 311**（`RB-deploy-306.cmd`，签的是当前 Release 件）
2. **重启**
3. **`SET_CONFIG` 设 `CachePagingIo=2`**（注册表仍是 0，需手动设）
4. 验三条：`ReadReq` 增长 / `ChunkCount>0` / 二次读 `ReadHit>0`

### **如果通过 ⇒ 读缓存第一次真正可用**

这是从 12:30 到现在第 4 次尝试；前三次分别是：
`=1` 崩 0xA → `=2`(309) 崩 0x133 `P1=0` → `=2`(310 无锁) 崩 0x133 `P1=1`。
**这一次不是赌**：325 有完整因果链，311 精确按方案 B 改。

### 未验证（R7）

- 311 未经真机验证（上游自述无 WDK/MSVC）。
- `rbattach.c` 的新日志能否真正捕获 D 卷被跳过的原因，需真机跑一轮巡检。

---

## §0.44 **第四次 0x133 定性**：`IRP_PAGING_IO` 根本不在 IRP Flags 里（2026-12-05 23:10）

完整分析 = `deliverables/327-0x133-irp-paging-flag-missing-2026-12-05.md`

### 事故

22:59:31 `0x133`（`P1=1` / `P2=0x1E00` = 7.68 秒），驱动 **311**（方案 B 已生效），`CachePagingIo=2`。
minidump `120526-36406-01.dmp` 10,532,812 B。

### **核心证据：`!thread` / `!irp` 实地检查**

崩溃线程 `pwsh.exe`（`Cid 38e4.4bac`）持有 3 个 IRP，**等待 7.68 秒**（`Ticks: 7680`）：

| IRP | Flags | 解码 | 状态 |
|---|---|---|---|
| `ffffad8a14eb2010` | `0x00001014` | `OB_QUERY_NAME` + `BUFFERED_IO` + `SYNCHRONOUS_API` | 完成 |
| `ffffad8a1705a5f0` | `0x00060070` | **`0x40`** + `DEALLOCATE_BUFFER` + `BUFFERED_IO` | 完成（IOCTL，`c000003b`） |
| `ffffad8a164495a0` | `0x00060040` | **`0x40`** | 完成（`Status=0`） |

**`IRP_PAGING_IO (0x2)` 一个都没有；`0x40` 出现两次。**
`0x40` 在 `IRP_MJ_READ` 下 = **`IRP_SYNCHRONOUS_PAGING_IO`**；在 `IRP_MJ_WRITE` 下 = `IRP_INPUT_OPERATION`。

### 为什么 311 的方案 B 没生效

`rbio.c` 的结构是：

```c
if (irp->Flags & IRP_PAGING_IO) {          // ← 第 1 道门：0x2，这个 IRP 没有！
    if (... && curIrql != PASSIVE_LEVEL)    // ← 第 2 道门（311 改的）
        return RbDispatchPassthrough(...);
}
...继续走缓存路径 ⇒ 未命中 ⇒ 投递 worker ⇒ STATUS_PENDING ⇒ 同步读等 7.68 秒 ⇒ 0x133
```

**311 改的那一行，对这个 IRP 完全不可达** —— 不是改错值，是改在了不会执行的分支里。

### 正确修法（327 §5.1）

```c
/* [FIX 2026-12-05 327] 放在 IRP_PAGING_IO 检查【之前】 */
if (sp->MajorFunction == IRP_MJ_READ &&
    (irp->Flags & IRP_SYNCHRONOUS_PAGING_IO)) {   /* 0x40 + 读 = 同步分页读 */
    RbNoteBypass(ext, RB_BYPASS_PAGING);
    return RbDispatchPassthrough(ext, dev, irp);
}
```

**为什么不会误伤用户读**：用户 `ReadFile` 通常只带 `IRP_SYNCHRONOUS_API(0x4)`，**无 `0x40`** ⇒ 仍进缓存 ⇒ `=2` 的覆盖面不损失。

### **今天三次归因，两次被证伪**

| 轮次 | 归因 | 实际 | 代价 |
|---|---|---|---|
| 322 → 310 | `RbSubmitIo` 自旋锁 | 不是锁 | 白改一轮 |
| 325 → 311 | 缺页读在 APC 级 | 在 PASSIVE；且该 IRP 连 `IRP_PAGING_IO` 都没有 | 白改一轮 |
| **327** | **`IRP_SYNCHRONOUS_PAGING_IO` 缺失** | **有 `!thread`/`!irp` Flags 实测** | 待验证 |

**方法教训（327 §9）**：栈告诉你「谁」，寄存器/结构体字段告诉你「是什么」。
前两轮只看栈 → 只能定位不能定性；**本轮第一次直接读 `irp->Flags` 的十六进制值**。

### 新登记的运维问题

- **O-5：`GET_LOG` 返回 500** ⇒ 无法取驱动内存日志环（影响 311 新加日志的可用性）
- **O-6：`!allstacks` 在本 kd 版本不可用** ⇒ 改用 `!thread` / `!irp` / `kb`

### 一个未验证的正面变化

**`ResumeLetters = 'EFN'` 第四次保住了**（前三次都变空），而 `LastCleanShutdown=0`（未干净关机）。
可能与 311 加的日志改动同时出现，**因果未验证**。

### 下一步

1. 改 `rbio.c`（§5.1 判据，放在 `IRP_PAGING_IO` 检查之前）
2. 编译 → 用户签名+部署+重启 → 设 `=2` → 验三条
3. **若仍崩** ⇒ 下一个查「worker 为什么慢到 7.68 秒」（队列积压 / 单线程串行）

---

## §0.45 312 覆盖：`IRP_SYNCHRONOUS_PAGING_IO` 判据落地 + `GET /rb/log` 端点（2026-12-05 23:25）

上游报告 = `deliverables/328-sync-paging-read-0x40-fix-2026-12-05.md`（包里自带，已采）

### ① 核心修复：`rbio.c` +9 行（327 §5.1 精确落地）

```c
/* [328 / 327 §5.1] 同步分页读必须同步完成，绝不投递 worker 返回 STATUS_PENDING。
 * 实测 dump (!irp): CcMapAndRead 发出的读 IRP Flags=0x00060040，仅含
 * IRP_SYNCHRONOUS_PAGING_IO(0x40) 而无 IRP_PAGING_IO(0x2)。
 * 0x40 在 IRP_MJ_WRITE 下是 IRP_INPUT_OPERATION，故必须同时判 MajorFunction == IRP_MJ_READ。 */
if (sp->MajorFunction == IRP_MJ_READ &&
    (irp->Flags & IRP_SYNCHRONOUS_PAGING_IO)) {
    RbNoteBypass(ext, RB_BYPASS_PAGING);
    return RbDispatchPassthrough(ext, dev, irp);
}
// ← 位置确认：在 if (irp->Flags & IRP_PAGING_IO) 【之前】（已 read-back 核对）
```

### ② daemon：`GET /rb/log` 端点（修 O-5）

```rust
if method == "GET" && path_only == "/rb/log" {
    handle_rb_rpc(stream, r#"{"method":9}"#);
    return;
}
```

**`RB_MSG_GET_LOG = 9`**（已核实 `src/ctl/rb_proto.h` 枚举，目录注意是 `src/ctl/` 不是 `src/driver/`）。

**顺带纠正我自己的一个错误**：之前用 `Rpc 6` 取日志得到 500 —— **`6` 其实是 `RB_MSG_SET_VOLUME`**，
我传错了方法号，不是驱动的问题。

### 编译

| 产物 | 大小 | 哈希 |
|---|---|---|
| 驱动 | **207,360 B** | **`3F9266AACEC2420F8E7D4B537F7F931B4D0930C0F4A694B34DCCF45F44B9D701`**（未签名） |
| daemon（新编） | 355,328 B | `900498EF8B4E4079` |
| daemon（已安装） | 349,184 B | **14:48 的旧版，需替换** |

**注**：驱动与 311 同为 207,360 B，但哈希不同（`3baded9d` → `3F9266AA`）—— 9 行代码未改变对齐后总长。

### 下一步（两件事）

1. **驱动**：`RB-deploy-306.cmd`（签名 + 部署 + 重启）
2. **daemon**：`RB-swap-daemon.cmd`（替换 `C:\Program Files\RAMBlockCache\rbc-bridge-daemon.exe`）
   —— 否则 `/rb/log` 端点不存在（旧 daemon 没这个路由）

### 若仍崩（1 次 0x133 都没再出现则为成功）

327 §8 已写明下一个方向：**查「worker 为什么慢到 7.68 秒」**
—— 那时同步读已被强制透传，剩下的只能是 PASSIVE 分支里 worker 路径的队列积压或串行处理。

---

## §0.46 第六次崩溃：`0xA` 于 `KeSetEvent+0xad`（`UserEvent` 生命周期错位）（2026-12-05 23:35）

完整分析 = `deliverables/329-0xa-kesetevent-userevent-2026-12-05.md`

### 事故

23:29:30 **`0xA IRQL_NOT_LESS_OR_EQUAL`**（**不再是 0x133**），驱动 312，`CachePagingIo=2`，
minidump `120526-33625-01.dmp` 4,610,476 B。

### 参数与栈

```
Arg1 = 0xFFFFC98D00000000   ← 被访问地址（内核段 + 低 32 位全 0）
Arg2 = 2                    ← IRQL = DISPATCH
Arg4 = nt!KeSetEvent+0xad   ← 出错指令
IMAGE_NAME: Ntfs.sys        ← 只是调用者，不是肇事者

Ntfs+0xcd63 → CcCopyReadEx → CcMapAndCopyFromCache → CcFetchDataForRead
 → MmWaitForCacheManagerPrefetch   ← 等预取
 → KeLeaveGuardedRegion → KiCheckForKernelApcDelivery
 → KiDeliverApc → IopCompleteRequest → KeSetEvent+0xad   ← 炸点
 → KiPageFault → 0xA
```

### 反汇编（本次新增的取证手段）

```
nt!KeSetEvent:
fffff806`a5075618  mov cr8, rcx    ← ★ 自己把 IRQL 抬到 DISPATCH(2)
```

**`Arg2=2` 不是调用方越权，是 `KeSetEvent` 内部抬的。**
`Arg1` 低 32 位全 0 的形态**不是 `Event+offset` 能产生的** ⇒ 是 `Event` 内部指针字段被写坏（典型是等待链表 `Flink`）。
`Event` 来自 `IopCompleteRequest` 的 **`IRP->UserEvent`**。

### 根因：312 只堵了 `0x40`，漏了「不带 `0x40` 的 PASSIVE 分页读」

312 的判据只认 `IRP_SYNCHRONOUS_PAGING_IO (0x40)`。
但 `Cc` 的预取路径里还有**异步分页读**（不带 `0x40`）+ **PASSIVE IRQL** ⇒ 落到缓存路径 ⇒ 未命中 ⇒
投递 worker ⇒ **异步完成时 `UserEvent` 已被释放** ⇒ `KeSetEvent` 读坏指针 ⇒ 0xA。

**`=0` 不炸**：分页读全透传，IRP 在发起方还活着的上下文里同步完成。

### 修法（329 §5.1）

```c
if (irp->Flags & IRP_PAGING_IO) {          /* 所有分页 IRP 无条件透传 */
    RbNoteBypass(ext, RB_BYPASS_PAGING);
    return RbDispatchPassthrough(ext, dev, irp);
}
```

**新语义**：`=2` 只加速**用户态普通文件读**（`IRP_MJ_READ` + `IRP_SYNCHRONOUS_API` + 无 `IRP_PAGING_IO`）。

| 场景 | 是否分页 IRP | 结果 |
|---|---|---|
| 用户 `ReadFile` | 否 | ✅ 进缓存 |
| 数据库读页（非映射） | 否 | ✅ 进缓存 |
| `mmap` 缺页读 | **是** | ❌ 透传 |
| `Cc` 预取 / `CcCopyReadEx` | **是** | ❌ 透传 |

### **0x133 真消失了**（312 的成效）

六次崩溃里，前五次都是 `0xA`/`0x133` 交替；**这次错误码从 `0x133` 变成 `0xA`**，
说明 327/312 的 `0x40` 判据**确实封住了 0x133 那条路径**。新暴露的是同一类错误的另一面。

### 未验证的正面变化（连续第二次）

**`ResumeLetters = 'EFN'`**（崩后仍是 `EFN`，`LastCleanShutdown=0`）。前三次都是崩后变空。

### 下一步

1. 改 `rbio.c`（§5.1，分页 IRP 无条件透传）
2. 编译 → 签名 → 部署 → 重启
3. 设 `=2` → 读**用户态普通文件**（`ReadFile`，**不要 mmap**）
4. 判据：`ReadReq` 增长 / `ChunkCount>0` / 二次读 `ReadHit>0`，**且不崩**

**若仍崩** ⇒ 连非分页用户读也不能异步 ⇒ 需要重新设计分发模型，不再是调开关。

---

## §0.47 313 覆盖：分页 IRP 无条件透传（`=2` 只缓存非分页用户读）（2026-12-05 23:50）

上游报告 = `deliverables/330-paging-irp-bypass-userevent-fix-2026-12-05.md`（包里自带，已采）

### 核心修复：判据合并（`rbio.c`，净 -195 B）

```c
/* [FIX 2026-12-05] 329 §5.1 / §8 根因修复（330 号） */
if ((sp->MajorFunction == IRP_MJ_READ && (irp->Flags & IRP_SYNCHRONOUS_PAGING_IO)) ||
    ((irp->Flags & IRP_PAGING_IO) && g_Rb.Config.CachePagingIo != 1)) {
    RbNoteBypass(ext, RB_BYPASS_PAGING);
    return RbDispatchPassthrough(ext, dev, irp);
}
```

**旧的 `curIrql != PASSIVE_LEVEL` 判据已完全移除**（`grep` 0 命中）。

### 语义收敛（本次最重要的变化）

| 配置 | 分页 IRP（`0x2`） | `0x40` 读 | 非分页用户读（`ReadFile`） |
|---|---|---|---|
| `=0` | **透传** | 透传 | 透传（无缓存） |
| **`=2`** | **透传** | **透传** | **✅ 进缓存** |
| `=1` | 进缓存（⚠️ **仍会崩**） | 透传 | 进缓存 |

**`=2` 现在是唯一有意义的档位**：分页 IRP 全透传（消除 0x133 与 0xA 的共同根因），
只对**非分页用户态普通 I/O** 做缓存。

**`=1` 仍然有毒**：`0x40` 之外的 `IRP_PAGING_IO` 在 `=1` 下会走缓存 ⇒ 异步 ⇒
`UserEvent` 生命周期错位 ⇒ `0xA`。330 文档已把它降级为"显式调试/排查场景"。

### 编译

| 项 | 值 |
|---|---|
| 驱动 | **207,360 B / `B5F36243990012628F4BE8D8D61297EFB328B0D91A79B461263FB813F1CC4385`**（未签名） |
| 体积 | 与 311/312 同为 207,360 B，但哈希不同（`3F9266AA` → `B5F36243`）—— 判据合并后代码更短，对齐后体积不变 |
| 旧判据 | **已移除**（`grep curIrql != PASSIVE_LEVEL` = 0） |

### 下一步

1. `RB-deploy-306.cmd`（签名 + 部署 + 重启）
2. 重启后我 `SET_CONFIG` 设 `CachePagingIo=2`
3. **用普通 `ReadFile` 读文件**（**不要 `mmap`**）—— 因为 `mmap` 是分页 IRP，会走透传
4. 判据：`ReadReq` 增长 / `ChunkCount>0` / 二次读 `ReadHit>0`，**且不崩**

### 为什么这次是收敛而不是再加条件

前五次都是在"如何区分该缓存的分页 IRP"上做加法（IRQL / `0x40` / Flags 组合）。
**313 换成减法**：**不再区分，所有分页 IRP 一律不缓存**。

理由（329 实证）：分页 IRP 的 `UserEvent` 生命周期由发起方管理，**任何异步化都会踩坏它**。
这不是标志位能筛干净的问题，是**契约层面不允许**。

### 仍未验证（R7）

- 313 未经真机验证。
- **未验证「非分页用户读」在 `=2` 下是否真的进缓存** —— 这是本产品最后的价值主张。
- 若仍崩 ⇒ 连非分页用户读也不能异步 ⇒ 需要重新设计分发模型（不再是调开关）。

---

## §0.48 **313 验证：不崩了，但覆盖率为零**（第 7 次尝试的结果）（2026-12-05 23:55）

完整分析 = `deliverables/331-313-verified-zero-coverage-2026-12-05.md`

### 实测

驱动 313 / `44F77858` / 209,632 B 已部署（`DeploySeq=DeployAck=8`），`CachePagingIo=2`，
读 160 MB（`F:\Ollama\models\blobs\…`，普通 `ReadFile`）：

| 项 | 值 |
|---|---|
| PASS1 | 2,770 MB/s | ← **OS 页缓存**，不是我们 |
| PASS2 | 7,287 MB/s | ← 同上 |
| **`dReadReq`** | **0** ❌ |
| **`dChunk` / `dReadHit`** | **0 / 0** ❌ |
| `ReadReq` 总量 | 26 → **26** |
| **是否崩溃** | **否** —— 最新 dump 仍是 23:29:30，313 之后无新 dump ✅ |

### **本次推翻了 329 §5.2 的一个判断**

我写的是「用户 `ReadFile` → 是否分页 IRP = **否**」。
**实际是「是」**：

```
ReadFile → Ntfs → CcCopyRead → CcMapAndCopyFromCache → CcFetchDataForRead → IRP_PAGING_IO
```

**Windows 的普通 `ReadFile` 走的是 `Cc` 的映射读，IRP 天然带 `IRP_PAGING_IO`。**
所以 313 的「分页 IRP 一律透传」= **把用户读也全部透传**。

**`=2` 现在的实际效果等同 `=0`：安全，但零加速。**

### "不崩"与"零功能"是同一件事的两面

| | 原因 |
|---|---|
| 不崩 | 没有 IRP 被异步化 ⇒ `UserEvent` 不被拉长 |
| 零功能 | 用户读全是分页 IRP ⇒ 全透传 ⇒ 不进缓存 |

**同一个决定（不碰任何分页 IRP）同时产生这两个结果。**

### 唯一可行的架构（331 §4）

```
要加速用户读 ⇒ 必须处理 IRP_PAGING_IO
处理 IRP_PAGING_IO ⇒ 不能返回 STATUS_PENDING（否则 0x133/0xA）
不能返回 PENDING ⇒ 只能【同步】完成
同步完成 ⇒ 分发例程里就地查缓存 / 就地回填
```

| 情形 | 做法 | 需要 worker |
|---|---|---|
| 缓存**命中** | 分发例程**同步 `memcpy`** → 立即 `IoCompleteRequest` | ❌ |
| 缓存**未命中** | **同步透传** + **完成例程**把用户缓冲数据复制进缓存 | ❌ |
| 磁盘预读/回填 | 后台线程，但**绝不代表这个 IRP** | ✅（与 IRP 无关） |

**硬纪律**：**异步只能发生在「缓存内容」层面，绝不能发生在「IRP 生命周期」层面。**

### 七次尝试的完整表

| # | 版本 | 改动 | 崩溃 | 功能 |
|---|---|---|---|---|
| 1 | 306 | `ERESOURCE` 临界区 | 修 0xA（`=1` 仍禁） | 无 |
| 2 | 307 | 默认 `=2` + 引导熔断 | — | 无 |
| 3 | 309 | APC 读放行 | 0x133 `P1=0` | — |
| 4 | 310 | 无锁 SLIST | 0x133 `P1=1`（归因错） | — |
| 5 | 311 | `=2` 严格仅 PASSIVE | 0x133 `P1=1`（判据错） | — |
| 6 | 312 | `0x40` 同步分页透传 | **0xA**（`UserEvent`） | — |
| **7** | **313** | **所有分页 IRP 透传** | **✅ 不崩** | **❌ 零** |

### 两个选择（331 §6）

- **A（建议）**：**停止**，保留 313（安全稳定不崩），产品承诺改为「当前版本不提供读加速」
- **B（激进）**：按 §4 重构分发层（同步缓存 + 完成例程回填，约 300-500 行），
  **需完整设计评审 + 回滚预案**，不能在蓝屏之后边试边改

### 必须承认的事实

**从 12:30 到 23:52，读缓存一次都没有真正工作过。**
12:40 的 15× 和 23:52 的 2.63× **都是 OS 页缓存**。六次崩溃全部源于「试图让分页 IRP 异步完成」。

**这不是调参能解决的，是架构问题。**

---

## §0.49 331 扩写：**方案 B 完整设计**（同步缓存分发层）（2026-12-06 00:05）

331 从 160 行扩到含 §8–§10（设计章节）。**这是设计，不是代码。**

### §8.1 唯一设计原则

> **IRP 的生命周期必须由发起方控制。我们只做两件事：**
> **① 命中时替下层把数据填进用户缓冲（同步）；**
> **② 未命中时挂完成例程，在下层完成的那一刻把数据抄进缓存（异步只作用于缓存内容）。**

**必须删掉的三处结构**（它们都建立在「接管 IRP」这个错误前提上）：
- `IoMarkIrpPending` + `RbSubmitIo` 投递 worker（读路径）
- `RbForwardPendingIrp`（309 为异步出口服务的）
- 读路径的 `RbStealOne` / worker 队列

**写路径的 worker 池保留**（写是「吸收后后台落盘」，IRP 本来就可以立刻完成）。

### §8.2 读路径

```
旁路检查（保留 313 的分页判据）
 → 准入（PASSIVE 调一次）
 → 【新】rb_read_try_cache_sync
     ├ 命中 → memcpy → IoCompleteRequest → STATUS_SUCCESS（同步完成）
     └ 未命中 → 同步透传 + IoSetCompletionRoutineEx(RbReadFillCompletion)
                  → IoCallDriver → 返回下层 status
RbReadFillCompletion（APC/DISPATCH）
 → nonpaged memcpy 用户缓冲 → 临时块
 → ExQueueWorkItem（回填任务）
 → 返回 STATUS_SUCCESS（不阻止完成）
回填 worker（PASSIVE）→ 拿 ERESOURCE → rb_write_ex → 释放
```

### §8.3 锁策略（最容易翻车的地方）

`ERESOURCE` 不能在 APC 级获取（306 教训）。三选一：

| 做法 | 风险 | 结论 |
|---|---|---|
| **A. `KeTryToAcquireResourceExclusiveLite` + 失败透传** | **最低** | **推荐** |
| B. 改自旋锁 + nonpaged 元数据 | 中 | 改动大 |
| C. 仅 PASSIVE 走缓存 | 最低但**覆盖面为零**（§2 已证） | 不可行 |

**选 A**：拿不到锁就透传，不等待、不阻塞 ⇒ 不会产生 0x133。

### §8.6 工作量

| 文件 | 改动 | 行数 |
|---|---|---|
| `rbio.c` 读分支 | 重写 | ~200 |
| **新增** `rbio_fill.c` | 完成例程 + 回填 worker + lookaside | ~180 |
| `rbio_worker.c` | 删除读路径 `RbSubmitIo` 调用方 | -80 |
| `rbioctl.h` / `rb_common.h` | `RB_READ_FILL_CTX` + 声明 | ~40 |
| `cache.c` | `rb_read_try_cache_sync` | ~60 |
| 测试 | 命中/未命中/回填/一致性 | ~150 |
| **合计** | | **300-500** |

### §8.7 回滚预案（必须有）

1. **`#ifdef RB_SYNC_READ_FILL` 默认关闭** ⇒ 编译出的 313 行为**逐字节不变**（可验哈希）
2. 注册表 `Parameters\SyncReadFill`（默认 0）⇒ 编译进去也不生效
3. **先在虚拟机跑满 100 次读测**，再上真机
4. `uncleanRuntime` 熔断保留不动

**没有第 1、3 条，不许上真机。**

### §8.8 验证判据（可证伪）

| # | 判据 | 证伪条件 |
|---|---|---|
| **V1** | 开关关闭时编译产物哈希与 313 **逐字节相同** | 不同 ⇒ 隔离不干净 |
| V2 | 二次读 `dReadHit > 0` | 仍 0 ⇒ 命中没生效 |
| V3 | 首次读后 `dChunk > 0` | 仍 0 ⇒ 回填没生效 |
| **V4** | 连续 200 次读 + 一次重启，**无 0xA / 0x133** | 任一崩 ⇒ 整案否决 |
| V5 | 回填后读回数据与磁盘逐字节相同（抽样 10 处） | 不一致 ⇒ 数据安全问题 |
| V6 | 热读吞吐 ≥ 磁盘顺序读 2× | 无提升 ⇒ 收益不成立 |

**V1 与 V4 是生死线。**

### §8.9 风险清单（含最致命的一条）

| # | 风险 | 概率 | 影响 |
|---|---|---|---|
| R1 | 完成例程在 APC 碰 paged | 中 | 0xA |
| R2 | `KeTryToAcquire` 失败率高 | 中 | 收益降 |
| R3 | 冷读多一次 memcpy | 高 | 慢 5-10% |
| R4 | nonpaged pool 耗尽 | 低 | 系统不稳 |
| **R5** | **与 `Cc` 重复占用（OS 页缓存已有数据）** | **高** | **内存翻倍 / 收益被吃掉** |
| R6 | 回填与变更窗竞态 | 中 | **数据安全** |

**R5 必须在评审时正面回答**：**我们的缓存到底比 `Cc` 多了什么价值？**
答不出来 ⇒ 方案 B 不该做。

### §9 为什么"激进"

| 维度 | 313 | 方案 B |
|---|---|---|
| IRP 完成方式 | 全透传 | 命中同步 / 未命中透传+回填 |
| 新增文件 | — | 1 个 |
| 改动 | 判据一行 | **分发层读分支 + worker 读路径** |
| 失败代价 | 无功能 | **可能 0xA** |
| 回滚 | 无 | 需 `#ifdef` + 开关 + 虚拟机 |

**"激进"不在改动量，在「它要重新定义我们和 IRP 的关系」** ——
从「接管 IRP 并异步完成」变成「只在 IRP 经过时顺手抄一份数据」。

**这也解释了前六次为什么全失败**：都在保留「接管 IRP」的前提下打补丁，**前提本身是错的**。

### §10 三个选项（决策用）

| 选项 | 做什么 | 何时合适 |
|---|---|---|
| **A** | 保留 313，承诺「无读加速」 | **今天，立刻** |
| **B** | 按 §8 重构 | 有预算 + 回滚环境 + 能接受再崩 1-2 次 |
| **C** | 放弃自建缓存，改做**预读提示**（只调 `Cc` 预读参数） | **如果 R5 答不出来** |

**判断**：R5 答不出来 ⇒ 直接选 C；能答出来（如目标是跨重启持久缓存）⇒ B 值得做；
**无论 B 还是 C，A 都该是「今天」的状态**。

---

## §0.50 314 覆盖：**方案 B 落地**（`SyncReadFill` 三态 + 完成例程回填）（2026-12-06 00:30）

上游报告 = `deliverables/332-sync-read-dispatch-redesign-2026-12-06.md`（包里自带，已采）
**新增文件** = `src/driver/rbio_fill.c`（155 行，已进 `sources.manifest.json` 与 `.vcxproj`）

### **332 纠正了我 331 的两处错误**（两处都核对过，纠正正确）

| 我 331 写的 | 实际 | 核对 |
|---|---|---|
| §8.3「`rb_read_try_cache` 用 `ERESOURCE`，必须改 `KeTryToAcquire`」 | **它用 `RB_B_RLOCK` 自旋锁 + `seq` 序列锁**，调用契约明写「IRQL≤APC；命中路径零阻塞」 | `cache_read.c:102` 确认 `RB_B_RLOCK(&s->bspin[b])` |
| §8.2「保留 313 的分页判据」 | **会与 `SyncReadFill` 冲突**：`ReadFile` 走 `Cc → IRP_PAGING_IO`，若一刀切透传则覆盖率仍 0% | §2 已实测 `dReadReq=0` |

**这是我在今天犯的第二、第三个判断错误**（前两个是 322 的「锁」和 325 的「IRQL」）。

### 三态开关（`Parameters\SyncReadFill`，默认 0）

| 值 | 行为 |
|---|---|
| **0（默认）** | **保持 313 基线**：分页 IRP 全透传，读缓存零覆盖，零风险 |
| 1 | 仅**非分页**读走「同步命中 + 完成例程回填」 |
| 2 | **含 `IRP_PAGING_IO`** 在内的全部 `IRP_MJ_READ` 走同步 + 回填 |

**熔断集成**：`fails>=1 || uncleanRuntime` 时 **`CachePagingIo` 与 `SyncReadFill` 同时清零**（`rbdriver.c:443-459`）。

### 核心实现（`rbio_fill.c`，155 行）

| 函数 | 关键点 |
|---|---|
| `RbReadSyncMissAndFill` | **绝不 `IoMarkIrpPending`、绝不投递 worker**；`IoCopyCurrentIrpStackLocationToNext` + `IoSetCompletionRoutineEx` + `IoCallDriver` |
| `RbReadFillCompletion` | **WDM 规范 `if (irp->PendingReturned) IoMarkIrpPending(irp)`**；仅下层成功 + `Information==Len` + 未冻结/未变更窗时，拷入 `NON_PAGED` 临时块 + 投递 WorkItem，**立即放行 IRP 完成** |
| `RbReadFillWorker` | PASSIVE 下二次校验 + `rb_read_commit_gen(..., ctx->Gen)` 写**干净**缓存（不标 dirty） |
| 预算 | 在途回填内存 **32 MB 上限** / 单次 **1 MB 上限**，超限回退透传 |
| generation | `ctx->Gen` 快照 ⇒ 变更窗后回填自动作废 |

### 一处**上游遗漏**，我补了（`[FIX 2026-12-06 332-link]`）

`RbDispatchPassthrough` 在 `rbio.c:295` 是 **`static`**，但 `rbio_fill.c` 的回退路径要用它
（它内含读脏 flush / 写失效 / 卸载窗等复杂语义，**不能重写一份**）。
**处理**：去掉 `static` + `rb_common.h` 加声明 ⇒ 链接通过。

### 编译

| 项 | 值 |
|---|---|
| 驱动 | **209,408 B / `caae4ac04598a41b9ddfa8e87936ac98657d41488021854ccf7a1b968ffb33bc`**（未签名） |
| 体积 | 313 是 207,360，**+2,048 B**（新文件 + 重构） |
| 栈帧预算 | OK（dispatch ≤ 230 B） |
| 链接 | 首编 `LNK2019 RbDispatchPassthrough` ⇒ 补声明后通过 |

### **验证阶梯（按 332 §3，必须严格按序）**

1. **部署后先保持 `SyncReadFill=0`** ⇒ **确认与 313 等价**（`dReadReq=0`、不崩）
2. **`SyncReadFill=1`** ⇒ 验非分页读（需 `FILE_FLAG_NO_BUFFERING`）
3. **`SyncReadFill=2`** ⇒ 验普通 `ReadFile` 的分页读覆盖 + **零 0xA / 0x133**

**关键**：**第 1 步必须做**。如果 `=0` 时行为与 313 不一致，说明重构动到了不该动的地方。

### 风险（331 §8.9 的 R5 仍未回答）

**我们的缓存 vs `Cc` 页缓存的价值差异**，在 `SyncReadFill=2` 生效后会被正面检验：
如果 `dReadHit` 涨了但**端到端吞吐不涨**，说明 R5 成立（收益被 OS 页缓存吃掉）。

---

## §0.51 **`SyncReadFill=1` 成功（5.54x），`=2` 不可行**（2026-12-06 01:40）

完整分析 = `deliverables/333-syncfill-1-works-2-does-not-2026-12-06.md`

### **今天唯一的成功：`SyncReadFill=1`**

驱动 314 + `=1`，用 `FILE_FLAG_NO_BUFFERING` 读 64 MB：

```
PASS1 (cold): 64 MB / 0.042 s = 1,512 MB/s   dChunk=1025  dCur=+64.1 MB
PASS2 (warm): 64 MB / 0.008 s = 8,385 MB/s   dReadReq=256  dHit=256  dHitBytes=64.0 MB
```

| 判据 | 实测 | 判定 |
|---|---|---|
| V-N1 驱动接住非分页读 | `dReadReq=256` | **PASS** |
| V-N2 回填产生缓存块 | **`dChunk=1025`** | **PASS** |
| V-N3 二次读命中 | **`dHit2=256` / 64.0 MB 全命中** | **PASS** |
| V-N4 热读加速 | **5.54x** | **PASS** |

**这个 5.54x 是真的**：`NO_BUFFERING` **绕过 `Cc` 页缓存**，8,385 MB/s 只能来自我们自己的缓存。
（冷读 `dReadReq=0` 是正常的 —— 新路径不经过 `workerpath` 的 `ReadReq` 计数。）

### `SyncReadFill=2` 崩：三次 0xA 同一形态

```
01:30:02  0xA (0xffffb90f00000000, 0x2, 0x0, KeSetEvent+0x1af)
23:29:30  0xA (0xffffc98d00000000, 0x2, 0x0, KeSetEvent+0xad)
15:28:45  0xA (0xffffab0d00000000, 0x2, 0x0, KeSetEvent+0xad)
```

**`P1` 低 32 位永远全 0** —— 链表指针被写坏的形状。

栈（第七次，`PROCESS_NAME: svchost.exe`）：

```
Ntfs → CcMapData → CcMapAndRead → MmAccessFault → APC → IopCompleteRequest
 → KeSetEvent+0x1af → KiPageFault → 0xA
```

**反汇编**：`mov r12, [r12]`，`r12 = 0xffffb90f00000000`。
**`r12` 是 `Event->Header.WaitListHead.Flink`** ⇒ 走「有等待者」分支，链表被破坏。

**`RAMBlockCache` 不在栈上**（与之前六次一样）。

### 根因：`Cc` 的预取事件生命周期比我们假设的短

我们的 `RbReadSyncMissAndFill` **完全不碰 `IRP->UserEvent`**（它不在 `IO_STACK_LOCATION` 里，
`IoCopy...` 改不到；`RbReadFillCompletion` 也只读 `IoStatus`）。

**但 `=2` 让我们把 `Cc` 的同步读变成了一条经过额外过滤层的 IRP** ——
即使不延迟它，**也已经改变了 `Cc` 对事件生命周期的假设**。

| 配置 | 发起方 | 事件生命周期 |
|---|---|---|
| `=1` | **用户线程**（`NO_BUFFERING` 的 `ReadFile`） | 我们可控 |
| `=2` | **`Cc` 的预取/映射读** | **`Cc` 内部提前复用** |

### 熔断生效了，但晚了一轮

`SyncReadFill=0` / `CachePagingIo=0`（都清零），系统正常启动。
但 **332 的熔断带 `!grace`** ⇒ `=2` 第一次崩被 grace 豁免 ⇒ 白崩几轮。
**建议**：`grace` 改为「仅 `DeploySeq` 变化时豁免一次」，而非「首次启动」。

### 产品建议（333 §5）

- **`SyncReadFill` 默认 0**，但把 **`=1` 作为「高性能模式」提供**
- **`=2` 标记不可用**（三次不同防御方式全部失败，是 `Cc` 契约边界，不是我们的 bug）
- `=1` 覆盖的正是**重 IO 负载**（数据库 / 虚拟机磁盘 / 视频编辑都用 `NO_BUFFERING`）
  —— 这恰恰是 RAM 缓存最该发挥作用的场景

### 方法论教训（333 §6）

**今天崩了 7 次，其中六次都在同一条 `CcMapAndRead` 路径上**，只是错误码和偏移不同。
每次我都在改「如何更礼貌地碰它」（锁 → IRQL → 标志 → 同步下发），**全部失败**。

> **当一个子系统连续三次以不同方式拒绝你，不是你实现细节有问题，是你选错了交互层。
> 应该换层，而不是换姿势。**

`=1` 就是"换层"：**绕开 `Cc`，直接对卷发非分页读**。

---

## §0.52 **334：全部问题与根因总表**（单一入口文档）（2026-12-06 01:45）

完整文档 = `deliverables/334-all-issues-and-root-causes-2026-12-06.md`

**这是今天所有问题与根因的单一入口。** 想知道"踩了什么、为什么、哪些结论是错的"，只读 334。

### 六次崩溃总表（334 §1）

| # | 时间 | 配置 | 错误码 | 我的归因 | 判定 |
|---|---|---|---|---|---|
| 1 | 12-05 15:28 | `=1` | `0xA` | `ERESOURCE` 缺临界区 + 读 PAGED | ✅ **成立**（306/304 修） |
| 2 | 12-05 19:22 | `=2`(309) | `0x133 P1=0` | ~~`RbSubmitIo` 自旋锁~~ | ❌ **被第 3 次证伪** |
| 3 | 12-05 21:26 | `=2`(310) | `0x133 P1=1` | ~~缺页读在 APC 级~~ | ❌ **被第 4 次证伪** |
| 4 | 12-05 22:59 | `=2`(311) | `0x133 P1=1` | ~~IRQL 判据~~ → **`IRP_PAGING_IO` 缺失** | ✅ 327 定性 / 312 修 |
| 5 | 12-05 23:29 | `=2`(312) | `0xA` | `UserEvent` 生命周期错位 | ✅ 329 定性 / 313 修 |
| 6 | 12-06 01:30 | `=2`(314) | `0xA` | `Cc` 预取事件提前复用 | ✅ 333 定性 / **不可修** |

**六次全部落在同一条 `CcMapAndRead` 路径上。**

### 三次归因错误，三种病（334 §7.2）

| 错误 | 病根 |
|---|---|
| 322：把"自旋锁"当根因 | **只看栈，不看数据字段** |
| 325：把"APC 级"当根因 | **只看栈 + 账面定义，不做实测** |
| 331 §8.3：建议改 `KeTryToAcquire` | **没读被调用方的实现**（`rb_read_try_cache` 用自旋锁） |

### 全部问题清单（334 §3，共 6 类 30 项）

- **C 能力 8 项**：`=1` 可用（5.54x）/ `=2` 硬边界 / D 卷未定位 / 回写未验证…
- **S 崩溃 6 项**：全部有归因，1 项不可修
- **P 配置 5 项**：`ResumeLetters` 第三次起保住（因果未验）
- **I 安装 4 项**：客户机从未成功装过一次
- **O 运维 7 项**：**O-7 `grace` 导致 `=2` 崩 5 轮才熔断**
- **D 纪律 6 项**：新增 **D-6「连续三次被拒 ⇒ 换层而非换姿势」**

### 建议立刻做（334 §6.1）

| # | 事项 |
|---|---|
| **U-1** | **修 `grace`**：改为「仅 `DeploySeq` 变化时豁免一次」 |
| **U-2** | **`SyncReadFill=1` 设为可选高性能模式**（UI/文档）——今天唯一可交付成果 |
| **U-3** | **`=2` 标记不可用**（文档 + 代码注释） |

### 那个数字（334 §8）

**13 小时，蓝屏 6 次。前 11 小时的产出是六个根因分析 + 三次自我证伪 + 一个零功能的稳定版本；
最后 2 小时的产出是一个真正能跑 5.54x 的配置。**

---

## §0.53 315 覆盖：**分页硬边界封死** + `grace` 修复 + `=2`/`=1` 永久禁用（2026-12-06 02:00）

上游报告 = `deliverables/335-paging-hard-boundary-and-grace-fix-2026-12-06.md`（包里自带，已采）

### **335 补证了 `=2` 的精确机制（比 333 更准）**

333 说"`Cc` 预取事件提前复用"，**335 给出了更精确的链条**：

> `CcMapAndRead` / `MmAccessFault` 跑在 **`APC_LEVEL`**。
> `IoCompleteRequest` 在 APC 级**不能就地执行**，会作为**内核 APC 排队**；
> 但调用方**已经收到 `STATUS_SUCCESS`**，**提前复用栈上的 `IRP->UserEvent`**；
> 等 APC 投递时 `KeSetEvent` 解引用已写坏的等待链表 → `0xA`。

**所以问题不在"我们延迟 IRP"，而在"APC 级的完成被推迟，而同步契约不允许"。**
这解释了为什么「同步下发」也不行 —— 只要在 `APC_LEVEL` 完成一个分页读，就会踩这个坑。

### 四处改动（全部落地 334 §6.1 的建议）

| 文件 | 改动 |
|---|---|
| **`rbio.c`** | **分页 IRP 无条件透传**（`SyncReadFill == 2` 放行分支**完全移除**）—— 回到 313 语义，但**代码层面永久封死** |
| **`rbdriver.c`** | ① **移除 `!grace`**（`if (fails >= 1 \|\| uncleanRuntime)`）<br>② `CachePagingIo == 1` → **强制 0**<br>③ **`SyncReadFill >= 2` → 强制 0** |
| **`rbctl.c`** | `SET_CONFIG` 时 `CachePagingIo == 1` → **强制 0** |
| **`rb_common.h`** | 注释改为「`1=非分页读(NO_BUFFERING)；>=2 永久禁用`」 |

**这等于把 U-1（`grace`）+ U-3（`=2` 标记）+ `=1` 保留 三条建议一次做完。**

### 关键验证（已 grep 确认）

```
permanently disabled            -> 2 处（CachePagingIo + SyncReadFill）
fails >= 1 || uncleanRuntime    -> 无 !grace
(irp->Flags & IRP_PAGING_IO)    -> 无条件透传（无 SyncReadFill 判断）
```

### 编译

| 项 | 值 |
|---|---|
| 驱动 | **209,920 B / `0971aa26fe69eedce56f43f851d94da0763a4c10a614da804fbfaead647d2aab`**（未签名） |
| 体积 | 314 是 209,408，**+512 B**（封堵逻辑 + 日志） |
| 栈帧预算 | OK（dispatch ≤ 230 B） |

### 下一步

1. **`RB-deploy-306.cmd`** 签名 + 部署 + 重启
2. 重启后确认：**`SyncReadFill` 仍为 0**、`CachePagingIo` 为 0/2、无新 dump
3. **手工写 `SyncReadFill=2` 再重启** ⇒ **应被 `DriverEntry` 强制归零**（这是封堵的验证）
4. **手工写 `CachePagingIo=1`** ⇒ **应被强制归零**（`SET_CONFIG` 与 `DriverEntry` 双层）
5. 若要验 `=1`：`RB-set-syncfill.cmd 1` + 重启 + `RB-test-nobuf-read.ps1`

### 一个仍然存在的设计张力（记录，不阻塞）

**`SyncReadFill=1` 只加速 `NO_BUFFERING` 读**。这意味着：

- **数据库 / 虚拟机 / 视频编辑**：有收益（5.54x 已验证）
- **普通用户 `ReadFile`**：无收益（走 `Cc`，被硬边界挡住）

**这是 334 §5 的边界，不是缺陷。** 但产品叙事需要明确：
**这个缓存是「重 IO 负载加速器」，不是「通用读缓存」。**

---

## §0.54 V12.0.0 覆盖：**新增 FltMgr minifilter 架构**（代码就绪，未编译）（2026-12-06 03:00）

上游报告 = `deliverables/336-v12-minifilter-architecture-2026-12-06.md`（包里自带，已采）

### 这是架构级新增，不是修 bug

| 项 | 内容 |
|---|---|
| **V11 保留** | `src/driver/`（卷过滤，315 基线）**一个字节没动** |
| **V12 新增** | **`src/minifilter/` 8 个文件**（FltMgr 微过滤） |
| 目的 | **绕开 335 补证的 `Cc` 分页契约**（`IoCompleteRequest` 在 APC 级排队那条路） |

### **为什么 minifilter 能解 335 的死结**

335 定的死结是：**在 `DispatchRead` 里 `IoCompleteRequest` + `return STATUS_SUCCESS`，
APC 级的完成会被推迟成内核 APC，而同步契约不允许**。

minifilter 的解法不是"更小心地完成 IRP"，而是**把完成权交给框架**：

```c
// PreRead 命中时
Data->IoStatus.Status = STATUS_SUCCESS;
Data->IoStatus.Information = len;
return FLT_PREOP_COMPLETE;        // ← FltMgr 负责完成，它知道怎么处理 APC
```

**`FltMgr` 是微软自己的框架，它替我们处理了 IRP 完成的所有时序细节。**

### 实现要点（已审查）

| 机制 | 做法 |
|---|---|
| **分页 IO** | **`FLTFL_CALLBACK_DATA_PAGING_IO` → `FLT_PREOP_SUCCESS_NO_CALLBACK` 一律透传**（尊重 `Cc` 契约） |
| **FastIo** | `FLT_PREOP_DISALLOW_FASTIO` → 强制走 IRP 路径 |
| **命中** | `PreRead` 就地 `FLT_PREOP_COMPLETE`（L1 自旋命中 / PASSIVE 级 L2 命中） |
| **未命中** | `PostRead` 拷入非分页临时缓冲 → `FltQueueGenericWorkItem` 回填（含 L2 晋升） |
| **四态状态机** | `ACTIVE_CACHED` / `MUTATING` / `BYPASS_MMAP` / `BYPASS_CONCURRENT` |
| **mmap 一致性** | `PreAcquireForSectionSync` → `SyncTypeCreateSection` 刷脏清缓存 + `BYPASS_MMAP` |
| **Oplock** | `PreFsctl` 识别 Oplock 请求 / Break 降级 |
| **VDL 保护** | 记录 `KnownFileSize`，超 EOF 的扩展写透传交 NTFS 推进 VDL |
| **L2 持久缓存** | `(VolumeId, FileId, Offset)` + CRC32 |
| **控制面** | `\RAMBlockCacheFltPort`（`FltCreateCommunicationPort`） |

**`RbFltFillWorker` 的保护也到位**：`Unloading` / `State == ACTIVE_CACHED` / `PermanentBypass` /
`Stream` / `view_mutating` 五重校验 + `rb_read_commit_gen(Gen)` + `FltReleaseContext`。

### **本轮未编译（明确说明）**

| 原因 | 说明 |
|---|---|
| **`build.ps1` 不认识 minifilter** | 它用 `cl.exe`/`link.exe` 直接编 `src/driver`；minifilter 需要 `.vcxproj` + WDK 工具集（MSBuild） |
| **`build/sources.manifest.json` 未登记** | 所以 V11 构建**完全不受影响**（已验证：门禁全绿） |
| **336 也自述** | "需在 Windows + WDK 环境下用 MSBuild 编译 `RAMBlockCacheFlt.sys`" |

**所以 V12 的 8 个文件是「代码就绪，待编译」**，不是「已可用」。

### 采了什么 / 没采什么

| 项 | 采 | 理由 |
|---|---|---|
| `src/minifilter/` 8 文件 | ✅ | 新增，不影响 V11 |
| `deliverables/336-*.md` | ✅ | 架构文档 |
| **`.gitignore`** | ❌ **不采** | 包里是旧版（删了我们加的 `!deliverables/335-*.md`） |
| `AGENTS.md` | ❌ 不采 | 包里编号落后（= 12946 字节但内容旧） |

### V12 上线前必须解决的三件事（336 自己列了）

1. **正式 Altitude**：现在用的是测试值 `370030`，正式发布需向 Microsoft 申请
2. **WHQL / Attestation 签名**：`FSFilter` 类驱动不能用自签名上生产
3. **虚拟机一致性验证**：普通 `ReadFile` / `mmap` / Oplock 三组场景

### 与 V11 的关系（重要）

**V11 和 V12 不是替代关系，是并存**：

- **V11（`src/driver`）**：卷过滤，`SyncReadFill=1` 已验证 5.54x（`NO_BUFFERING` 负载）
- **V12（`src/minifilter`）**：文件系统过滤，目标是覆盖**普通 `ReadFile`**

**可以同时装吗？** **不建议** —— 两层缓存会重复占用内存（334 §8.9 的 R5），
且两者的失效/一致性协议不互通。**应当二选一。**

---

## §0.55 **自签名部署方案**（自用 + 朋友电脑，不对外发布）（2026-12-06 03:05）

完整文档 = `deliverables/337-self-signed-deployment-for-personal-use-2026-12-06.md`

### 用户的问题

> 这个东西只在我自己电脑和朋友电脑用，不会对外发布，应该不用申请什么签名吧？我全部自签名。

### 答案：**自签名完全够用，不需要向微软申请任何东西**

| 项 | 是否需要 |
|---|---|
| WHQL 签名 | ❌ 不需要（那是公开发行/Windows Update 分发用的） |
| Attestation 签名 | ❌ 不需要 |
| Microsoft 正式 Altitude | ❌ 不需要（`Altitude` 只是 `FltMgr` 的排序命名空间，测试值 `370030` 可用） |
| **自签名证书** | ✅ 需要（已有 `CN=RAMBoostFS Root`） |
| **`testsigning on`** | ✅ 需要 |
| **Secure Boot 关闭** | ⚠️ 取决于机器（开着则 `testsigning` 不生效） |

### **关键证据：你本机已经在这么跑了**

`TestSigned=1`（`rbdriver.c` 启动日志）+ `CN=RAMBoostFS Root` + **7 次部署 / 6 次蓝屏恢复 / 多次重启后驱动仍能加载**。
**自签名路径在你机器上已经走通**，剩下的是把流程复制到朋友电脑。

### 三个前提（缺一不可）

1. **`bcdedit /set testsigning on`** + 重启（桌面右下角出现「测试模式」水印属正常）
2. **证书进两个存储区**：
   ```
   certutil -addstore -f Root             RAMBoostFS_Root.cer
   certutil -addstore -f TrustedPublisher RAMBoostFS_Root.cer
   ```
   **两个都要** —— 少 `TrustedPublisher` 会报「发布者不受信任」
3. **Secure Boot 关闭**（`Confirm-SecureBootUEFI` 返回 `True` 时必须进 BIOS 关）

### 朋友电脑部署（337 §3 有完整步骤 + 错误码表）

```
1. bcdedit /set testsigning on
2. certutil 导入 Root + TrustedPublisher
3. 重启
4. pnputil /add-driver RAMBlockCache.inf /install
5. sc query RAMBlockCache   → 期望 RUNNING
```

**常见错误码**：`0x800B0109`（证书没进 Root）/ `0x800B010A`（没进 TrustedPublisher）/
`0xC0000428`（Secure Boot 还开着）/ `577`（签名与证书不匹配）。

### 风险（337 §4 诚实版）

| 风险 | 说明 |
|---|---|
| **Windows 大版本更新可能重置 `testsigning`** | 更新后需重跑 `bcdedit /set testsigning on` |
| **关 Secure Boot 有真实安全代价** | 只在自用/朋友个人机器上做 |
| **杀软可能拦截** | 360/火绒/Defender 会把无 WHQL 的内核驱动标记可疑，需加白名单 |
| **蓝屏无微软兜底** | 你今天体验了 6 次，朋友电脑上要提前告知 |
| **朋友电脑不要开回写** | 杀软环境不可控（R9） |

### **绝对不要做的事**

**不要拷 `.pfx`** —— 那是私钥，拷出去等于把签名权交出去。**只拷 `.cer`（公钥）。**

### 当前状态（337 §5）

| | V11（`src/driver`） | V12（`src/minifilter`） |
|---|---|---|
| 驱动 | 209,920 B / `0971aa26`（315 编译件，**未签名**） | 8 文件已入库，**从未编译** |
| 已部署 | **314 签名件 `9991E395`** | — |
| 可用能力 | **`SyncReadFill=1` + `NO_BUFFERING`：5.54x 已验证** | 目标覆盖普通 `ReadFile` |
| 待做 | 部署 315（封堵 `=2`/`CachePagingIo=1`/修 `grace`） | 需 WDK 环境编译 |

**V11 与 V12 二选一，不要同时装**（双层缓存重复占用内存）。

---

## §0.54 338 修复：V12 构建链接入 `build.ps1` + 朋友电脑自签名一键防呆部署（2026-12-06 03:05）

完整记录 = `deliverables/338-minifilter-build-and-friend-deploy-fix-2026-12-06.md`

- **构建链闭环**：`build/sources.manifest.json` 新增 `targets.minifilter`、`build/build.ps1` 新增 `-Target minifilter`，并修正 `src/minifilter/RAMBlockCacheFlt.vcxproj` 的 `src/core/` 文件清单。
- **防呆部署脚本**：新增 `deliverables/RB-friend-deploy.cmd` + `.ps1`（`.pfx` 拦截、Secure Boot 预检、V11/V12 互斥检查、双证书库导入、`testsigning` 修复、强制直写姿态）。

---

## §0.55 V12.1 全面优化：FastIo 零 IRP 命中 + 异步预读 + 16 路 L2 + 后台刷脏 + 路径过滤（2026-12-06 03:20）

完整说明与竞品对比 = `deliverables/339-v12-max-optimization-and-competitor-benchmark-2026-12-06.md`

- **FastIo 极速命中**：`rb_flt_io.c` 对 `<= 4KB` FastIo 读直接拷出并返回 `FLT_PREOP_COMPLETE`，省去 IRP 分配。
- **异步顺序预读**：新增 `src/minifilter/rb_flt_pref.c`，连续 2 次顺序读即异步预取 `512KB` 进 L1/L2。
- **16 路并行 L2**：`rb_flt_l2.c` 扩展至 16 分片锁 + `65536` 槽（`4 GB`）+ CRC32。
- **后台刷脏与路径过滤**：`rb_flt_main.c` 新增周期刷脏线程；`rb_flt_ctx.c` 在 `PostCreate` 原生过滤临时/元数据文件及 `ExcludePrefix`。

---

## §0.56 V12.2 极致迭代：per-CPU 计数 + 64KB FastIo + 跨重启 L2 + 低内存自动收缩 + V12 门禁（2026-12-06 03:30）

完整说明 = `deliverables/340-v12-2-enterprise-architecture-2026-12-06.md`

- **性能与并发**：64B 对齐 `CpuSlots[64]` 零伪共享；FastIo 零 IRP 命中扩至 `64 KB`；自适应预读 `256K -> 512K -> 1M`。
- **持久性与自适应**：L2 索引头 `'RBL2'` + 双 CRC32 跨重启持久化；接入 `\KernelObjects\LowMemoryCondition` 自动刷脏减半收缩。
- **定检门禁**：新增 `src/scripts/check_v12_minifilter_contract.py` 机器校验 V12 全部安全不变量与构建清单一致性。

---

## §0.57 **V12 首次编译：修了 6 处臆造 API，卡在 WDK 缺 FSFilter 头**（2026-12-06 03:35）

**这是 V12 minifilter 第一次真正进入 WDK 编译**（之前只有 Linux 沙箱的 `-fsyntax-only`）。

### 第一步：`rb_flt_main.c` 编译失败 —— 上游用了 3 个**不存在的 API**

| 上游写的 | `cache.h` 里实际的 | 处理 |
|---|---|---|
| `rb_engine_stats(eng, &st)` | **`rb_engine_get_stats(eng, rb_stats*)`**（`cache.h:138`） | 改名（2 处：`main.c:72` / `port.c:62`） |
| `rb_engine_cfg` | **`rb_config`**（`cache.h:73`） | 改名 |
| `ecfg.cb_ctx` | **`rb_config.user_ctx`**（`cache.h:85`） | 改名 |
| `rb_engine_set_budget(eng, n)` | **完全不存在**（只有 `rb_config.hard_limit` 字段，无运行时调整 API） | **3 处改为 `rb_engine_flush(eng, 1)`**（等效回收） |

**全部改动都带 `[FIX 2026-12-06 338-compile]` 标记。**

### 第二步：修完后仍失败 —— **环境缺头，不是代码问题**

```
rb_flt_main.c(95): error C2091: 函数返回函数   ← FLTAPI 未展开
```

**根因链**：

```
rb_flt_common.h  →  #include <fltKernel.h>
                      fltKernel.h:143  →  #include <fltUserStructures.h>   ← 这个文件不存在！
```

**证据（实测）**：

| 检查 | 结果 |
|---|---|
| NuGet WDK 包路径 | `.nuget/packages/microsoft.windows.wdk.x64/10.0.26100.6584/c` |
| `Include/10.0.26100.0/km/` 下的 flt 头 | **只有 `fltKernel.h` / `fltsafe.h`** |
| 全包搜 `fltUserStructures.h` | **0 命中** |
| 全包搜 `define FLTAPI` | **0 命中** |
| `um/` / `shared/` 下的 flt 头 | **0 命中** |

**结论**：**NuGet 的 `microsoft.windows.wdk.x64` 包被裁剪过，不含 FSFilter 完整头**
（`fltUserStructures.h` 缺失 ⇒ `FLTAPI` / `FLT_REGISTRATION` 等全部未定义）。

**这不是代码问题，是环境问题。** V11（`src/driver`）不受影响 —— 它不用 FSFilter 头，所以一直能编。

### 要编 V12 必须先做的一件事

**安装完整的 Windows Driver Kit**（不是 NuGet 包）：

- 下载 `Windows Driver Kit`（与 SDK `10.0.26100` 匹配）
- 安装时**勾选 "Windows Driver Kit" 完整组件**（含 FSFilter / minifilter 头）
- 安装后 `Include/<ver>/km/` 下应出现 `fltUserStructures.h`

**验证方法**（装完后）：

```powershell
Get-ChildItem ".nuget\packages\microsoft.windows.wdk.x64\*\c\Include\*\km" -Filter 'flt*' |
  Select-Object Name
# 期望看到：fltKernel.h / fltsafe.h / fltUserStructures.h
```

### 当前 V12 状态

| 项 | 值 |
|---|---|
| 代码 | 9 个 `.c/.h` + `.inf` + `.vcxproj`，**已修 6 处臆造 API** |
| 构建链 | `build.ps1 -Target minifilter` **已接入**（`Build-Minifilter`，链接 `fltmgr.lib`） |
| 编译 | **❌ 卡在缺 `fltUserStructures.h`** |
| 部署脚本 | `RB-friend-deploy.cmd/.ps1` 已就绪（私钥门 / SecureBoot 预检 / V11-V12 互斥 / testsigning 修复） |
| V11 | **完全不受影响**（哈希 `0971aa26` 未变） |

---

## §0.58 **V12 minifilter 首次编译成功**（2026-12-06 04:10）

**这是 V12 从「代码就绪，从未编译」到「真的产出 .sys」的第一步。**

```
BUILD OK
RAMBlockCacheFlt.sys | size=54272 | sha256=9688e1258c009e1b1ce1b3793671fb20e3344e9ef0e8f906e02e46c3833d63a2
```

**13 个源文件全部 `[ok]`**：`rb_flt_main` / `_io` / `_ctx` / `_port` / `_l2` / `_pref`
+ `core/cache.c` / `cache_stats` / `cache_read` / `cache_write` / `cache_flush` / `cache_evict` / `read_plan`。

### 编译前必须解决的环境前提

| 项 | 状态 |
|---|---|
| **完整 WDK（非 NuGet）** | ✅ **已装**（`winget install Microsoft.WindowsWDK.10.0.26100`）<br>`C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\km` 出现 |
| 关键头文件 | `km/fltKernel.h` / `shared/fltUserStructures.h` / `shared/ntstatus.h` **全部可见** |

**注意**：**NuGet 的 `microsoft.windows.wdk.x64` 包被裁剪**（缺 `fltUserStructures.h`），
但 `wdkRoot` 仍指向它 —— 现在能编是因为 **SDK 的 `shared` 补上了那些头**。
`build.ps1` 的 `INCLUDE` 组合是：`$sdkInc\shared;$sdkInc\ucrt;$wdkInc\km;$wdkInc\shared;$Msvc\include`。

### 修掉的 8 类问题（全部带 `[FIX 2026-12-06 338-compile]`）

| # | 问题 | 修法 |
|---|---|---|
| 1 | `rb_engine_stats` 不存在（`main.c:72` / `port.c:62`） | → **`rb_engine_get_stats`**（`cache.h:138`） |
| 2 | `rb_engine_cfg` 不存在 | → **`rb_config`**（`cache.h:73`） |
| 3 | `rb_config.cb_ctx` 不存在 | → **`rb_config.user_ctx`**（`cache.h:85`） |
| 4 | **`rb_engine_set_budget` 完全不存在**（3 处） | → **`rb_engine_flush(eng,1)`**（等效回收） |
| 5 | `FLTFL_CALLBACK_DATA_PAGING_IO` 不存在（2 处） | → **只保留 `IrpFlags & (IRP_PAGING_IO\|IRP_SYNCHRONOUS_PAGING_IO)`** |
| 6 | `rb_stream_invalidate` 不存在（2 处） | → **`rb_stream_invalidate_range`**（`cache.h:237`） |
| 7 | `rb_stream_view_begin/end` 不存在（`ctx.c:296/321`） | → **`rb_stream_set_view_mutating(s,1/0)`**（`cache_read.c:298`） |
| 8 | `RB_VERSION_PACKED` 不存在（`port.c:82`） | → **`(MAJOR<<24)\|(MINOR<<16)\|(PATCH<<8)`** |

**外加两处**：
- **`PsTerminateSystemThread` 不可用**（`fltKernel.h → ntifs.h` 定义 `_NTIFS_`，`ntddk.h` 整块被跳过，
  连带跳过 `#include <wdm.h>`）⇒ **删掉该调用**（线程函数返回即等价退出）
- **`RbFeatOnEvict` 未解析**（`cache.c:628` 空桩带 `!defined(RB_KERNEL_BUILD)` 守卫，
  而 minifilter 有 `RB_KERNEL_BUILD`）⇒ **`rb_flt_main.c` 提供等价空桩**

### 一处**我自己引入**的 bug（必须记下）

改 `rb_flt_main.c` 的 `rb_engine_set_budget` 时，`Edit` 的 `new_string` **多写了一个 `}`**，
导致 **`:94` 的 `}` 提前闭合了 `ThreadStart` 函数** ⇒ `:100` 的 `return;` 落到全局作用域 ⇒ `C2059`。
**教训**：替换"函数体 + 注释"时，`}` 的配对必须回读确认 —— 光看编译错误 `:95` 会误判成宏未定义。

### 还需要一个 define 才能编

**`sources.manifest.json` 的 `minifilter.compile.defines` 加了 `NTDDI_VERSION=0x0A000008`**：
`fltUserStructures.h:27` 的 `#if FLT_MGR_BASELINE` 依赖 `NTDDI_VERSION`，
未定义时 `FLTAPI`（`:33 #define FLTAPI NTAPI`）永远不生效。
**必须用数值而不是 `NTDDI_WIN10_VB`** —— 因为 `sdkddkver.h` 也被那个 `_NTIFS_` 跳过，宏本身不可用。

### 下一步

1. **签名** `RAMBlockCacheFlt.sys`（自签名即可，`337` 的三前提）
2. **`RAMBlockCacheFlt.inf` 安装**（测试 Altitude `370030`）
3. **虚拟机验证**：普通 `ReadFile` / `mmap` / Oplock 三组
4. **`SyncReadFill` 保持 0**：V12 是独立驱动，与 V11 的开关无关

### 仍存在的风险（未验证）

- **`.inf` 从未被 `InfVerif` / 实际安装验证过**
- **`RbFeatOnEvict` 空桩**意味着 **V12 不参与 core 的淘汰回调**（L2 晋升走 `RbFltL2Promote`，独立路径）
- **`SyncReadFill=2` 的硬边界在 V12 里是否真的被绕过** —— 这正是 minifilter 要解决的问题，
  但要等真机跑起来才知道（`FLT_PREOP_COMPLETE` 由 `FltMgr` 完成的路径与 V11 的 `IoCompleteRequest` 不同）

---

## §0.59 V12 签名：**必须提权**（私钥在 LocalMachine\My）（2026-12-06 16:40）

### 证书本身没问题

```
Get-ChildItem Cert:\LocalMachine\My | ? Thumbprint -eq DF1A0ADA…
  Subject       = CN=RAMBoostFS Root, O=RAMBoostFS, C=CN
  NotAfter      = 2126/10/10
  HasPrivateKey = True
  EKU           = 代码签名 (1.3.6.1.5.5.7.3.3)
```

**私钥在机器证书库里，不需要 `.pfx`。**

### 但非管理员签不了 —— 两种工具都失败，原因同一个

| 工具 | 结果 |
|---|---|
| `signtool sign /sha1 …/s My /sm` | `Error: No certificates were found that met all the given criteria` |
| `Set-AuthenticodeSignature -Certificate $cert` | `UnknownError: 没有为存储或对象指定提供程序` |

**根因**：**`LocalMachine\My` 的私钥，非提升进程读不到**。
`signtool` 表现为"找不到证书"（它静默跳过私钥不可用的项），
`Set-AuthenticodeSignature` 表现为"没有 provider"（CAPI 拿不到 KSP）。

**这不是脚本写法问题** —— 我先试了 `/a`→去 `/a`、`/sm`、`/s My`、PowerShell 原生 API，全部同一结果。

### 解法：`deliverables/RB-sign-v12.cmd`（自提权）

```
双击 → 一次 UAC → signtool sign /fd sha256 /sha1 DF1A0ADA… /s My /sm
     → signtool verify /pa /v
     → Get-AuthenticodeSignature 复核
```

**纯 ASCII / 66 CRLF / 2,513 B**。路径用 `%~dp0..\src\minifilter\x64\Release\RAMBlockCacheFlt.sys`
（**不把中文路径写进 `.cmd`**）。

### 签名前的当前状态（干净基线）

| 项 | 值 |
|---|---|
| boot | 2026-12-06 16:31:05 |
| `CachePagingIo` / `SyncReadFill` | **0 / 0** |
| `BootFailCount` / `FilterArmed` | **0 / 0** |
| 已部署 V11 | **`9991E395` / 211,680 B**（314，签名件） |
| 待签 V12 | **`9688e125` / 54,272 B**（**未签名**） |
| `testsigning` | **True** |
| `Trusted Root` 有 RAMBoostFS | **True** |

### 签名之后的下一步（未做）

1. **`RAMBlockCacheFlt.inf` 安装**（测试 Altitude `370030`）—— **`.inf` 从未被 `InfVerif` 或实际安装验证过**
2. **虚拟机验证** `ReadFile` / `mmap` / Oplock
3. **V11 与 V12 互斥**：装 V12 前必须先卸 V11（两套都挂文件系统会重复缓存，
   且 `RB-friend-deploy` 已实现互斥检查）

---

## §1 当前任务与进度

| 子任务 | 状态 | 验收判据 | 证据 |
|---|---|---|---|
| **Setup 打包 + 签名交付** | ✅ done | 签名 Valid + payload 全 Valid + 内置驱动 = 部署锚点 | §3 第 1–2 行 |
| **缺陷修复：GUI 预检补 Secure Boot** | ✅ done | 安装前拦截并给 BIOS 指引 | §4 D-01 |
| **缺陷修复：引擎版本串去硬编码** | ✅ done | 二进制内 `V10.2` 计数 0 | §4 D-02 |
| **防再犯：payload 签名闸** | ✅ done | 未签名件即 `throw` | §4 D-03 |
| **目标机安装失败定位** | 🟡 doing | 那台机器能装上 | 诊断包就绪（§2 第 2 步），**未验证** |
| **`0x7F` 原始触发负载** | ⬜ todo | 原始负载形状下零 BugCheck | 低 IO 版仅覆盖 1/7 数据量 |
| **测试态收尾（`ResumeLetters=D`）** | ⬜ todo | `vols` 无 accelerated 卷 | 脚本已就绪未执行 |
| 安装器 payload 入 git | ⛔ 不做 | — | `.gitignore:74` 排除，构建产物 |
| `0x7F` 长时观测（分钟级→小时级） | ⬜ todo | 连续 ≥6 h 零 dump | 依赖原始负载先跑 |

---

## §2 下一步（可直接执行）

### 第 1 步 —— 目标机用新包重装（最高优先级）

把 `dist\RAMBlockCache-Setup.exe`（`e5376f50…` / 279,057,752 B）拷到那台机器重装。

**新版会在安装开始前拦下 Secure Boot 场景**（旧版只报「引擎退出码 1」）：
- 若预检报「Secure Boot 已开启」→ BIOS/UEFI 关闭 Secure Boot → 重装
- 若预检通过但仍失败 → 跑下面的诊断包，一次输出 9 节判定

### 第 2 步 —— 诊断包（只在仍失败时用）

`deliverables\RB-install-diag.cmd` + 同目录 `RB-install-diag.ps1`，**两个文件一起**拷到目标机，
双击 → 一次 UAC。只读，不改任何东西。输出 9 节：Secure Boot / testsigning / 旧驱动 /
UpperFilters / 安全软件 / 安装目录 / **setup 日志尾部** / 自动判定。

用 PowerShell 原生读取，**不依赖 `sc.exe` / `reg.exe` / `bcdedit`**（360 与企业策略常拦这些）。
从任意目录调用都能找到 `.ps1`（`pushd "%~dp0"`，已验证）。

### 第 3 步 —— 测试态收尾（本机，与安装无关）

```powershell
# 双击，一次 UAC
deliverables\RB-7f-cleanup.cmd
```
预期 `[PASS] test-state restored`：`D:` 不再 attached、`FilterArmed=0`。
`detach` 会经 `RbResumeTrack(letter, FALSE)`（`rbattach.c:1321`）**自动清 `ResumeLetters`**，
无需手工改注册表。

收尾闭环验证（跑完再跑一次巡检应为 `FAIL=0`）：
```powershell
& 'C:\Program Files\PowerShell\7\pwsh.exe' -File 'C:\Users\Public\o9\o9_watch.ps1' -ZeroAttachedExpected
```

### 第 4 步 —— `0x7F` 原始触发负载（唯一能改口径的动作）

当前口径是「低 IO（128 MB×2）+ D 已 attach + 写流量 100% 穿过过滤器 ⇒ 未复现」。
要升级口径必须跑**原始形状**：删 901 MB + 同量级复制 ×2 轮。工具：
```powershell
# 双击；默认 900 MB×2 轮（≈3.6 GB），这是原始触发量级
deliverables\RB-write-load.cmd
```
预期前置：`FilterArmed=1`（脚本内 `-ArmFirst` 会设）+ `attach D` 成功（`-AttachFirst` 回读
`attached=1 AND bound=1`，否则 fail-closed）。

---

## §3 已验证的事实（带证据来源）

| # | 事实 | 值 | 证据来源 |
|---|---|---|---|
| 1 | Setup 安装包 | **279,057,752 B** / sha256 `e5376f50b08f383eb5df60e4d135cf4bfaf2d0e7cb966be1358ec25fd3039764` / **Valid** / `CN=RAMBoostFS Root` | `Get-FileHash` + `Get-AuthenticodeSignature`（2026-11-30 01:06 实测） |
| 2 | payload 四件签名 | `ramboostsetup` 187,104 / `ramboostctl` 214,752 / `rbfeatctl` 163,040 / `RAMBlockCache.sys` 210,248 —— **全 Valid** | 同上；签名闸输出 `[ok] payload signature gate: 4 binaries all Valid` |
| 3 | 部署锚点（未被签名步骤污染） | `dist` = `System32` = **210,248 B / `82b2a89bff5d1dcf…`** | `Get-FileHash` 双份实测；`dist\RAMBlockCache.sys.sha256` sidecar；`deploy.ps1:42` / `verify_deploy_signature.ps1` 两处 `$DefaultExpectedSha256` 同值 |
| 4 | 全门禁 | **ALL GATES PASS**（0 fail / 0 warn） | `build\build.ps1 -Target gates` EXIT=0；`anchor dist sys .sha256 sidecar: 82b2a89b…` |
| 5 | `0x7F` 低 IO 负载结果 | `P4=PASS`（`dWrite=0.50 GB / expected 0.50 GB = 100%`，写请求 `4→644`）/ `crash=False` / dump 5 份未变 | `deliverables\design\logs\RB-write-load_20261128_230820.log:491/:497/:498` |
| 6 | 该次负载**有效**（不是空跑） | `D: accelerated (none)`；首跑是 `bypass (user-disabled)` | 同日志 `:286`；首跑日志 `RB-write-load_20261128_224052.log:272` |
| 7 | 提权观测 | `PASS=15 / FAIL=0 / NO-CHANNEL=7` | `deliverables\RB-b2-postboot-20261128-220600.txt` |
| 8 | 现场注册表姿态 | `Flags=0` / `WriteBack=0` / `CachePagingIo=0` / `BlockSize=4096` / `DeploySeq=Ack=62` / `BootFailCount=0` / `FilterArmed=0` | 2026-11-30 20:3x 实测 |
| 9 | 引擎版本串修复已进产物 | `installer %hs` UTF-16 ×1；`V10.5.0 Build 19` ×2；**`V10.2` ×0** | 二进制字符串扫描 `dist\RAMBlockCache-Setup.exe` |
| 10 | Secure Boot 预检已进产物 | `Secure Boot 已开启` ×1 / `[precheck] Secure Boot` ×4 / `UEFISecureBootEnabled` ×7 | `RAMBlockCache-Setup.dll`（UTF-16 字符串堆）；Setup.exe 为 single-file 压缩，中文串搜不到属正常 |
| 11 | 巡检已续期 | 每日 09:30，`validFrom=2026-11-28` / `validUntil=2026-12-12` | 自动化 `d7ac4ec2-…` |
| 12 | 巡检反向门 | `-ZeroAttachedExpected`：attached 空才 PASS，任何卷 attach 反而 FAIL | `C:\Users\Public\o9\o9_watch.ps1`（不在仓库）sha256 `79f9e3e6…`；离线正反例 6/6 + 真实巡检实证 `FAIL=3` |

---

## §4 本轮发现（位置 + 是否已修）

| 编号 | 位置 `file:line` | 缺陷 | 状态 |
|---|---|---|---|
| **D-01** | `InstallerViewModel.cs` precheck（原无 Secure Boot 项） | GUI 预检不查 Secure Boot，用户在开启 Secure Boot 的机器上**必然**安装失败却只看到「引擎退出码 1」；`FixSteps` 还错误地固定写「请清理目标盘空间」 | ✅ 已修（新增第 ④ 项读 `UEFISecureBootEnabled`；`FixSteps` 改为按项提示） |
| **D-02** | `ramboostsetup.c:49` / 原 `:974` | 引擎 banner 硬编码 `V10.2`，与实际 `10.4.1.19` / 发布名 `V10.5.0 Build 19` 全不一致，误导排查 | ✅ 已修（`#include "../common/version.h"`，改 `%hs (machine %hs)`） |
| **D-03** | `build_setup.ps1`（publish 前无校验） | 先打包后签名 ⇒ payload 抓到未签名 `ramboostsetup.exe`（184,832 B / NotSigned）；**同一顺序错误发生两次** | ✅ 已修 + **加闸**：payload 内 `.exe/.sys` 任一非 Valid 即 `throw`；逃生口 `-AllowUnsignedPayload` |
| **D-04** | `sign_all.cmd:53` | `%ROOT%dist\…`（`ROOT=src\`）⇒ 安装包永远 skip | ✅ 已修（`%ROOT%\..\dist\…`） |
| **D-05** | `sign_all.cmd:73` | `verify /v /all` 对自签根必然 `root not trusted` **假阴性**；签名其实成功 | ✅ 已修（`/pa`，与 `sign_driver.ps1:289` 一致） |
| **D-06** | `build_setup.ps1:235` | README 锚点正则只认双引号，而 `deploy.ps1:42` 用单引号写 hash ⇒ 匹配为空 ⇒ 打包失败 | ✅ 已修（`['"]?`） |
| **D-07** | `sign_all.cmd:32-35` | 版本号提取 `findstr /b` 的尾空格在 `for /f ('...')` 内被二次解析破坏，四个变量全取到 `RB_VERSION_WSTRING` 行 | ✅ 已修（`findstr /r /c:"^#define … [0-9][0-9]*"`） |
| **D-08** | `RB-install-diag.cmd`（本轮新写） | 首版无 `pushd "%~dp0"`，从非脚本目录调用找不到 `.ps1` | ✅ 已修（实测从 `C:\` 调用通过） |
| **D-09** | `RB-write-load.ps1` `-AttachFirst`（本轮新写） | 首版回读用空字符串判据，`vols` 输出为空时「不匹配 bypass」⇒ **假放行** | ✅ 已修（要求 `attached=1 AND bound=1 AND not bypass`，空也 fail-closed） |

**顺序纪律（写死，已因违反付出两次代价）**：
**编译 → 签用户态 exe → `build_setup`（payload 取已签件）→ 签 Setup 外壳**。

---

## §5 红线与禁止项

本阶段仍全部有效（`AGENTS.md` §3 的 R1–R10）：

| # | 红线 | 本阶段特别注意 |
|---|---|---|
| R1 | 不提交 git，直到用户明确说提交 | 本轮用户已明确授权推送 |
| R2 | 绝不部署未签名 / 未锚定的 `.sys` | Setup 内嵌驱动必须 = `82b2a89b…` |
| R3 | 默认直写 `Features\Flags=0` | 现场实测 0 |
| R4 | WBCOAL 不得启用 | 未触碰 |
| R5 | L2 与 WBCOAL 不可同时为 1 | 未触碰 |
| R6 | BlockSize 白名单，131072 永久禁用 | 现场 4096 |
| R7 | 没有触发证据不算验证 | `0x7F` 只能写「未复现」 |
| R8 | 一次部署只弹一次 UAC、只重启一次 | — |
| R9 | 杀软在场不开回写 | 目标机有 360 时尤其注意 |
| R10 | 不扩大范围 | 本轮只动安装器 / 签名链 |

**额外禁止**：
- ❌ 不要为「让安装通过」而关掉 Secure Boot 之外的系统安全项（Defender / 驱动签名强制）
- ❌ 不要在目标机上把 `testsigning` 之外的 BCD 项改成非默认值
- ❌ 不要手工 `reg add` 改 `UpperFilters`（走 `ramboostsetup.exe` 的 fail-closed 路径）
- ❌ 不要把 `src\driver\x64\Release\RAMBlockCache.sys`（204,512 B / `94ace666…`）当部署件——
  它与 `dist` 的 `82b2a89b…` 是同一份未签名构建的两种签名增量，**部署只认 `dist`**

---

## §6 环境与工具链

| 项 | 值 |
|---|---|
| 仓库根 | `C:\Users\陈\Desktop\RAMBlockCache-V10.4.3-build19-源码包` |
| PowerShell | `C:\Program Files\PowerShell\7\pwsh.exe`（7.6.x；**不要用 5.1 跑构建**） |
| 构建入口 | `build\build.ps1 -Target {driver\|core\|core-asan\|ctl\|web\|setup\|ui\|gates}` |
| 打包入口 | `src\scripts\build_setup.ps1`（产物 `dist\RAMBlockCache-Setup.exe`） |
| 签名入口 | `src\sign_all.cmd`（自提权，一次 UAC，六目标） |
| 部署入口 | `src\scripts\deploy.ps1`（或 `RB-sign-deploy-150.ps1` 一体化） |
| signtool | `C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\signtool.exe` |
| 自签根 | `CN=RAMBoostFS Root` / thumbprint `DF1A0ADA2F2CD6E5778EA937C079CB0A035BA431` / 至 2126-10-10 |
| 版本单一事实源 | `src\common\version.h`：机器 `10.4.1.19`，发布名 `V10.5.0 Build 19` |
| 巡检脚本 | `C:\Users\Public\o9\o9_watch.ps1`（**不在仓库**，sha256 `79f9e3e6…`） |
| 安装日志 | `%ProgramData%\RAMBlockCache\logs\setup-<YYYYMMDD>.log` |

**已知坑**：
- `sign_all.cmd` 在 `src\` 下，`%ROOT%` = `src\`；引用仓库根要走 `%ROOT%\..\`
- `build_setup.ps1` 的 G8 闸只比对 `src\driver`、`src\core` 的 `.c/.h`；改 `src\setup` 不触发
- `payload/` 被 `.gitignore:74` 排除，是构建产物，不入库
- Setup.exe 是 single-file 压缩包，直接搜中文字符串会漏；要在 publish 出的 DLL 里搜
- Git Bash 下 `grep -F "--xxx"` 会被当选项，要写 `grep -F -- "--xxx"`
- 沙箱代理 `127.0.0.1:55538` 偶发 502 / schannel 断连；`git push` 失败**不是**代码问题

---

## §7 未闭环项

| # | 项 | 影响 | 下一步 |
|---|---|---|---|
| 1 | **目标机安装未验证** | 不知道 `0x7F`/Secure Boot/360 哪个是真因 | 用 `e5376f50…` 重装；仍失败跑诊断包 |
| 2 | **`0x7F` 原始触发负载未跑** | 口径只能停在「低 IO 未复现」 | `RB-write-load.cmd`（900 MB×2） |
| 3 | `ResumeLetters=D` 残留 | 开机会自动 attach D（与部署默认 `AutoAttach=0` 不一致） | `RB-7f-cleanup.cmd` |
| 4 | 安装器 payload 不入库 | 换机器 clone 后需先跑 `build_setup.ps1` | 文档已记录，无需动作 |
| 5 | `sign_all` 无时间戳 | 证书过期后签名失效（本证书至 2126，实际无风险） | 记录备查 |
| 6 | `RB-write-load.ps1` 的 `P5` 判据与 `-ArmFirst` 冲突 | 武装后 `P5` 必 FAIL（`rc=3`），属预期 | 若要消除，需让 P5 接受 `FilterArmed=1` |
| 7 | 观察期巡检只到 2026-12-12 | 到期后无人看守 | 到期前续期或改判据 |
| 8 | `src\driver\x64\Release\*.sys`（`94ace666…`）≠ `dist`（`82b2a89b…`） | 易被误当部署件 | 部署只认 `dist`（见 §5） |
| **9** | **V11 覆盖后 web 侧 14 个 TS 错误** | `tsc --noEmit` 不通过 ⇒ `npm run build` 失败 | 接线：`App.tsx` 去掉 `LiquidGlassFilter`/`useLiquidWave`、改 `useNativeGlassSync` 调用形态；处理 4 个 V10 遗留测试 |
| **10** | **V11 覆盖后 3 处构建链断裂** | `build -Target ui` / `typecheck:bridge` / `npm run bridge` 必失败 | 改 `build\RAMBlockCache.sln`（移除 controller 两项目）或恢复项目；改 `tsconfig.bridge.json` include；改 `package.json` 的 `bridge` 脚本 |
| **11** | **`appWiring.contract.test.ts` W1–W3 绑定 V10 API** | 与 V11 新签名冲突，测试必红 | 按 V11 契约重写或删除该契约文件 |
| **12** | **`src\host-native\` 与 `src\bridge-daemon\` 未登记进构建** | `build\build.ps1` 不会编译它们 | 按 `INTEGRATION_ANCHORS.md` §2.3 登记 `build\sources.manifest.json`，或走 `setup\Build-OfflineInstallerBundle.ps1` |
| **13** | ~~`_legacy_quarantine_v10_*` 未被 gitignore~~ | — | ✅ **已处理（2026-11-30 21:49）**：`.gitignore:111` 加规则 + 目录已删（85 源码在 HEAD 可恢复，1,445 个 bin/obj 产物已清） |

---

## §8 本轮变更清单（11-29 01:1x → 11-30 20:3x）

| 文件 | 动作 | 说明 |
|---|---|---|
| `src\setup\ramboostsetup.c` | 改 | `+version.h` include；banner 去硬编码 |
| `src\ui\installer\...\ViewModels\InstallerViewModel.cs` | 改 | precheck 第 ④ 项 Secure Boot；`FixSteps` 文案 |
| `src\scripts\build_setup.ps1` | 改 | 锚点正则兼容单引号；新增 payload 签名闸 |
| `src\sign_all.cmd` | 改 | INSTALLER 路径 / `verify /pa` / controller 路径 / 版本提取正则 |
| `src\setup\ramboostsetup.exe` | 重编+签 | 187,104 B / Valid |
| `deliverables\RB-install-diag.cmd` + `.ps1` | 新增 | 只读安装诊断包（9 节 + 自动判定） |
| `deliverables\RB-7f-armed-load.cmd` | 新增 | 一次 UAC：武装 + attach D + 128 MB×2 负载 |
| `deliverables\RB-7f-cleanup.cmd` + `.ps1` | 新增 | 收尾：detach D + `FilterArmed=0` |
| `deliverables\RB-b2-observe-elevated.cmd` | 新增 | 一次 UAC 跑只读观测 |
| `C:\Users\Public\o9\o9_watch.ps1` | 改（**不在仓库**） | 新增 `-ZeroAttachedExpected` 反向门 |
| `dist\RAMBlockCache-Setup.exe` | 重打包+签 | `e5376f50…` / 279,057,752 B |
| `README.md` | 改 | Setup 锚点同步 `e5376f50…` |
| 自动化 `d7ac4ec2-…` | 续期 | `validUntil` 11-16 → 12-12 |
