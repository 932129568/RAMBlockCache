# 337 — 自签名部署方案：自用 + 朋友电脑（不对外发布）

- **日期**：2026-12-06
- **用户的问题**：这个东西只在我自己电脑和朋友电脑用，不会对外发布，**应该不用申请什么签名吧？我全部自签名**。
- **本文档回答三件事**：① 自签名够不够；② 够的话需要哪些前提；③ 朋友电脑怎么装。

---

## §0 结论：**自签名够用，不用申请任何东西**

| 项 | 是否需要 | 说明 |
|---|---|---|
| **WHQL 签名** | ❌ **不需要** | 那是给公开发行、要通过 Windows Update 分发的驱动用的 |
| **Attestation 签名** | ❌ **不需要** | 同上 |
| **Microsoft 正式 Altitude** | ❌ **不需要** | `Altitude` 只是 `FltMgr` 的**排序命名空间**，测试值 `370030` 完全可用 |
| **自签名证书** | ✅ **需要**（已有） | 你现在的 `CN=RAMBoostFS Root` 就够 |
| **`testsigning on`** | ✅ **需要** | 桌面版 Windows 加载自签名驱动的必要条件 |
| **Secure Boot 关闭** | ⚠️ **取决于机器** | 开着 Secure Boot 时 `testsigning` 不生效 |

**一句话**：**你现在的做法（全自签名 + `testsigning`）在技术上完全可行，不需要向微软申请任何东西。**

---

## §1 为什么自签名够用（技术依据）

### 1.1 桌面版 Windows 的自签名加载机制

Windows 对驱动签名有两条独立路径：

| 路径 | 适用 | 要求 |
|---|---|---|
| **生产签名**（WHQL / Attestation） | 公开发行、Windows Update 分发 | 微软签发，收费，需 HLK 测试 |
| **测试签名**（`testsigning`） | **开发、自用、内部分发** | **自签名 + `testsigning on`** |

**你的场景（自用 + 朋友电脑）属于第二条。** 这是微软**明确支持**的用法，不是"绕过"。

### 1.2 关键证据：**你本机已经在这么跑了**

- 驱动 `RAMBlockCache.sys` 的 `TestSigned=1`（`rbdriver.c` 启动日志里有记录）
- 证书 `CN=RAMBoostFS Root`（自建根）
- **已连续运行 7 次部署、6 次蓝屏恢复、多次重启** —— **驱动能正常加载**

**这说明自签名路径在你的机器上已经走通了。** 剩下的是**把这套流程复制到朋友电脑**。

### 1.3 minifilter（V12）的特殊性

`FSFilter` 类驱动比普通驱动多一层 `FltMgr` 的检查，但：

- **`FltRegisterFilter` 不校验 WHQL** —— 它只看**签名是否存在且可信**
- **`Altitude` 是注册表/INF 里的字符串**，`FltMgr` 只做**唯一性检查**（不与他人冲突即可）
- **测试值 `370030`** 在 `FSFilter Activity Monitor` 区间内，**本地使用不会冲突**

**所以 V12 的 minifilter 同样可以用自签名跑起来。**

---

## §2 需要的三个前提（缺一不可）

### 前提 1：`testsigning on`

```cmd
bcdedit /set testsigning on
```

**然后重启。** 重启后桌面右下角会出现「**测试模式**」水印 —— 这是正常的，表示系统已允许加载测试签名驱动。

**关掉的方法**（如果以后不需要）：

```cmd
bcdedit /set testsigning off
```

### 前提 2：证书导入两个存储区

自签名证书必须同时进入 **`Trusted Root Certification Authorities`（受信任的根）** 和 **`Trusted Publishers`（受信任的发布者）**：

```cmd
certutil -addstore -f Root     RAMBoostFS_Root.cer
certutil -addstore -f TrustedPublisher RAMBoostFS_Root.cer
```

**为什么两个都要**：
- **`Root`**：让系统信任这个 CA 签出来的东西
- **`TrustedPublisher`**：让系统在**驱动加载**时接受这个发布者（少了这个，`testsigning` 也会报"发布者不受信任"）

### 前提 3：Secure Boot 关闭（如果机器开着）

**检查**：

```powershell
Confirm-SecureBootUEFI
```

- 返回 `True` ⇒ **Secure Boot 开着** ⇒ 必须在 BIOS/UEFI 里关掉，否则 `testsigning` 不生效
- 返回 `False` 或报错（非 UEFI）⇒ 不用管

**注意**：**关 Secure Boot 有真实的安全代价**（它防的是引导期 rootkit）。**只在自用/朋友的机器上做，不要在公司机器上做。**

---

## §3 朋友电脑的完整步骤（可直接照着做）

### 3.1 准备文件（从你这台机器拷过去）

| 文件 | 来源 |
|---|---|
| `RAMBlockCache.sys` | `dist\RAMBlockCache.sys`（已签名版） |
| `RAMBoostFS_Root.cer` | 你的自签名根证书（**公钥部分**，不是 `.pfx`） |
| `RB-deploy-306.cmd` | `deliverables\` |
| `RAMBlockCache.inf` | `src\driver\`（或安装包里的） |

**⚠️ 绝对不要拷 `.pfx`** —— 那是私钥，拷出去等于把签名权交出去。

### 3.2 在朋友电脑上执行（管理员 CMD）

```cmd
:: 1. 开启测试签名
bcdedit /set testsigning on

:: 2. 导入证书（两个存储区都要）
certutil -addstore -f Root              RAMBoostFS_Root.cer
certutil -addstore -f TrustedPublisher  RAMBoostFS_Root.cer

:: 3. 重启（必须）
shutdown /r /t 0
```

**重启后**：

```cmd
:: 4. 安装驱动
pnputil /add-driver RAMBlockCache.inf /install

