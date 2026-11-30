# 308 · V11.0 覆盖后集成问题清单（只诊断，不修改）

- 日期：2026-11-30
- 范围：`RAMBlockCache_V11_0_Complete_Override_Package-v2.zip` 覆盖后的仓库状态
- 纪律：**本文只记录问题与证据，未修改任何源码/配置**（除已完成的覆盖动作本身）
- 复现环境：Windows 11 26300 / pwsh 7.6 / Node 27 / Rust 1.100 / MSVC 14.51 / **无 cmake**

---

## 0. 摘要

V11.0 覆盖包本身是**完整且自洽**的：38 文件 / 162,145 B，`SHA256SUMS.txt` 37 条全验通过，
V11 的 38 个文件对仓库编码契约零违规，包自带迁移脚本按设计完成了 4 项 V10 遗留隔离。

但覆盖后仓库处于**不可构建**状态，且存在**两套功能重叠的并行实现**。本文列出 16 项，按阻断程度分级。

根因可归为三类：

| 类别 | 说明 | 条目 |
|---|---|---|
| **接线缺口** | V11 移除了 V10 模块，但引用方/配置/测试未随之更新 | P0-1..P0-5、P1-4、P1-5、P3-1 |
| **架构并存** | V11 新增实现未清理或未替代 V10 同类实现 | P1-1..P1-3 |
| **环境/运行时** | 缺少构建依赖，端口与自启存在冲突 | P0-6、P2-1..P2-3、P3-2、P3-3、P3-4 |

---

## P0 · 阻断（不处理则构建/门禁必然失败）

### P0-1 · Web 主项目 14 个 TypeScript 错误

命令：`cd src/ui/web && ./node_modules/.bin/tsc --noEmit`
结果：**14 errors**

| 位置 | 错误 |
|---|---|
| `src/app/App.tsx:13` | TS2307 `Cannot find module '../components/LiquidGlassFilter'` |
| `src/app/App.tsx:15` | TS2307 `Cannot find module '../hooks/useLiquidWave'` |
| `src/app/App.tsx:61` | TS2345 实参 `RefObject<HTMLDivElement \| null>` 不能赋给 `string`（V11 新签名 `useNativeGlassSync(containerSelector, onPolarityChange)`） |
| `src/components/LiquidGlassFilter.test.tsx:4` | TS2307 模块缺失 |
| `src/hooks/useLiquidWave.coupling.test.tsx:13` | TS2307 模块缺失 |
| `src/hooks/useLiquidWave.coupling.test.tsx:227/252` | TS2339 `__RBC_WAVE_PERF__` 不存在于 `Window` |
| `src/hooks/useLiquidWave.retreat.test.tsx:24` | TS2307 模块缺失 |
| `src/hooks/useLiquidWave.retreat.test.tsx:168` | TS2339 同上 |
| `src/hooks/useLiquidWave.test.ts:5` | TS2307 模块缺失 |
| `src/hooks/useLiquidWave.test.ts:167` | TS2339 同上 |
| `src/hooks/useNativeGlassSync.test.ts:66` | TS2345 `RefObject<HTMLElement \| null>` 不能赋给 `string` |
| `src/lib/liquidWaveVisualContract.test.ts:29` | TS2307 模块缺失 |
| `src/lib/liquidWaveVisualContract.test.ts:440` | TS2339 同上 |

性质：V11 的 `useNativeGlassSync` 是**架构替换**（前端只发 `RBC_GLASS_ROI_SYNC`、收 `RBC_APCA_POLARITY`；
渲染移交 C++ 原生层，见 `INTEGRATION_ANCHORS.md` §1），因此 V10 的 CPU 水波（`useLiquidWave`）与
SVG filter（`LiquidGlassFilter`）连同其测试一并失去对象。**不是 V11 的缺陷，是接线未做。**

### P0-2 · `check_proto_sync.py` FAIL 32 条（全门禁红）

命令：`build\build.ps1 -Target gates` → `result: FAIL (32 fail, 0 warn)`，`gates rc=1`

失败项全部指向已隔离的 V10 文件：

