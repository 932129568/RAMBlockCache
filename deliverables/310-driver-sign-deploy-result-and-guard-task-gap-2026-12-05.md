# 310 · 驱动签名部署结果与「guard 任务缺失」待判

- 日期：2026-12-05
- 对象：`RAMBlockCache.sys`（V11.0，204,288 B 未签名件 → 已签名 206,560 B）
- 状态：**驱动已签名并落盘，但 guard 计划任务缺失，故未重启**
- 纪律：本报告只陈述可核对的观测；推测一律标注「未证实」

---

## 0. 摘要

签名 + 部署已执行三次（用户手动双击 `RB-v11-sign-deploy.cmd`），**驱动本体 5 项硬指标全部通过**。

> ### ⚠️ 本报告的核心结论已被推翻（2026-12-05 01:46 追加）
>
> 原文称「`RAMBoostBootGuard` / `RAMBoostLogonDisarm` 两个计划任务在 211 个任务里查不到」
> —— **这是误判，任务一直存在**。
>
> **管理员上下文实测**（`deliverables\RB-diag-guard.cmd`）：
>
> ```
> [FILE] RAMBoostBootGuard   EXISTS  3,520 B  mtime 2026/12/05 01:44
> [FILE] RAMBoostLogonDisarm EXISTS  3,532 B  mtime 2026/12/05 01:44
> TaskName : RAMBoostBootGuard    State : Ready    TaskPath : \
> TaskName : RAMBoostLogonDisarm  State : Ready    TaskPath : \
> （另发现第四个任务：RAMBlockCacheBridge）
> ```
>
> **误判原因（方法论错误，非数据错误）**：
> 本报告的所有 `Get-ScheduledTask` 查询都跑在**非管理员会话**里。这两个任务以 `SYSTEM`
> 主体注册，默认 ACL 只授予 SYSTEM + Administrators 读权限，**普通用户枚举时根本不出现**。
> 把「我看不到」当成了「不存在」。
>
> **正确判据**（本节即为该判据）：
> 判断计划任务是否存在，必须在**提权上下文**执行 `Get-ScheduledTask -TaskName <n>`，
> 或直接读 `C:\Windows\System32\Tasks\<n>`（该目录普通用户 ACCESS DENIED）；
> 仅凭低权限会话的枚举结果，**不能**得出「不存在」的结论。
>
> **连带影响**：包作者基于本报告，在 `deploy.ps1` 里加了 COM `Schedule.Service` 兜底重注册
> （标注 `# [310]`）。该代码**无害且幂等**，且确实覆盖了「文件在但调度器不认」这一真实场景，
> 但它是为一个**并不存在的问题**而写的。作为加固保留，不视为缺陷。
>
> 下文 §3.2 / §4 / §5 / §6 中与该结论相关的段落**保留原文并标注已更正**，以留下误判轨迹。

---

## 1. 部署前基线

| 项 | 值 |
|---|---|
| `src\driver\x64\Release\RAMBlockCache.sys` | `248494ee…` / 204,288 B / **未签名** |
| `dist\RAMBlockCache.sys` | `ba6606d4…` / 205,024 B / Valid |
| `System32\drivers\RAMBlockCache.sys` | `ba6606d4…` / 205,024 B / Valid |
| 服务 | Running |
| `UpperFilters` | `volsnap,RAMBlockCache` |
| `FilterArmed` | 0 |
| `DeploySeq` | 61 |

---

## 2. 已完成的部署动作

用户两次双击 `deliverables\RB-v11-sign-deploy.cmd`（自提权，一次 UAC，内部链 `sign_driver.ps1` → `deploy.ps1`）。

**签名证书**：`Cert:\LocalMachine\My` 中 thumbprint `DF1A0ADA2F2CD6E5778EA937C079CB0A035BA431`
（`CN=RAMBoostFS Root, O=RAMBoostFS, C=CN`，有效期至 2126-10-10，`HasPrivateKey=True`）；
`Root` 与 `TrustedPublisher` 均已导入；`signtool` = SDK 10.0.26100.0。

---

## 3. 验证结果（逐项实测，非脚本自述）

### 3.1 通过项（5 项）

| 项 | 观测值 | 判据 |
|---|---|---|
| **磁盘哈希一致** | `dist` = `System32` = **`edd565b4c132b97a…`**，均 206,560 B | 签名后体积 +2,272 B，与证书体积量级相符 |
| **三锚点同步** | `deploy.ps1:42` / `verify_deploy_signature.ps1:27` / `dist\*.sys.sha256` **全部 = `edd565b4…`** | 三处 MATCH，sidecar 首行一致 |
| **Authenticode** | `dist` 与 `System32` 均 **Valid**，signer = `CN=RAMBoostFS Root, O=RAMBoostFS, C=CN` | `Get-AuthenticodeSignature` |
| **服务配置** | `Start=0`（**BOOT_START**）、`Type=1`、`Group=System Bus Extender`、`ImagePath=system32\drivers\RAMBlockCache.sys`、状态 Running | 注册表直读 |
| **武装基线 + 红线** | `FilterArmed=1`、`DeployAck=0`、`BootFailCount=0`、`LastBootHealthy=0`、`DeploySeq=64→65`、`Features\Flags=**0**`、`UpperFilters=volsnap,RAMBlockCache` | `Seq≠Ack` ⇒ 宽限路径生效；`Flags=0` 满足 R3 |

