# RAMBlockCache V11 离线安装说明

> 本文件随离线安装包一起分发。**安装前请通读第 3 节**，全程约 1–3 分钟。
> 版本：代码版本 `11.0.300`（批次 302） · 驱动 `ed55cbd5…` / 207,072 B · 已签名

---

## 1. 这是什么

这是一个**离线、跨机器、零联网**的完整安装包。目标机不需要装 .NET、不需要装 Node、不需要联网，
所有依赖（VC++ 运行时、WebView2 运行时、驱动、宿主程序、Web 控制台静态资源）都在包内。

⚠️ **它不是图形向导安装器。** V11 起安装入口是脚本 `OneClick_Install.cmd`（会弹一次 UAC，
然后在控制台窗口里打印全过程）。这不是打包失误 —— V11 把用户界面整体搬进了浏览器
（`http://127.0.0.1:5199`），安装器也随之简化成脚本。安装完成后你看到的是浏览器里的控制台。

## 2. 系统要求

| 项 | 要求 |
|---|---|
| 操作系统 | Windows 10 22H2 / Windows 11，**x64** |
| 权限 | **管理员**（要写系统目录、装内核驱动、注册 SYSTEM 计划任务） |
| 磁盘 | 约 100 MB（安装目录 + 驱动 + 日志） |
| 网络 | **不需要**（离线） |
| 冲突软件 | 安装期间建议临时退出 360 / 火绒等主动防御，否则可能拦截驱动安装 |

## 3. 安装步骤

### 第 1 步：解压

把本 ZIP **完整解压**到本地磁盘（例如 `D:\RAMBlockCache-Setup\`）。
**不要**在 ZIP 压缩包内直接双击运行 —— 那样脚本读不到同目录的 `bin\` 与 `driver\`。

> 如果拿到的是已解压的目录版，跳过这一步。

### 第 2 步：双击 `OneClick_Install.cmd`

位置：解压目录根的 `OneClick_Install.cmd`（`setup\` 下还有一份，内容等价）。

- 右键 →「以管理员身份运行」也可以，但通常不需要，脚本会自己请求提权。
- UAC 弹窗出现时点「是」。
- 之后**不要关闭**那个控制台窗口，它会依次打印每一步进度。

### 第 3 步：等它自己跑完

成功的标志（窗口最后几行）：

```
[SUCCESS] RAMBlockCache V11.0 installation and health check completed!
```

失败会打印：

```
[ERROR] Installation failed with exit code <N>.
        Check logs in %ProgramData%\RAMBlockCache\logs\
```

把 `%ProgramData%\RAMBlockCache\logs\` 里的日志发回即可定位。

## 4. 安装器实际做了什么

按顺序，每一步失败都会中止并回滚：

1. **导入根证书** `certs\RAMBoostFS-Root.cer` 到「受信任的根证书颁发机构」+「受信任的发布者」。
   已存在（按指纹比对）则跳过，不会重复导入。
2. **安装 VC++ 2015–2022 运行时**（`setup\redist\vc_redist.x64.exe`）。
   已有 `vcruntime140.dll` + `vcruntime140_1.dll` + `msvcp140.dll` 三者则跳过。
3. **安装 Edge WebView2 运行时**（`setup\redist\MicrosoftEdgeWebview2Setup.exe`）。已装则跳过。
4. **部署程序文件**：`bin\`（宿主、daemon、CLI）与 `web\`（控制台静态资源）
   → 默认安装到 `C:\Program Files\RAMBlockCache\`。复制失败会自动重试 3 次。
5. **安装内核驱动**：把已签名的 `driver\RAMBlockCache.sys` 放到 `System32\drivers\`，
   注册为 `BOOT_START` 服务，并把 `RAMBlockCache` 追加到卷筛选器 `UpperFilters`
   （保留原有的，例如 `volsnap`）。
6. **注册 SYSTEM 启动任务** `RAMBlockCacheBridge`，让桥接服务开机自启。
   若计划任务注册失败，会自动改用 `Schedule.Service` COM；再失败退回注册表 `Run` 项。
7. **启动桥接服务并做健康检查**：轮询 `http://127.0.0.1:5199/api/health` 最多 20 次
   （约 5 秒）。失败会把 daemon 的 stderr 一并打出来。

最后自动打开浏览器。

## 5. 验证安装是否成功

打开浏览器访问：

```
http://127.0.0.1:5199/api/health
```

应返回 JSON，其中 **`driverConnected` 为 `true`**。再看：

```
http://127.0.0.1:5199/api/volumes
```

应返回 `ok: true` 与卷列表。

命令行核对（在管理员 PowerShell 里）：

```powershell
Get-Service RAMBlockCache            # Status 应为 Running
Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache' -Name Start,Group
# Start=0 表示 BOOT_START；Group=System Bus Extender
```

> **驱动要重启后才真正加载。** 如果 `driverConnected` 是 `false`，先重启一次再看。