```
[FAIL] Models.cs ↔ RB_EVENT_LIST 镜像（期望类型 RbEventListNative）
[FAIL] DriverService.cs ↔ RB_STATS2 镜像（期望类型 RbStats2Native）
[FAIL] DriverService.cs ↔ RB2_VOLSTATUS_LIST 镜像（期望类型 RbVolStatusListNative）
[FAIL] 缺桥接源 ui/web/bridge/server/index.ts
[FAIL] 缺桥接源 ui/web/bridge/server/log-sink.ts
[FAIL] 缺版本联动文件 ui\controller\RAMBlockCache.Controller\Version.cs
[FAIL] DriverService.ExpectedDriverVer=缺失 != 规则值 1.1 Build19（version.h BUILD=19）
[FAIL] 缺 VOLSTATUS UI 文案源 ui\controller\RAMBlockCache.Controller\Models\RbFeature.cs
[FAIL] UI VolReasonText 缺少 reason 6 / 7 / 8 / 9 / 10
（其余为上述缺文件的派生项，共 32 条）
```

对照：同一轮 `check_ps_syntax` **PASS**（files=96 / cmd_files=60 / fail=0），
Gate22 **PASS**（`max=307 next=308`）。**红只红在 proto-sync 这一条链。**

### P0-3 · `build\RAMBlockCache.sln` 引用已隔离项目

```
build\RAMBlockCache.sln:6  RAMBlockCache.Controller       -> ..\src\ui\controller\RAMBlockCache.Controller\RAMBlockCache.Controller.csproj
build\RAMBlockCache.sln:8  RAMBlockCache.Controller.Tests -> ..\src\ui\controller\RAMBlockCache.Controller.Tests\...
```
两个 csproj 已随 `src/ui/controller/RAMBlockCache.Controller` 隔离（Move 至隔离目录后整目录被删）。
⇒ `build\build.ps1 -Target ui` 必然失败。

### P0-4 · `tsconfig.bridge.json` 的 include 已空

```
src/ui/web/tsconfig.bridge.json  include = ["bridge/server", "bridge/bridge-env.d.ts"]
```
`bridge/server` 已隔离 ⇒ `npm run typecheck:bridge` 报「no inputs were found」。

### P0-5 · `package.json` 的 bridge 脚本失效

```
src/ui/web/package.json  "bridge": "node bridge/server/index.ts"
                          "bridge:pretty": "node bridge/server/index.ts | pino-pretty"
                          "build": "tsc --noEmit && tsc -p tsconfig.bridge.json && vite build"
```
三个脚本都引用已隔离路径；`build` 还叠了 P0-1 + P0-4。

### P0-6 · V11 原生宿主缺构建依赖（本机无法构建）

```
src/host-native/CMakeLists.txt:1   cmake_minimum_required(VERSION 3.26)
src/host-native/CMakeLists.txt:14  WEBVIEW2_SDK_DIR = ${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2
```
实测：

| 依赖 | 状态 |
|---|---|
| `cmake` | ❌ **未安装** |
| `src/host-native/third_party/webview2` | ❌ **不存在**（`target_link_libraries` 会失败） |
| `fxc.exe`（编译 HLSL→.cso） | ✅ `C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\fxc.exe` |
| MSVC `cl.exe` | ✅ 14.51.36231 |

对比：V10 的 `src/ui/native-host/` 走 MSVC 直编（manifest `native-host` target），**不需要 cmake**。

---

## P1 · 架构并存（不阻断编译，但决定后续走向）

### P1-1 · 两套原生宿主并存，且有同名文件

| | V10（已登记） | V11（未登记） |
|---|---|---|
| 路径 | `src/ui/native-host/` | `src/host-native/` |
| 文件数 | 24 | 21 |
| 构建 | MSVC 直编，manifest `native-host` target | CMake ≥3.26 + WebView2 SDK |
| 着色器 | 2（`apca_reduce.hlsl`、`liquid_glass_core.hlsl`） | 5（`apca_reduce`、`blur_lds_1d`、`dual_kawase`、`liquid_glass`、`wave_sim`） |
| 核心源 | `d3d_renderer.cpp`、`glass_window.cpp`、`desktop_capture.cpp` | `dcomp_compositor.cpp`、`glass_renderer.cpp`、`webview_host.cpp`、`spring_solver.cpp`、`hdr_calibration.cpp`、`driver_bridge_client.cpp` |

**重名文件**：`desktop_capture.cpp`、`apca_reduce.hlsl` 两边都有且内容不同。
迁移脚本的 `$legacyTargets` 只列了 4 项，**未包含 `src/ui/native-host/`** ⇒ 两套并存。

### P1-2 · 两套安装链并存