### 3.2 ~~未通过项（1 项）~~ **【已更正：实为误判，见 §0.1】**

> 原文结论「两个 guard 计划任务不存在」**错误**。提权实测两者均 `State=Ready`。
> 下方内容仅作误判记录保留。

**（原文，未复核 ACL 可见性）两个 guard 计划任务不存在：**

```
Get-ScheduledTask 全量 = 211 个任务（工具本身正常，能列出 NVIDIA / OneDrive 等）
在其中搜 RAMBoost | RAMBlock —— 0 个
Get-ScheduledTask -TaskName RAMBoostBootGuard   → "找不到…MSFT_ScheduledTask 对象"
Get-ScheduledTask -TaskName RAMBoostLogonDisarm → 同上
C:\ProgramData\RAMBoost\boot_guard.log 最后一条 = 2026-10-13（不是今天）
```

guard 脚本本身**已就位**：`C:\ProgramData\RAMBoost\boot_guard.ps1`（4,423 B）、`logon_disarm.ps1`（551 B）。

### 3.3 尚未生效（需重启）

```
系统启动时间 : 2026-12-04 22:09:34
System32 写入 : 2026-12-05 01:22:19     ← 比启动新约 3 小时
```

内存中运行仍是旧映像（`ba6606d4`），**重启后才加载 `edd565b4`**。

### 3.4 附带发现：`sync_anchors.ps1` 不覆盖根 `README.md`（已临时手工同步）

签名后跑 Gate22（`check_docs_numbering.py`）第一次报红：

```
[FAIL] README.md dist/RAMBlockCache.sys hash 'ba6606d4…' does not match anchor 'edd565b4…'
```

**根因**：`sync_anchors.ps1:29-32` 的 `$targets` 只有两个文件：

```powershell
$targets = @(
    (Join-Path $root "src\scripts\deploy.ps1"),
    (Join-Path $root "src\scripts\verify_deploy_signature.ps1")
)
```

而它的替换正则只认这一种行：

```powershell
$rx = [regex]'(?m)^(?<pre>.*DefaultExpectedSha256\s*=\s*''?)(?<old>[0-9a-fA-F]{64})(?<post>''?.*)$'
```

根 `README.md` 的哈希是**表格行**格式，永不匹配：

```
| `dist/RAMBlockCache.sys` | `<hash>` · **签名 Valid** · 三处部署锚点同步 |
```

`:33-35` 的注释写明「README.txt is no longer a tracked root file」——**这句对 payload README 成立**
（`build_setup.ps1` 从模板生成），但对根 `README.md` 不成立（它是手写的，且 Gate22 会核对）。

**本轮处置**：手工把 `README.md` 的 dist 哈希从 `ba6606d4…` 改为 `edd565b4…`（文件 12,238 B 不变，
仅 64 字符替换），Gate22 随即转绿。

**根因未修**：是否给 `sync_anchors.ps1` 增加一个 README 专用正则，属于改动发布链，列为待判（J-4）。

---

## 4. ~~唯一未闭环项：guard 任务缺失与代码逻辑的冲突~~ **【已闭环：任务存在，见 §0.1】**

### 4.1 `deploy.ps1` 应有的行为

```
:520-521  DeploySeq = seq + 1                    ← 已执行（64→65 可证）
:527      DeployAck = 0
:530      FilterArmed = 1
:604      Register-ScheduledTask 'RAMBoostBootGuard'  -Force
:605      & AssertTaskOnDisk 'RAMBoostBootGuard' 'boot_guard.ps1'
:610      Register-ScheduledTask 'RAMBoostLogonDisarm' -Force
:611      & AssertTaskOnDisk 'RAMBoostLogonDisarm' 'logon_disarm.ps1'
:620      catch → Invoke-Rollback → exit 1
```

`AssertTaskOnDisk`（`:580-600`）的实现是**读磁盘 XML**：

```powershell
$disk = Join-Path $env:SystemRoot "System32\Tasks\$Name"
if (-not (Test-Path -LiteralPath $disk)) {
    throw "task ${Name}: Register-ScheduledTask returned success but no on-disk XML at $disk"
}
```

`Invoke-Rollback` 会把 `DeploySeq` 写回备份值（`:368-373` 使用 `$backup.ParamProps`）。

### 4.2 观测到的矛盾

