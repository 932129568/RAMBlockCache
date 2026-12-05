# 318 — 当前全部问题与一次性解决清单（306 已部署，读缓存仍不可用）

- **日期**：2026-12-05 17:30（GMT+8）
- **编号说明**：用户称"317 文档"，但 `317` 已被上游 `317-full-root-cause-closure-2026-12-05.md` 占用，
  按 Gate22 规则本文档实际编号 **318**（下一个 319）。
- **驱动**：`4BF9B01584F303BC3A0C56F6F590FA41A90F9D4BA7627CBCA1B91C5D5CE77E1D`
  （207,584 B，签名后；编译件 `086a1ce2…` / 205,312 B）
- **本文件定位**：**唯一一份"从现在起还要做什么"的执行清单**。315 是事故分析，316 是 304 审查，
  317 是上游的根因声明。**318 记录的是 306 部署之后的真实状态 + 全部剩余项 + 一次性解决路径。**

---

## §0 一句话状态

**306 修好了"开读缓存会崩"的根因，但没有打开读缓存。**
`CachePagingIo` 仍是 `0`（全透传），所以普通文件读一个块都不进缓存——
`ReadReq=0 / ChunkCount=0` 是**正确行为**，不是新缺陷。

---

## §1 为什么"修了还是没用"（必须先统一这一层）

### 1.1 三个条件，缺一个就没有读缓存

| # | 条件 | 代码位置 | 现在 |
|---|---|---|---|
| 1 | 驱动加载 + 卷挂载 + Stream 建立 | `rbattach.c` / PnP | ✔（E/F/N），D 待重启 |
| 2 | 引擎初始化 | `cache.c:240` / `rbattach.c:489` | ✔ `EngineBlockSize=4096` |
| 3 | **`CachePagingIo` 允许分页 I/O 进缓存** | **`rbio.c:452`** | ❌ **=0** |

### 1.2 `=0` 的精确语义

```c
/* CachePagingIo=0: 全透传; =1: 全分页IO; =2: 仅 PASSIVE 分页IO进缓存 */
if ((irp->Flags & IRP_PAGING_IO) &&
    (g_Rb.Config.CachePagingIo == 0 ||
     (g_Rb.Config.CachePagingIo == 2 && KeGetCurrentIrql() != PASSIVE_LEVEL))) {
    RbNoteBypass(ext, RB_BYPASS_PAGING);
    return RbDispatchPassthrough(ext, dev, irp);
}
```

普通文件读（`ReadFile` / 加载 DLL / mmap / 数据库读页）**全部是 `IRP_PAGING_IO`**，
所以在 `=0` 下**全部走透传**。这不是 bug，是 2026-11-06 为规避 0xA 而做的产品策略。

### 1.3 306 修的是"能不能开"，不是"打开"

| 306 做了 | 306 没做 |
|---|---|
| `ERESOURCE` 全宏补 `KeEnterCriticalRegion`（真根因） | **没有把 `CachePagingIo` 拨到 2** |
| 新增第三档 `=2`（仅 PASSIVE 分页进缓存） | 没有验证 `=2` 不崩 |
| 驱动内 `POOL_FLAG_PAGED` → 0（304） | 没有改默认值（保持 0） |

**类比**：306 把刹车修好了，车停在那儿，**钥匙还没拧**。

---

## §2 当前实测状态（17:15 重启后，可复核）

| 项 | 实测值 | 判定 |
|---|---|---|
| boot | 2026-12-05 17:15:23 | — |
| 驱动 mtime | 17:13:06 **< boot** | 新映像已加载 ✔ |
| 驱动 | 207,584 B / `4BF9B015…` | 306 + 签名 ✔ |
| 锚点三处 | `deploy.ps1` / `verify_deploy_signature.ps1` / `.sha256` **全 `4bf9b015`** | 同步 ✔ |
| `BootFailCount` / `BootReachedUser` / `DeploySeq=DeployAck` | 0 / 1 / 3=3 | 健康 ⚠️ ✔ |
| `UpperFilters` | `volsnap,RAMBlockCache` | ✔ |
| `CachePagingIo` / `Enabled` / `CacheSizeMB` | **0** / 1 / 8192 | 安全态 |
| `EngineBlockSize` | **4096** | 引擎已建 ✔ |
| 卷 | `C:a0 E:a1 F:a1 N:a1 D:a0`（17:26 时点） | D 未挂 ❌ |
| `ResumeLetters` | `EFND`（手动 attach D 后被写入） | D 下次重启可挂 |
| 读 128 MB（D，6000 MB 偏移） | 447 MB/s → 6,810 MB/s | **`dReadReq=0` 全程** ⇒ 加速来自 OS 页缓存 |
| 门禁 | ALL GATES PASS | ✔ |