| | V10 | V11 |
|---|---|---|
| 入口 | `src\scripts\build_setup.ps1` → `dist\RAMBlockCache-Setup.exe` | `setup\Build-OfflineInstallerBundle.ps1` / `setup\OneClick_Install.cmd` |
| 驱动安装 | 走 `src\setup\ramboostsetup.exe`（验签+根证书+testsigning+UpperFilters+boot_guard 三件套） | **不装驱动** |
| 当前状态 | 已签名 `e5376f50…` / 279,057,752 B / Valid | 未构建 |

### P1-3 · V11 安装器不安装驱动（功能差异）

`setup/Install-RAMBlockCache.ps1:241`：
```
INFO  "No driver\ payload present in package; running in user-mode / standby ready mode."
```
⇒ V11 安装器只部署用户态（host + daemon），**不带内核驱动安装**。若目标机需要加速功能，
仍必须走 V10 的 `ramboostsetup.exe` 链（或另有未提供的驱动 payload 目录）。

### P1-4 · V11 驱动头文件未被任何源码引用

```
grep -rn "rb_v11_" src/driver/*.c src/driver/*.h src/core/*.c   -> 0 命中
```
两个头（`rb_v11_l2_checkpoint.h`、`rb_v11_bootguard_fsm.h`）只依赖 `<stdint.h>` / `<stddef.h>`，自包含良好，
但**尚未被 `rbL2.c` / `rbdriver.c` include**。`INTEGRATION_ANCHORS.md` §2.1/§2.2 明确这是「先本地核对再接线」项。

### P1-5 · V11 前端样式未被引用

```
grep -rn "liquid-glass-v11" src/ui/web/src   -> 0 命中
```
`src/ui/web/src/styles/liquid-glass-v11.css` 是纯新增，未 import。

---

## P2 · 运行时风险

### P2-1 · 5199 端口已被现存 node 占用，V11 Rust daemon 会 panic

实测：`Get-NetTCPConnection -LocalPort 5199 -State Listen` → **PID 20320 `node.exe`**（启动于 11-30 20:18:23）。

V11 daemon 的绑定写法（`src/bridge-daemon/src/main.rs:318`）：
```rust
let listener = TcpListener::bind("127.0.0.1:5199")
    .expect("Failed to bind 127.0.0.1:5199 for RAMBlockCache V11 native daemon");
```
`.expect()` ⇒ **端口被占时直接 panic 退出**，不是 graceful 重试。

**待查**：该 node 进程的 `CommandLine` 读取为空（权限），未确认其自启来源；
HKCU/HKLM `Run` 与启动文件夹均无对应项，3 个 `RAMBoost*`/`RAMBlockCacheBridge` 计划任务**均不存在**。

### P2-2 · `bridge_keeper.ps1` 仍指向已隔离路径

```
src/scripts/bridge_keeper.ps1:13  $node  = 'C:\Users\陈\.workbuddy\binaries\node\versions\node-v27.../node.exe'
src/scripts/bridge_keeper.ps1:20  $entry = Join-Path $web 'bridge\server\index.ts'
src/scripts/bridge_keeper.ps1:23  if (-not (Test-Path $node)) { FATAL ...; exit 1 }
```
`bridge\server` 已隔离 ⇒ 若该 keeper 被拉起，`$entry` 不存在，桥接无法恢复。
（注：它只检查 `$node` 存在性，未检查 `$entry`，**失败会表现为静默不监听而非显式报错**。）

### P2-3 · V11 离线安装包缺 redist

```
setup/Install-RAMBlockCache.ps1:107  $offlineSetup = Join-Path $ScriptDir "redist\MicrosoftEdgeWebview2Setup.exe"
setup/Install-RAMBlockCache.ps1:134  $offlineVc   = Join-Path $ScriptDir "redist\vc_redist.x64.exe"
```
实测 `setup/redist/` **目录不存在**、两个离线安装包均缺失 ⇒ 只能回退在线下载（需 TLS 1.2 出网）。

---

## P3 · 一致性与治理

### P3-1 · `appWiring.contract.test.ts` 绑定 V10 API

```
src/ui/web/src/app/appWiring.contract.test.ts:39  要求 App.tsx 有 useNativeGlassSync(rootRef)
src/ui/web/src/app/appWiring.contract.test.ts:8   注释里写死 "useNativeGlassSync.ts 9,670 B"
src/ui/web/src/app/appWiring.contract.test.ts:66  要求 sync 源含 'd3d11-dcomp' 与 'rbc-host-dcomp'
```
V11 新实现：签名 `(containerSelector, onPolarityChange)`，全文**不含** `d3d11-dcomp` / `rbc-host-dcomp`。
⇒ W1/W2/W3 三条契约判据全部与 V11 不符。

