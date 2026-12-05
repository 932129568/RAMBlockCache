# 314 — 缺陷报告：读缓存零参与，驱动对读路径无加速效果

- **日期**：2026-12-05 14:20（GMT+8）
- **环境**：Windows 11 专业版 Build 26300 / x64 / 65,239 MB RAM
- **驱动**：`ed55cbd5fd7be3dff043d67beb75fd359f8e20a5bfa265d27f9d507fe60724ac`
  （207,072 B / 签名 Valid / `CN=RAMBoostFS Root`）
- **daemon**：`native-rust-v11`，`/api/health` `driverConnected=true`
- **引导状态**：`UpperFilters=volsnap,RAMBlockCache` / `BootFailCount=0` /
  `BootReachedUser=1` / `DeploySeq=DeployAck=2` / `SafeMode=0`
- **触发方式**：全功能测试 + 速度对比测试（用户指令）

---

## §1 摘要

用户态功能全部可用（HTTP 端点、RPC 全方法、配置往返、卷热插拔、引擎初始化）。
但 **RAMBlockCache 的读缓存对实际 IO 零参与**：

- 200 MB 冷读后再读同一区段，吞吐从 **477 MB/s → 6,288 MB/s（13.18×）**，
  但驱动统计 `ReadReq` / `ReadHit` / `ReadHitBytes` / `ChunkCount` **全程零增长**。
- ⇒ 该加速**全部由 Windows 页缓存提供**，与本产品无关。
- ⇒ **当前版本不具备读加速能力**，不能作为「内存加速器」交付。

> **2026-12-05 15:28 更新（关键收敛）**：本报告列出的三个候选根因，已被一次**内核崩溃**大幅收敛。
> `rbio.c:451` 的 `CachePagingIo` 开关正是那个"准入闸"：设为 1 后 **2 分钟内必现 `0xA` 蓝屏**
> （IRQL 2 读 paged 地址 `0xFFFFAB0D00000000`）。dump 取证与完整分析见
> `deliverables/315-paging-io-bsod-2026-12-05.md`。
> ⇒ 结论从"未定位根因"变为：**分页 IO 缓存路径存在 paged-at-DISPATCH 违规（候选 H1/H2）**，
> 在修复前读缓存**不可开启**。

---

## §2 现象与复现

### 2.1 复现命令（用户态，无需管理员）

```powershell
function Rpc($m,$pp){ $b=@{method=$m}; if($null -ne $pp){$b.params=$pp};
  Invoke-RestMethod -Uri 'http://127.0.0.1:5199/rb/rpc' -Method Post `
    -ContentType 'application/json' -Body ($b|ConvertTo-Json -Depth 6 -Compress) }