### 2.1 这条数据必须记住

```
PASS1 128MB/0.286s =  447 MB/s   dReadReq=0  dReadBytes=0  dChunk=0
PASS2 128MB/0.019s = 6810 MB/s   dReadReq=0  dReadHit=0    dChunk=0
```

**15 倍加速，驱动统计零增长。** 任何"吞吐比"都不能作为缓存有效性的证据 ——
**唯一判据是 `ReadReq` / `ReadHit` / `ChunkCount` 是否增长**。

---

## §3 全部问题清单（306 后更新，18 项）

### 3.1 P0 — 阻塞客户机可用

| # | 问题 | 位置 | 证据 | 状态 |
|---|---|---|---|---|
| P0-1 | `Copy-Item -LiteralPath "src\*"` 不支持通配符 ⇒ 零文件复制 ⇒ 读到旧完整 INF ⇒ `pnputil 无效` ⇒ 安装失败 | `setup/Install-RAMBlockCache.ps1:389` | 客户机 14:22 日志；`-LiteralPath copied=False / -Path copied=True` | 已修（`a32e062`）+ 306 加"先清 driver 目录"；**客户机未复装** |
| P0-2 | 自签名驱动（`CN=RAMBoostFS Root`，非 WHQL）+ 家庭版 + Secure Boot ⇒ 内核拒绝加载 | 部署链 / BIOS | `TestSigned=1`；客户机 `Windows 11 家庭中文版 Build 26300` | 306 加 `$isSelfSigned` 检测；**未在客户机验证** |

### 3.2 P1 — 阻塞核心功能

| # | 问题 | 位置 | 证据 | 状态 |
|---|---|---|---|---|
| **P1-1** | **读缓存需要 `CachePagingIo=2`，默认仍是 0** | `rbio.c:452`；默认值来自 `RBTZeroMemory(&cfg)` ⇒ 0 | §1.2 / §2.1 | **未开**（唯一让读缓存工作的开关） |
| **P1-2** | 0xA 的 H2 疑点：`P1=0xFFFFAB0D00000000` 低 32 位全 0 无解释 | dump `120526-32906-01.dmp` | 315 §3/§4 | 306 修了 H1（`ERESOURCE`+`PAGED`），**H2 未排他** |
| P1-3 | `Parameters` 安装后被重置为 4 个基线值 | 安装器 / 驱动 / 日志三方都不认 | 12:35 vs 13:06 对比 | 306 写 5 个默认值缓解；**责任方仍未定位** |
| P1-4 | 引擎 NULL 真因未定位（`CacheSizeMB=0` 时，尽管 `cache.c:246` 会把 0 换成 16 GB） | `rbattach.c:489` | 14:0x 实测 | 306 删无效 `initMb`、安装器设 `CacheSizeMB=2048` 绕开；**真因未查** |
| P1-5 | daemon 退出后无人拉起 | 计划任务 | 15:00 实测 20+ 分钟不恢复 | 306 加 5 分钟 watchdog；**本机任务未重注册** |
| **P1-6（新）** | **`ResumeLetters` 在 17:15 重启后变成空字符串** ⇒ 巡检无卷可挂 ⇒ E/F/N/D 全不挂 | `Parameters\ResumeLetters` | 17:18 读到 `''`；`AutoAttach=1` 后变 `EFN` | **原因未定位**（`deploy.ps1` 的 `$reset` 列表不含它；`SET_CONFIG` 也不写它） |

### 3.3 P2 — 潜在缺陷