### P3-2 · V11 新代码未登记进构建

`build/sources.manifest.json` 现有 targets：`driver` / `core` / `ctl` / `setup` / `ui` / `web` / `setupPackage` / `native-host`
其中 `native-host` 指向 **V10** 的 `src/ui/native-host/src`。
V11 的 `src/host-native/`（CMake）与 `src/bridge-daemon/`（Cargo）**均未登记** ⇒ `build.ps1` 不会构建它们。

### P3-3 · V11 引入的三份文档未纳入编号体系

根目录新增 `INTEGRATION_ANCHORS.md` / `ITERATION_10_CHANGELOG.md` / `SHA256SUMS.txt`。
按 `AGENTS.md` §5，审计/修复报告应放 `deliverables/<N>-<slug>-<date>.md`；
当前放在仓库根，Gate22 不扫（不报错），但与既有命名约定不一致。

### P3-4 · `core.autocrlf=true` 且无 `.gitattributes`（潜在编码契约破坏）

```
git config core.autocrlf            -> true
.gitattributes                      -> 不存在（无对冲）
git ls-files --eol <抽查 6 个文件>   -> 全部 i/lf  w/lf   （当前未被转换）
```

**当前无害**（index 与工作树都是 LF），但 `autocrlf=true` 会在 **checkout / clone 时把 LF 转成 CRLF**，
届时会违反本仓编码纪律：

| 扩展名 | 仓库要求 | autocrlf=true 的后果 |
|---|---|---|
| `.py` | 无 BOM + **LF** | ❌ 变 CRLF（`verify_encoding_contracts.py` 会判 `.py must use LF`） |
| `.md` | 无 BOM + **LF** | ❌ 变 CRLF |
| `.ps1` | BOM + **CRLF** | ✅ 正确 |
| `.cmd` | ASCII + **CRLF** | ✅ 正确 |

建议（未实施）：加 `.gitattributes` 按扩展名钉死 ——
`*.py text eol=lf` / `*.md text eol=lf` / `*.ps1 text eol=crlf` / `*.cmd text eol=crlf`。

> **一条自我更正（留档防重犯）**：我最初用 `git show HEAD:<file> | grep -c $'\r'` 判断换行，
> 得到「48 行含 CR / 260 行含 CR」，据此差点写成「blob 里存的是 CRLF」。
> 用 `git ls-files --eol` 复核后确认是 **`i/lf w/lf`** —— 前述结果是 Git Bash 管道对 `$'\r'` 的处理假象。
> **结论：判断 git 换行必须用 `git ls-files --eol`，不要用 grep 数 CR。**

---

## 附 A · 覆盖动作本身的验收证据

| 项 | 结果 |
|---|---|
| zip `SHA256SUMS.txt` | 37 条 → **OK=37 / BAD=0 / MISSING=0** |
| 38 文件落地 | **OK=38 / DIFF=0**（逐字节比对） |
| 编码契约（仅 38 文件） | **0 违规**（`.ps1` BOM+CRLF / `.cmd` ASCII 无 BOM+CRLF / `.py` 无 BOM+LF） |
| `check_ps_syntax` | **PASS**（files=96 / cmd=60 / fail=0） |
| Gate22 | **PASS**（`max=307 next=308`，本轮后为 308/309） |
| 隔离目录删除 | 1,530 文件 / 376 MB；其中 85 源码在 `git HEAD 1254e57`、1,445 为 `bin/`+`obj/`、**OTHER=0** |

## 附 B · 包自带校验器的范围缺陷

`tools/v11/verify_encoding_contracts.py <RepoRoot>` 递归扫**整个仓库**，把 `archive/` 下历史文件
（非本次覆盖范围）判成 FAIL 并导致 `apply_v11_migration.ps1` throw。
对 V11 的 38 个文件单独校验 = 0 违规。
建议（未实施）：给该脚本加 include 范围参数，或只校验 `SHA256SUMS.txt` 列出的文件。

## 附 C · 复现命令

```powershell
# P0-1
cd src/ui/web; ./node_modules/.bin/tsc --noEmit
# P0-2 / 全局门禁
& "C:\Program Files\PowerShell\7\pwsh.exe" -File build\build.ps1 -Target gates
# P0-3
Select-String -Path build\RAMBlockCache.sln -Pattern 'RAMBlockCache.Controller'
# P0-6
Test-Path src\host-native\third_party
```