$f='D:\下载\ComfyUI-aki-v3.2\ComfyUI-aki-v3.2\ComfyUI\models\checkpoints\RealVisXL_V4.0.safetensors'
# 读 200MB（偏移 1000MB，冷区），再读一遍同一区段
$fs=[IO.File]::OpenRead($f); $fs.Seek(1000MB,'Begin')|Out-Null
$buf=New-Object byte[] (4MB)
$sw=[Diagnostics.Stopwatch]::StartNew()
$done=0; while($done -lt 200MB){ $n=$fs.Read($buf,0,$buf.Length); if($n -le 0){break}; $done+=$n }
$sw.Stop(); $fs.Dispose()
(($done/1MB)/$sw.Elapsed.TotalSeconds)   # 第一遍吞吐
(Rpc 1 $null).data | Select ReadReq,ReadHit,ReadBytes,ReadHitBytes,ChunkCount
```

### 2.2 实测数据

| 轮次 | 数据量 | 耗时 | 吞吐 | 驱动统计增量 |
|---|---|---|---|---|
| 冷读（首次） | 200 MB | 0.419 s | **477 MB/s** | `dReadReq=0` `dReadBytes=0` `dReadHit=0` `dChunk=0` |
| 重复读同区段 | 200 MB | 0.032 s | **6,288 MB/s** | `dReadReq=0` `dReadBytes=0` `dReadHit=0` `dReadHitBytes=0` `dChunk=0` |
| 加速比 | | | **13.18×** | **零增长** |

### 2.3 补充：小块读同样不计数

同一文件偏移 700 MB 处，4 KB × 4,000 次（冷区），连读两遍：

```
PASS1: ReadReq=0 ReadHit=0 ChunkCount=0 CurBytes=0
PASS2: ReadReq=0 ReadHit=0 ChunkCount=0 CurBytes=0
```

⇒ 不是「大读直通」策略，而是 4 KB 读也不进入缓存。

### 2.4 反证：读路径并非从未工作

| 时点 | 驱动统计 | 说明 |
|---|---|---|
| 13:06（安装后首次健康检查） | `ReadReq=3` / `ReadHit=2` / `ReadHitBytes=16384` | 读**曾经**进过缓存 |
| 14:16（本次重启后静态） | `ReadReq=1` / `ChunkCount=1` | 开机有极少量读进了缓存 |

⇒ 读路径**是通的**，只是实际业务 IO 无法进入。这排除了「功能未实现」，
指向「某条准入闸把绝大多数读拦掉了」。

---

## §3 已排除的可能（全部有代码或实测依据）

| # | 候选原因 | 依据 | 判定 |
|---|---|---|---|
| 1 | 缓存大小未设置（引擎为 NULL） | `CacheSizeMB=8192`；`GET_STATS` 回 `EngineBlockSize=4096`（该值 0 ⟺ eng==NULL）、`EffectiveCacheMB=8192` | 排除 |
| 2 | 读方向开关关闭 | `GET_CONFIG.ReadCacheEnabled=1`；`GET_VOLUMES` D `ReadEnabled=1`；`rbio.c:437` 的两项均为真 | 排除 |
| 3 | 大块旁路闸 `MaxCacheIoKB` | `rb_common.h:68` `RB_MAX_CACHE_IO_KB_DEF=65536`（KB，即 64 MB）；`rbdriver.c:1365-1370` 钳位 8192~131072；实测 IRP 为 4 MB / 4 KB，远小于门值 | 排除 |
| 4 | 卷未挂载 / 未绑定 | `GET_VOLUMES` D `Attached=1` `Bound=1` `WriteMode=1`；本轮为 PnP 挂载（`ResumeLetters=D` + 30 s 巡检 `RbAutoAttachSweep`） | 排除 |
| 5 | 引擎/服务未起 | `Get-Service RAMBlockCache` = Running/Boot；`mode=kernel-active` | 排除 |
| 6 | 手动 attach 导致 Stream 未建（上一轮的因） | 上一轮 `ATTACH_VOLUME` 后 `ReadReq` 恒 0；本轮改由 PnP 挂载后 `ReadReq` 仍 0 | 已修复但不充分 |

> 附：`rbctl.c:597` 的注释已承认「（`WriteMode`/`ReadEnabled`/`WriteEnabled`）静默丢失，
> 落到设备创建默认值」——手动 RPC `ATTACH_VOLUME` 的局限是已知缺陷，本次已绕开。

---

## §4 候选根因（需内核侧证据定论）

### C-1 `rbio.c:425-433` 旁路条件之一为真 ⇒ 全量透传

```c
if (ext->Magic != RB_EXT_MAGIC || g_Rb.PanicPassthrough ||
    !ext->IsAttached || !ext->Stream || ext->Removed || g_Rb.Unloading ||
    !g_Rb.Config.Enabled || !ext->GeometryValid) {
    if (!ext->Stream || !ext->GeometryValid) RbNoteBypass(ext, RB_BYPASS_STREAM_GEOMETRY);
    return RbDispatchPassthrough(ext, dev, irp);
}
```

`IsAttached` / `Config.Enabled` 已确认；**`ext->Stream` 与 `ext->GeometryValid` 无法从用户态读取**。
`rbattach.c:911` 的注释记录了同类病史：

> 「首次几何实测在卷 ready 之前就跑了，`GeometryValid=FALSE`」

`GET_STATS.GeometryRebuildCount=0` / `GeometryRebuildLastStatus=0` / `LastGeometryRebuildUtc=0`
—— 几何重建从未执行（首次实测不计入该计数，因此**不能据此判定 GeometryValid 为假**，
只能列为候选）。

### C-2 `RbFeatAdmit()` 进程准入把发起进程判为「不缓存」

`rbio.c:478` 附近的注释记录了同类坑：

> 「worker 属于 System 进程，`PsGetCurrentProcess()` 返回 “System”，重判必然放行 ——
> 排除进程被内联拒绝后 goto workerpath，worker 又放行并命中缓存（124 号 T4 实测
> MSMPENG.EXE 仍 18/18 命中）」

本次读由 `pwsh.exe` 发起，正常用户进程；但 `ProcessExclude` / `Feature\Flags` 曾被安装器重置，
运行时 `g_Rb2Flags` 与注册表可能不同步。

### C-3 读 IRP 未到达卷过滤设备

`InstanceCount=8`，5 个卷（C/E/F/N/D）。`Attached=1` 是驱动内部状态，
**不等于过滤设备（Filter DO）已插入卷 IO 栈**。确认需要 `!devstack` 或 WinDbg。

---

## §5 影响评估

| 维度 | 影响 |
|---|---|
| 读加速 | **完全无效**（本产品的核心价值） |
| 写加速 | 不适用（当前 `WriteBack=0` 直写姿态；写不缓存是设计） |
| 数据安全 | **无风险**：读路径透传，等同于没有驱动；写路径直写，无脏数据滞留 |
| 用户态功能 | 全部正常（见 §6） |
| 交付可用性 | **不可作为加速器交付**；可作「驱动/服务/界面框架」交付 |

---

## §6 全功能测试结果（用户态，全部 PASS）

| 类别 | 覆盖 | 结果 |
|---|---|---|
| HTTP 只读 | `/api/health` `/api/volumes` `/api/stats` `/api/metrics` `/api/policy` `/api/config` `/rb/bootcfg` `/rb/rbfeat` `/rb/logs` | 全部 200，`ok/status=0` |
| HTTP 写 | `POST /api/config`（玻璃档位/让出阈值）、`POST /rb/l2`、`POST /rb/excl` | `status=0` |
| RPC 全方法 | `GET_STATS(1)` `SET_CONFIG(2)` `FLUSH(3)` `GET_CONFIG(4)` `SET_VOLUME(6)` `GET_VOLUMES(7)` `ATTACH_VOLUME(8)` | 全部 `status=0` |
| 配置往返 | `SET_CONFIG` → `GET_CONFIG` 逐字段一致 | PASS |
| 卷热插拔 | `ATTACH_VOLUME Attach=0` → `Attach=1`，D 恢复 `Attached=1/Bound=1` | PASS |
| 引擎初始化 | `SET_CONFIG.CacheSizeMB>0` ⇒ `EngineBlockSize=4096`、`EffectiveCacheMB=8192` | PASS |
| 部署/引导链 | `UpperFilters` 含本驱动、六项基线自洽（见 §0.29）、`SafeMode=0` | PASS |

---

## §7 顺带发现的 P1：`SET_CONFIG` 对缺失字段不保留现值

**现象**：手工发 `POST /rb/rpc {method:2, params:{Enabled,WriteBack,CacheSizeMB,BlockSize,TinyLFU}}`
（只传 UI 表单里的 5 个字段）后，`GET_CONFIG` 回读：

```
ReadCacheEnabled = 0     ← 被重置
WriteCacheEnabled = 0    ← 被重置
```

**后果**：`rbio.c:437` 立即判定方向关闭 ⇒ 读全透传。**这会让人误以为「缓存不工作」，
实际是被自己的配置调用关掉了**。

**影响面**：前端 `config-orchestrator.ts:160` 传的是完整 `RbConfig`（含两个方向字段），
所以 **UI 路径不会踩**；但任何脚本 / 第三方集成 / 手工 RPC 都会踩。

**建议**：驱动侧对缺失字段保留现值（`DecodeConfig` 先读现值再覆盖），
或协议层把 `ReadCacheEnabled`/`WriteCacheEnabled` 标为必填并在缺失时返回错误。

---

## §8 修复建议（按代价排序）

| 方案 | 动作 | 代价 | 能确定什么 |
|---|---|---|---|
| **A（推荐）** | 把 `RbNoteBypass` 的 `RB_BYPASS_*` 原因码通过 `/rb/logs` 或 `GET_STATS` 保留字段导出 | 一次 编译→签名→部署→重启 | **直接看到哪一条闸拦住了读** |
| B | 管理员跑 `ramboostctl status` / `rbfeatctl` 看现成诊断 | 一次 UAC，无需重启 | 可能只给汇总，不一定含旁路原因 |
| C | WinDbg `!devstack \Device\HarddiskVolumeX` 查过滤设备栈 | 需内核调试环境 | 确认 C-3（IRP 是否到达） |
| D | 在 `RbDispatchPassthrough` 里对 `IRP_MJ_READ` 加一次性计数（与 `ReadReq` 对照） | 一次部署 | 区分「没到驱动」与「到了但被旁路」 |

**A 与 D 可合并做一次部署**：既导出旁路原因码，又在透传路径加读计数。
两者相加即可一次性回答「读到底走到哪一步」。

---

## §9 未验证 / 限制（R7）

- 本次测速**未绕过 Windows 页缓存**（无 `FILE_FLAG_NO_BUFFERING`，需要管理员 + 512 字节对齐）。
  因此 6,288 MB/s 与 13.18× **是 OS 缓存的效果，不能作为产品性能数字**。
- `ext->Stream` / `ext->GeometryValid` 无法从用户态读取，C-1 只是候选。
- 未做写回模式（`WriteBack=1`）测试：R9 要求杀软在场不开回写，本轮保持 `WriteBack=0`。
- 未测 L2（`RB2F_L2`）、预取（`RB2F_PREFETCH`）、热区（`RB2F_HOT`）：这些依赖读路径先生效，
  读路径不通时其结论无意义。
- 未测 4K 随机读 / 混合读写：同上。
- 本报告**不宣称**任何性能提升数字，也不宣称「已定位根因」。