| # | 问题 | 位置 | 证据 | 状态 |
|---|---|---|---|---|
| P2-1 | `SET_CONFIG` 对缺失字段不保留现值（清 0） | 驱动 `DecodeConfig`；daemon `encode_config_payload` | 14:0x 实测两方向被清零 | 306 修了 **daemon 侧**（先 `GET_CONFIG` 预填充）；**驱动侧未变** |
| P2-2 | ~~`FilterArmed` 路径分裂~~ | — | **316 已核实为误判**：`boot_guard.ps1:9` 的 `$svc` 含 `Parameters` | **不是缺陷** |
| P2-3 | `AutoMemory` 与 `CacheSizeMB` 优先级未定义 | 驱动配置 | 13:06 `AutoMemory=1/CacheSizeMB=0` ⇒ 引擎 NULL | 306 写明契约（`dynamic_limit` 主导）；**未验证** |
| P2-4 | 安装路径两套：离线包 `DEMAND_START` vs `deploy.ps1` `BOOT_START` | INF 注释 / `deploy.ps1` | 实测 `StartType=Boot` | **不可混用**；未真机对比验证 |
| P2-5 | J-1：内联命中不喂 `RbPrefStream` | `rbio.c` | 312 遗留 | 306 已修（`RB2F_PREFETCH\|RB2F_THERMAL` 时调 `RbFeatOnRead`）；**未验证** |
| P2-6 | `rbio_worker.c:252` 直读准入 `len<=32MB` | `rbio_worker.c:252-264` | 302 引入 | 306 核实"只在 miss 路径、仍走 `RbFeatOnMiss` + 回填"；**当前 `=0` 下不影响结论** |
| P2-7 | 安装器 `Remove-Item -ErrorAction SilentlyContinue` 新静默点 | `Install-RAMBlockCache.ps1` | 306 同时加了 `-ErrorAction Stop` + 双向 SHA-256 | 已修（306）；**未真机验证** |

### 3.4 D — 运行纪律（非代码）

| # | 事项 |
|---|---|
| D-1 | `D:\大模型\` 是红线目录，测速/读文件一律绕开 |
| D-2 | **`CachePagingIo` 不得默认开启**（315 §11 R-BSOD-1） |
| D-3 | PS7 会话里跑 `.cmd` 会污染 5.1 的 `PSModulePath`（安装器已改用 .NET 哈希） |
| D-4 | **判据只认驱动统计**（`ReadReq`/`ReadHit`/`ChunkCount`），不认吞吐比（§2.1） |

---

## §4 根因链（从"读不走缓存"一路到"为什么不敢开"）

```
① 普通文件读 = IRP_PAGING_IO
        ↓
② rbio.c:452  CachePagingIo==0 ⇒ 全部 RbDispatchPassthrough
        ↓
③ 所以 ReadReq / ChunkCount 恒 0  →  读缓存不存在
        ↓
④ 要工作必须 =1 或 =2
        ↓
⑤ =1 曾在 15:26 触发 0xA（IRQL 2 读 paged 地址）
        ↓
⑥ 306 修了 ERESOURCE 缺 KeEnterCriticalRegion（真根因）
   + 304 把 3 处 POOL_FLAG_PAGED 改为 NON_PAGED
        ↓
⑦ 新增 =2（仅 PASSIVE 分页进缓存），风险低于 =1
        ↓
⑧ 但 =2 从未被真机验证；且 SET_CONFIG 会把值持久化
        ↓
⑨ 若 =2 仍崩 → 每次引导都崩；BOOT_START 驱动在安全模式也加载
   → 可能只能 PE / WinRE 改离线 hive
        ↓