- `DeploySeq` 当前为 **65，没有回到 64**
- `System32` 仍是新签名件 `edd565b4`，没有被还原成 `ba6606d4`
- ⇒ **回滚没有发生**
- ⇒ **`AssertTaskOnDisk` 没有抛异常**
- ⇒ 按代码，它只在 `Test-Path $disk` 为真时才不抛
- ⇒ **任务 XML 文件应存在于 `C:\Windows\System32\Tasks\`**

但 `Get-ScheduledTask` 看不到这两个任务。

### 4.3 两种可能的故障模式（**均未证实**）

| # | 假设 | 若成立，说明 |
|---|---|---|
| **A** | 任务 XML 文件在磁盘，但任务计划程序未接纳（注册未生效 / XML 编码或主体问题） | `AssertTaskOnDisk` 只验「文件存在」，**不验调度器可见性** ⇒ 该断言存在盲区 |
| **B** | 文件确实不存在，但 `Test-Path` 因权限/重定向返回了真值 | 断言本身误判 |

**为什么不能当场定案**：`C:\Windows\System32\Tasks\` 对非管理员返回 ACCESS DENIED，本轮会话非提权，无法直接读该目录；`schtasks.exe` 被本机安全策略禁止调用。

### 4.4 区分方法（已就绪，未执行）

`deliverables\RB-diag-guard.cmd`（**只读**，自提权，约 10 秒）会输出：
1. 两个任务 XML 是否存在及大小/mtime
2. `Get-ScheduledTask` 是否可见
3. `Schedule` 服务状态
4. guard 脚本是否就位
5. 当前 `DeploySeq/DeployAck/BootFailCount/FilterArmed`

**它不部署、不签名、不写任何注册表。**

---

## 5. ~~若现在重启的代价~~ **【已失效：两项保护均在，见 §0.1】**

当前 `DeploySeq=65 ≠ DeployAck=0` ⇒ 驱动走宽限路径，**第一次启动大概率正常**。

但两项保护同时缺失：

| 缺失 | 具体后果 |
|---|---|
| `RAMBoostBootGuard`（AtStartup，SYSTEM） | 启动失败时**不会**自动把 `UpperFilters` 退回 `volsnap-only`。恢复只能进 WinRE 跑 `offline_rollback.cmd` |
| `RAMBoostLogonDisarm`（AtLogOn） | 启动成功后**不会**清除 `FilterArmed`，该值将持续保持 1 |

驱动本身若稳定，这两条不影响日常使用；但「换内核驱动的当口没有自动回滚」是实质风险，属于 R2 关注范围。

---

## 6. ~~待判断（4 条）~~ **【已全部关闭】**

> **关闭说明**：
> - **J-1**（是否先诊断）—— 已执行，结论见 §0.1：任务存在。
> - **J-2**（若为假设 A 的修法）—— 不成立，无需修。包已自带 COM 兜底作为加固保留。
> - **J-3**（guard 缺失下是否重启）—— 前提消失，**可以正常重启**（保护齐全）。
> - **J-4**（README 同步）—— 已由 v11 包修复并经实测（三处 `already in sync`），见 HANDOVER §0.19。

**（以下为原文，保留以便追溯）**



| # | 问题 | 选项 |
|---|---|---|
| **J-1** | 是否先执行只读诊断（`RB-diag-guard.cmd`）区分假设 A / B？ | 是 / 否 |
| **J-2** | 若确认是假设 A（文件在但调度器不认），修法是**删除 XML 后重新注册**，还是改用 `schtasks /create`（本机被策略禁止）之外的路径？ | 需要决策 |
| **J-3** | 在 guard 缺失下是否仍重启使新驱动生效？ | 重启 / 暂不重启 |
| **J-4** | 是否给 `sync_anchors.ps1` 补一条 README 专用正则（`\`dist/RAMBlockCache.sys\` \| \`<hash>\`）？本轮只手工同步，根因仍在 | 补 / 不补 |

---

## 7. 本轮未做的事（明确边界）

- 未重启（R8：一次部署只重启一次，且重启是独立决策）
- 未修改 `deploy.ps1`（发现断言盲区，但改动需先判断，不在本轮范围）
- 未删除或重建任何计划任务
- 未触碰 `Features\Flags`、`UpperFilters`、服务配置

## 8. 证据位置

| 内容 | 路径 |
|---|---|
| 签名日志 | `C:\ProgramData\rb-deploy\sign-driver-20261204T172218Z.log`（4,031 B） |
| `dist` sidecar | `dist\RAMBlockCache.sys.sha256` |
| guard 脚本 | `C:\ProgramData\RAMBoost\boot_guard.ps1` / `logon_disarm.ps1` |
| 只读诊断脚本 | `deliverables\RB-diag-guard.cmd` |
| 一次性部署入口 | `deliverables\RB-v11-sign-deploy.cmd` |
