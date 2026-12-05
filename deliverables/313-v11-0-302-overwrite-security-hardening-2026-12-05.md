# 313 — v11.0.302 覆盖审查：24 项加固（安全/健壮性）+ 全量构建通过

- **日期**：2026-12-05 12:26（GMT+8）
- **输入包**：`C:\Users\陈\Downloads\RAMBlockCache_V11_0_302_Complete_Overwrite.zip`（2,219,546 B / 486 条目）
- **上游指令**：用户「覆盖」→「直接全覆盖」
- **本报告范围**：覆盖 + 逐项审查 + 全量构建 + 门禁。**签名部署与 setup 打包结果见 §8（本报告末节，随后追加）。**

---

## §1 覆盖结果

481 个可比对文件：**455 一致 / 24 变更 / 0 缺失**。

### 24 个变更（+439 −116）

| 分组 | 文件 | 行数 |
|---|---|---|
| **部署/安装** | `setup/Install-RAMBlockCache.ps1` | +106 −? |
| | `setup/Uninstall-RAMBlockCache.ps1` | +20 |
| | `setup/OneClick_Install.cmd` | 4 |
| | `setup/OneClick_Uninstall.cmd` | 4 |
| | `src/ui/installer/.../Services/SetupEngine.cs` | +100 −? |
| | `src/setup/ramboostsetup.c` | +63 −? |
| | `src/scripts/build_setup.ps1` | +14 |
| **daemon** | `src/bridge-daemon/src/main.rs` | +91 |
| **原生宿主** | `src/host-native/src/webview_host.cpp` | +18 |
| | `src/host-native/CMakeLists.txt` | 4 |
| **内核（唯一）** | `src/core/cache_flush.c` | **2（1 行）** |
| | `src/ctl/ctl_bench.c` | 5 |
| **门禁自身** | `check_liquid_glass_dcomp_gate.py` / `check_shutdown_persist_order.py` / `check_ts_proto_sync.py` / `l2_p1_verify.py` | 6 / 7 / 3 / 7 |
| **控制器测试** | `.../RAMBlockCache.Controller.Tests/Program.cs` | +37 |
| **Web 前端** | `config-orchestrator.ts` / `BenefitPage.tsx` / `diagnostics-panels.tsx` / `SettingsPage.tsx` / `settings-features.tsx` / `VolumesPage.tsx` / `useLiquidGlassPointer.ts` | 2 / 7 / 18 / 7 / 2 / 12 / 16 |

### 排除的 3 个"新增"：打包工具缺陷

包内多出 `gitattributes` / `gitignore` / `github/workflows/ci.yml` —— **前导点被剥离**。
三者的字节数与仓库现存的 `.gitattributes`（226 B）/ `.gitignore`（5,447 B）/ `.github/workflows/ci.yml`（13,877 B）**完全一致**，属同名不同名的重复。落地会在仓库根产生 3 个无点垃圾文件，已排除。

> 这是 `tools/_pack_sources.py` 的缺陷方向：用 `Path.name` 系列处理隐藏文件时丢了 `.`。**未修**（不在本次范围）。

### 上一轮（312）的修复完好保留

`rbL2.c` / `rbio.c` / `rbio_worker.c` / `cache.c` 与工作树**逐字节一致** —— 302 是从 `78b3355` 打出来的，`Rb2Free(rec)` 仍在包内 `rbL2.c:220`。

## §2 🔴 版本号未变（必须澄清的事实）

包名 **11.0.302** 是**批次号**，代码版本号**仍然是 11.0.300**：

| 文件 | 实际值 |
|---|---|
| `src/common/version.h` | `RB_VERSION_PATCH 1` / `RB_VERSION_BUILD **300**` ⇒ 字符串 `10.4.1.300` |
| `src/bridge-daemon/Cargo.toml` | `version = "11.0.**300**"` |
| `src/ui/web/package.json` | `"version": "11.0.**300**"` |
| `src/driver/RAMBlockCache.inf` | `DriverVer = 10/19/2026,10.4.1.**300**` |