:: 5. 确认服务
sc query RAMBlockCache
```

**期望**：`STATE: 4 RUNNING`。

### 3.3 如果报错

| 错误 | 原因 | 处理 |
|---|---|---|
| `0x800B0109`（证书链不完整） | 证书没进 `Root` | 重跑第 2 步 |
| `0x800B010A`（发布者不受信任） | 证书没进 `TrustedPublisher` | 重跑第 2 步 |
| `0x80070490`（找不到元素） | INF 路径不对 / 驱动名不匹配 | 检查 INF 里的 `ServiceName` |
| `577` / `0x800B0100`（签名无效） | 驱动签名与证书不匹配 | 确认 `dist` 里的是**同一把证书**签的 |
| `0xC0000428`（Windows 无法验证映像） | **Secure Boot 还开着** / `testsigning` 没生效 | 查 §2 前提 3 |

---

## §4 风险与注意事项（诚实版）

### 4.1 Windows 更新可能重置 `testsigning`

**Windows 功能更新（大版本升级）有时会把 `testsigning` 关掉。** 表现：更新后驱动加载失败、`0xC0000428`。

**处理**：更新后重新跑 `bcdedit /set testsigning on` + 重启。

### 4.2 关 Secure Boot 的真实代价

| 风险 | 说明 |
|---|---|
| 引导期 rootkit 防护失效 | Secure Boot 的核心作用就是这个 |
| 部分反作弊/DRM 可能拒绝运行 | 少数游戏/流媒体会检测 |
| 公司域策略可能禁止 | 如果是公司机器，可能触发合规告警 |

**只在自用/朋友的个人机器上做。**

### 4.3 杀软可能拦截

**360 / 火绒 / Defender** 可能把"未通过 WHQL 的内核驱动"标记为可疑。

**表现**：驱动加载被拦、或运行中被卸载。

**处理**：把 `RAMBlockCache.sys` 加入杀软白名单（**这是自签名方案的固有代价**）。

### 4.4 蓝屏无兜底

**WHQL 驱动出问题，微软有崩溃遥测和回滚机制；自签名驱动没有。**

**你今天的 6 次蓝屏就是这个代价的直接体现** —— 每次都要手动恢复。**朋友电脑上尤其要提前告知这一点。**

### 4.5 不要在朋友电脑上开回写

**334 §3.6 的 R9**：杀软在场时不要开回写。**朋友电脑的杀软环境不可控** ⇒ **保持 `Features\Flags=0`（直写）**。

---

## §5 当前状态（截至 2026-12-06 03:00）

### 5.1 V11（卷过滤，`src/driver`）

| 项 | 值 |
|---|---|
| 驱动 | **209,920 B / `0971aa26…`**（315 编译件，**未签名**） |
| 部署状态 | 已部署的仍是 **314 签名件 `9991E395`** |
| `SyncReadFill` | **0**（默认，安全） |
| `CachePagingIo` | **0**（熔断后清零） |
| `BootFailCount` | **1**（`=2` 实验崩 5 轮，已熔断） |
| **可用能力** | **`SyncReadFill=1` + `NO_BUFFERING` 读：5.54x（已验证）** |
| 待做 | 部署 315（封堵 `=2` / `CachePagingIo=1` / 修 `grace`） |

### 5.2 V12（minifilter，`src/minifilter`）

| 项 | 值 |
|---|---|
| 代码 | **8 个文件已入库**（`rb_flt_*.c/h` + `.inf` + `.vcxproj`） |
| 编译状态 | **❌ 从未编译过**（只经过 Linux 沙箱 `-fsyntax-only`） |
| 依赖 | 需 Windows + WDK 的 MSBuild（`build.ps1` 不认识它） |
| 目标 | 覆盖**普通 `ReadFile`**（V11 覆盖不到的部分） |
| 签名要求 | **自签名即可**（§1.3） |

### 5.3 两条路的关系

```
V11（卷过滤）  → 覆盖 NO_BUFFERING 读 → 已验证 5.54x → 现在就能用
V12（minifilter）→ 覆盖普通 ReadFile   → 未编译       → 需要 WDK 环境
```

**不要同时装**（双层缓存重复占用内存，失效协议不互通）。**二选一。**

---

## §6 给朋友的部署清单（一页版）

```
前置（朋友电脑，管理员）：
  1. bcdedit /set testsigning on
  2. certutil -addstore -f Root             RAMBoostFS_Root.cer
  3. certutil -addstore -f TrustedPublisher RAMBoostFS_Root.cer
  4. 重启
  5. （若 Secure Boot 开着）BIOS 里关掉

部署：
  6. pnputil /add-driver RAMBlockCache.inf /install
  7. sc query RAMBlockCache        → 期望 RUNNING

验证：
  8. 读一个大文件（>100MB）
  9. 查驱动统计：ReadReq / ChunkCount 是否增长

不要做：
  - 不要拷 .pfx（私钥）
  - 不要开回写（Features\Flags 保持 0）
  - 不要在开着 Secure Boot 的机器上试（会一直 0xC0000428）
```

---

## §7 一句话回答你的问题

> **自签名完全够用，不需要向微软申请任何东西。**
>
> 你只需要保证三件事：**`testsigning on`**、**证书进两个存储区**、**Secure Boot 关掉**。
>
> 这三件事在你自己机器上已经验证过（`TestSigned=1` 跑了 7 次部署），
> 朋友电脑上照 §3 做一遍就行。
>
> **唯一的代价**：Windows 大版本更新可能重置 `testsigning`，以及**蓝屏没有微软兜底** ——
> 后者你今天已经体验了 6 次。
