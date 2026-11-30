# HANDOVER-CURRENT — 活交接（任何时刻都是当前真相）

> 本文件是**活文件**：每完成一个可验证步骤就原地更新，不攒到最后。
> 上下文被压缩时，接手人只读本文件 + `AGENTS.md` 即可继续，无需历史对话。
>
> **上一版完整快照** = `deliverables/307-handover-2026-11-30.md`（279,115 B / sha256 `5131e3d3…`，
> 内含 11-22 → 11-30 全部时间倒序段与旧 §0–§7，需追溯历史时读它）。
>
> **下一个可用编号 = 309**

---

## §0 一句话状态

**⚠ 2026-11-30 21:42 起仓库已执行 V11.0 完整覆盖（详见 §0.5）：38/38 文件落地、SHA256 全验、4 项 V10 遗留已隔离；当前 web 侧 14 个 TS 错误 + 3 处构建链断裂（sln / tsconfig.bridge / package.json bridge 脚本）属**预期接线缺口，未修**，未提交。**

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