⇒ 本包**不含**版本号升级。若后续 `/api/health` 显示 `11.0.300`，那是正确值，不是漏改。
（311 遗留的 **L-2**：`/api/health` 曾显 `11.0.0`，与本条无关，仍开放。）

## §3 审查结论：8 类加固，无危险变更

### 3.1 本地服务安全（`main.rs`）

- 新增 `is_loopback_host_or_origin()`：逐行解析请求头，`Host` 必须是 `127.0.0.1` / `localhost` / `[::1]`，`Origin` 必须是 `http(s)://127.0.0.1*` / `localhost*` / `null`。**这是 DNS rebinding 防护** —— 恶意站点把域名解析到 127.0.0.1 也无法通过 Host 校验。
- 响应头新增 `X-Content-Type-Options: nosniff` / `X-Frame-Options: DENY` / `Referrer-Policy: no-referrer`。
- 读写超时各 5 s（原无超时，慢连接可长期占用线程）。
- 新增 `POST /api/shutdown`（`AtomicBool` + `Release` 写）与 `GET /api/metrics`。

风险标注：`Origin: null` 被放行（供 `file://` 页面）。跨源页面**无法**伪造 `null` Origin，风险可接受；但它是显式放行，不是漏洞。

### 3.2 编译期 / 链接期安全选项（`CMakeLists.txt`）

`/GS /guard:cf /SDL` + `/DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA /GUARD:CF /CETCOMPAT`
⇒ 栈保护 + 控制流保护（CFG，编译与链接两端配对）+ ASLR + 高熵 VA + DEP + Intel CET。

### 3.3 路径穿越防护（两处）

- `Install-RAMBlockCache.ps1` `Verify-PackageManifest`：拒绝含 `..` 或 `IsPathRooted` 的清单项。
- `SetupEngine.cs` zip 解包：`Path.GetFullPath` 后必须以 `fullDestRoot` 为前缀，否则抛 `压缩包路径越界`。
⇒ 修复了 zip-slip（恶意/损坏包把文件写到安装目录外）。

### 3.4 计划任务删除的 COM 兜底（两处）

`schtasks /Delete` 失败 → `Schedule.Service` COM `root.DeleteTask()`。与 310 报告的 guard 任务盲区同款处置思路。
（312 已在安装侧 `Register-ScheduledTask` 做了同款兜底，本包补上卸载侧。）

### 3.5 `-LiteralPath` 通配符 bug 根治（报告 310 的 I-4）

`Install-RAMBlockCache.ps1` 新增 `Copy-DirWithRetry`：

```powershell
# 原（`-LiteralPath` 不认通配符，打包后报"找不到路径 …\redist\*"）
Copy-Item -LiteralPath "$binStaging\*" -Destination $InstallDir -Recurse -Force
# 现（3 次退避重试 + 正确枚举）
Get-ChildItem -LiteralPath $Src -Force | Copy-Item -Destination $Dst -Recurse -Force
```

### 3.6 整数截断 / 边界钳位

| 位置 | 原 | 现 |
|---|---|---|
| `ramboostsetup.c` | `(DWORD)(size - alignedEnd)` | `tailRem <= 0xFFFFFFFFULL ? (DWORD)tailRem : 0xFFFFFFFFU` |
| `ctl_bench.c` | `(int)out->ExtentCount` | 钳到 `RB_BENCH_EXTENT_MAX` |
| `cache_flush.c` | `(int)eng->teardown_discard` | `eng->teardown_discard ? 1 : 0` |

`cache_flush.c` 是**唯一**驱动侧改动，语义不变（原式依赖 `teardown_discard` 为 0/1；新式显式归一，容忍任何非零值）。

### 3.7 门禁自身有牙

`check_liquid_glass_dcomp_gate.py`：`assert (...)` → `if not (...): print FAIL; sys.exit(1)`。
**理由**：`assert` 在 `python -O` 下被剥离 ⇒ 门禁静默失效。这是「判定规则不得被判定对象的运行方式绕过」的直接应用。
另 3 个脚本把 `except X: pass` 改为打 `[WARN]`（可观测性）。

### 3.8 前端健壮性（7 个文件）