⑩ 所以当前停在"能开但未开"，需要一次有退路的验证
```

---

## §5 一次性解决清单（按依赖排序，每条给具体动作）

> 用户要求"一次性解决"，以下按**依赖关系**排列，不能跳步。

### 第 0 步（已完成，待确认）：306 稳定

- 动作：重启后确认驱动 `4BF9B015`、`BootFailCount=0`、`UpperFilters` 含驱动、四卷可挂。
- 判据：`GET_STATS.EngineBlockSize=4096`；`/api/health.driverConnected=true`。

### 第 1 步：让 D 真正挂上（**只需重启**）

- 前置：`ResumeLetters='EFND'`（已就位，17:26 确认）。
- 动作：重启，等 40 s。
- 判据：`GET_VOLUMES` 里 `D:a1`，且 `ResumeLetters` 含 `D`。
- 若仍失败：查 `rbattach.c:569` 的"永久跳过"路径（几何实测失败），需要驱动日志。

### 第 2 步：给 `CachePagingIo=2` 准备退路（**必须先做**）

- 动作：确认能进 **PE / WinRE**；确认 `RB-restore-paging.cmd` 可执行（已入库）。
- 判据：能在 PE 里 `reg load` 挂载 `SYSTEM` hive 并改 `Parameters\CachePagingIo=0`。
- **没有这一步，不要做第 3 步。**

### 第 3 步：验证 `CachePagingIo=2`

- 动作：`POST /rb/rpc {method:2, params:{…全量23字段, CachePagingIo:2}}`（**必须全量**，否则 P2-1 会清字段）。
- 判据（三条同时）：
  1. `/api/stats` 的 `ReadReq` 增长
  2. `ChunkCount > 0`、`CurBytes > 0`
  3. 第二遍读同一区段时 `ReadHit > 0`
- 失败处置：重启 → 若崩溃则跑 `RB-restore-paging.cmd`（或 PE 改注册表）。

### 第 4 步：把 `=2` 变成默认（**只有第 3 步通过才做**）

- 动作：安装器默认配置加 `CachePagingIo=2`（`Install-RAMBlockCache.ps1` 的 `$defKv` 数组 + `ramboostsetup.c` 的默认表）。
- 理由：否则每台新机器都要手动设，等于产品默认不可用。
- 判据：全新安装后 `GET_CONFIG.CachePagingIo=2` 且 `ReadReq` 增长。

### 第 5 步：客户机复验（P0-1 + P0-2）

- 动作：客户机删 `C:\Program Files\RAMBlockCache\driver\` → 用最新包安装。
- 判据：日志出现 `isPnpInf=False`；重启后 `driverConnected=true`。
- 若 `driverConnected=false`：查 `testsigning` 与 Secure Boot（306 已加自签名检测，但 BIOS 关闭 Secure Boot 需人工）。

### 第 6 步：定位三条"未知原因"

| 未知 | 需要什么 |
|---|---|
| `Parameters` 被重置（P1-3） | 安装前后各导一份 `Parameters` 全量快照，diff 出被删的键；用 Process Monitor 抓 `RegDeleteValue` |
| 引擎 NULL 真因（P1-4） | 在 `rbattach.c:489` 前后加一次性 `RbLog`（`cfg.max_bytes` / `rb_engine_create` 返回值 / `RbStartIoWorkers` 结果），复现一次读日志 |
| `ResumeLetters` 变空（P1-6） | 同上，抓谁写 `Parameters\ResumeLetters`（`RbLoadResumeLetters` 只读；attach 成功才写） |

### 第 7 步：H2 查清（P1-2）

- 动作：分析 `C:\Windows\MEMORY.DMP`（3,084,477,619 B），需联网拉 ntoskrnl 符号。
- 判据：拿到栈，确认 `P1=0xFFFFAB0D00000000` 的来处。
- 若确认无截断，则 306 的修复可视为完整，`=2` 的风险进一步降低。

### 第 8 步：打包分发

- 前置：第 1–5 步全绿。
- 动作：`src\scripts\build_setup.ps1` → 验证 `SHA256SUMS.txt` 全 pas → 同步桌面。
- 注意：驱动锚点已变 `4bf9b015`，需确认 dist / sidecar / 两脚本常量 / System32 **五值一致**。

---

## §6 风险与前置条件

| 风险 | 触发 | 后果 | 约束 |
|---|---|---|---|
| R-BSOD-1 | `CachePagingIo=1` | 2 分钟内 0xA | **永不使用 1**，只用 2 |
| R-BSOD-2 | `=2` 未验证即设 | 可能循环崩、进不了系统 | 必须先有 PE/WinRE 退路（第 2 步） |
| R-DATA-1 | `WriteBack=1` + 杀软 | I47 族 | 保持 0 |
| R-INST-1 | 两种安装路径混用 | 服务启动类型被改写 | 择一 |
| R-TEST-1 | 用吞吐比证明缓存 | 把 OS 页缓存当成产品效果 | 只认驱动统计 |

---

## §7 未验证项（R7）

- 306 的 `ERESOURCE` 修复**未经 `=2` 条件下的真机验证**（只验证了 `=0` 下稳定）。
- H2 未排他（§5 第 7 步）。
- 客户机（P0-1/P0-2）未复验。
- `AutoMemory` / `CacheSizeMB` 优先级契约（P2-3）只在注释里，无运行证据。
- 安装器两套启动类型（P2-4）未做真机对比。
- D 卷能否在重启后由巡检成功挂载（`ResumeLetters='EFND'` 只是"应该能"，不是"已验证"）。
- `Parameters` 重置、引擎 NULL 真因、`ResumeLetters` 变空——三条均**无责任方**。

---

## §8 本节给"一次性解决"的一句话总结

**按顺序做**：重启验 D → 备 PE 退路 → 设 `=2` 验 `ReadReq`/`ReadHit` → 通过则把 `=2` 写进安装器默认 →
客户机复验 → 再查三条未知原因与 H2 → 最后打包。

**任何一步失败都停在原地**，不要跨步——尤其不要在没退路时设 `=2`。