## 6. 静默安装与自定义

```bat
OneClick_Install.cmd -Silent
OneClick_Install.cmd -Silent -InstallDir "D:\RAMBlockCache"
OneClick_Install.cmd -Silent -NoLaunch
OneClick_Install.cmd -Silent -SkipDriver
```

| 参数 | 作用 |
|---|---|
| `-Silent` | 结束时不 `pause`（供自动化调用） |
| `-InstallDir <路径>` | 自定义安装目录，默认 `%ProgramFiles%\RAMBlockCache` |
| `-NoLaunch` | 装完不自动打开浏览器 |
| `-SkipDriver` | 只装用户态，不碰驱动、不动 `System32`、不写 `UpperFilters` |

⚠️ **已知限制**：`OneClick_Install.cmd` 在**未提权**状态下会先自提权，而提权那条路径**不传递原始参数**。
所以 `-Silent` 这类参数只有在「已经以管理员身份启动的窗口」里调用时才可靠。
自动化场景请先开管理员窗口，或在提权环境下直接调用：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Install-RAMBlockCache.ps1 -Silent
```

## 7. 卸载

双击解压目录里的 `OneClick_Uninstall.cmd`（同样一次 UAC）。它会：

- 停止 `RBCBridgeDaemon` 服务，结束 `RAMBlockCacheHost` / `rbc-bridge-daemon` 进程
- 删除计划任务 `RAMBoostBootGuard` / `RAMBoostLogonDisarm` / `RAMBlockCacheBridge`
  （`schtasks` 失败时走 `Schedule.Service` COM）
- 移除 `UpperFilters` 里的 `RAMBlockCache`，还原服务项
- 清除武装基线（`FilterArmed` / `BootFailCount` 等）
- 删除安装目录

**卸载后建议重启一次**，让驱动彻底退出。

## 8. 故障排查

| 现象 | 原因与处置 |
|---|---|
| 双击后闪一下就没了 | 没解压、直接在 ZIP 里运行。先完整解压 |
| UAC 点了「否」 | 安装会立即中止，没有副作用。重新双击即可 |
| 报 `Bridge daemon failed to respond ... within 5 seconds` | 报错里会附 daemon 的 stderr。常见原因是 5199 端口被占，或杀软拦了 `rbc-bridge-daemon.exe` |
| 卡在 WebView2 安装 | 检查 `setup\redist\MicrosoftEdgeWebview2Setup.exe` 是否存在；退出杀软后重试 |
| 装完驱动 `driverConnected=false` | **重启一次**。驱动是 `BOOT_START`，不重启不加载 |
| 装了之后浏览器打不开控制台 | 检查 `Get-Service RBCBridgeDaemon` 与服务 `RAMBlockCache` 是否 Running |
| 重复安装 | 支持就地覆盖。安装器会先停服务、结束 V11 进程，再覆盖文件 |
| 安装器会结束占用 5199 端口的进程 | 这是设计行为（仅排除 PID ≤ 4）。若你机器上有别的程序占 5199，请先自行改端口或停掉它 |

## 9. 包内结构

```
OneClick_Install.cmd           ← 安装入口（双击这个）
OneClick_Uninstall.cmd         ← 卸载入口
INSTALL-GUIDE.md               ← 本文件
SHA256SUMS.txt                 ← 所有文件的 SHA-256 清单
bin\                           ← RAMBlockCacheHost.exe / rbc-bridge-daemon.exe / CLI 工具
driver\RAMBlockCache.sys       ← 已签名内核驱动（ed55cbd5… / 207,072 B）
certs\RAMBoostFS-Root.cer      ← 根证书
web\                           ← Web 控制台静态资源
scripts\                       ← 回滚脚本
setup\                         ← 安装/卸载脚本 + redist（VC++ / WebView2）+ 本文件的副本
```

**校验完整性**（可选，用于确认拷贝过程没损坏）：

```powershell
Get-Content .\SHA256SUMS.txt | ForEach-Object {
  if ($_ -match '^([0-9a-f]{64})\s+(.+)$') {
    $h = (Get-FileHash -LiteralPath $Matches[2] -Algorithm SHA256).Hash.ToLower()
    if ($h -ne $Matches[1]) { Write-Host "MISMATCH $($Matches[2])" }
  }
}
```

## 10. 版本与哈希

| 项 | 值 |
|---|---|
| 代码版本 | `11.0.300`（批次 302；包名里的 302 不是版本号） |
| 驱动 | `ed55cbd5fd7be3dff043d67beb75fd359f8e20a5bfa265d27f9d507fe60724ac` / 207,072 B / 签名 Valid |
| 签名者 | `CN=RAMBoostFS Root, O=RAMBoostFS, C=CN` |

> 本包内 `driver\RAMBlockCache.sys` 与仓库内已部署件逐字节相同。
> 若该哈希与 `SHA256SUMS.txt` 不一致，说明包被改动过，请勿安装。