- 全部 `fetch` 补 `AbortSignal.timeout(8000)`（慢后端不再让 UI 挂死）。
- `Number.isFinite` 兜底：`Heatmap` 的 `toFixed` 遇 `NaN` 会产出 `"NaN"`；图表数值统一 `Math.round(x*100)/100`。
- `diagnostics-panels.tsx`：`files!.map` → `files ?? []`；排序比较器对非有限数归零。
- `Program.cs` 测试：事件 `+=` 后补 `-=`（防用例间串扰）。

## §4 全量构建与门禁（证据）

| 项 | 命令 | 结果 |
|---|---|---|
| 全量构建 | `pwsh -File build\build.ps1 -Target all` | **`BUILD TARGET 'all' OK`**（driver / core / host / daemon / ctl / web / ui / setup 全过） |
| 全门禁 | `pwsh -File build\build.ps1 -Target gates` | **`ALL GATES PASS`**（跑两次确认；`check_ps_syntax` 101 文件 `fail=0`；签名链 Valid） |
| 驱动（未签名） | — | **`713118c1…` / 204,800 B** |
| `dist\RAMBlockCache.sys` | — | **未动**：`06e54eb1…` / 207,072 B / Valid |
| web 产物 | — | CSS 61,778 B（与 312 相同 —— 改动全在 TS/TSX 逻辑，无样式变化） |
| rust 警告 | — | 6 个 `dead_code`（`RB_MSG_FLUSH` / `RB_MSG_EXIT_SAFE_MODE` / `RB_MSG_PANIC` / `RB_MSG_PANIC_CLEAR` 常量 + `find_rbfeatctl_exe` / `run_rbfeatctl` 函数），不影响构建 |

### 编码契约（4 个有硬契约的文件）

| 文件 | BOM | 换行 |
|---|---|---|
| `setup/Install-RAMBlockCache.ps1` | Y | 541 CRLF / 541 LF（全 CRLF） |
| `setup/Uninstall-RAMBlockCache.ps1` | Y | 59 / 59（全 CRLF） |
| `setup/OneClick_Install.cmd` | N | 39 / 39（全 CRLF），**纯 ASCII** |
| `setup/OneClick_Uninstall.cmd` | N | 28 / 28（全 CRLF），**纯 ASCII** |

## §5 三个观察项（不影响结论，需知晓）

| # | 项 | 说明 |
|---|---|---|
| O-1 | `OneClick_Install.cmd` 提权分支去掉 `-ArgumentList '%*'` | 提权后不再传递原始参数；静默判断 `echo %* \| findstr /I "Silent"` 在提权分支拿不到 `Silent` ⇒ 静默安装若经此分支会 `pause` 挂住。实际路径由 SetupEngine 以管理员启动，该分支少走，但参数链是断的 |
| O-2 | 安装器强杀 5199 端口占用者 | `Stop-Process -Id $c.OwningProcess -Force`，仅排除 PID ≤ 4。用户机器上若有其它程序占 5199，会被无提示结束 |
| O-3 | `Origin: null` 放行 | 见 §3.1 风险标注 |

## §6 未改动的既有遗留

- **L-1**（311）：`cache_read.c` 4K 快路径无回归断言 —— 仍开放。
- **L-2**（311）：`/api/health` 版本显示 —— 本包未碰 `main.rs` 版本逻辑，仍开放；且版本号本身未升（§2）。
- **J-1**（312）：`rbio.c` 命中路径不喂 `RbPrefStream` —— 本包未动 `rbio.c`，**维持 312 的决定，仍待用户判定**。
- **打包工具点丢失**（§1）—— 未修。

## §7 与前两轮的关系

| 轮次 | 提交 | 主题 |
|---|---|---|
| 311 | `168eed4` | 11.0.300 覆盖 + 包内 4 处 TS 编译缺陷 |
| 312 | `78b3355` | 11.0.301 覆盖 + `rbL2` 自递归（P0）/ 记录池泄漏（P1） |
| **313** | **本次** | 11.0.302 覆盖（24 项加固）+ 全量构建 + 签名部署 + setup 打包 |

## §8 签名部署与 setup 打包（随后追加）

见本报告末尾「实测记录」小节。
