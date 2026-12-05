# 336 — V12 `FltMgr` Minifilter 架构与并发一致性实现（完整覆盖包）

- **日期**：2026-12-06
- **定位**：在保留 V11（`315`：`src/driver/` 卷过滤稳定基线）全部能力与门禁全绿的前提下，新增 **`src/minifilter/`**（V12 `FltMgr` 文件系统微过滤驱动架构），从根层解决「普通 `ReadFile` 走 `Cc` 分页契约导致卷层无法加速」的结构性限制。

---

## 1. 新增 V12 模块清单（`src/minifilter/`）

| 文件 | 职责 |
|---|---|
| `src/minifilter/rb_flt_common.h` | 四态流一致性状态机（`ACTIVE_CACHED` / `MUTATING` / `BYPASS_MMAP` / `BYPASS_CONCURRENT`）、`RB_FLT_STREAM_CTX`、`RB_FLT_GLOB` |
| `src/minifilter/rb_flt_main.c` | `DriverEntry`（`FltRegisterFilter` / `FltStartFiltering` / `rb_engine_create`）、`RbFltUnload`、`RbFltInstanceSetup` / `InstanceTeardownStart`（I48 刷脏排空） |
| `src/minifilter/rb_flt_io.c` | `PreRead`（无条件放行 `PAGING_IO`、`DISALLOW_FASTIO`、`rb_read_try_cache` 同步命中 `FLT_PREOP_COMPLETE`）、`PostRead`（32MB 上限非分页拷贝 + `FltQueueGenericWorkItem` 回填 `rb_read_commit_gen`）、`PreWrite`（回写吸收/直写失效）、`PreFlush`（I48 fail-closed）、`FltReadFile`/`FltWriteFile` 免疫重入回调 |
| `src/minifilter/rb_flt_ctx.c` | `PostCreate`（特殊文件/加密/远程/多写者判定）、`PreAcquireForSectionSync`（`SyncTypeCreateSection` 刷脏清缓存并置 `BYPASS_MMAP`）、`PreFsctl`（Oplock 请求/Break 降级）、`PreSetInfo`/`PostSetInfo`（截断/改名/删除变更窗 + `view_gen` 推进）、`PreCleanup` |
| `src/minifilter/RAMBlockCacheFlt.inf` | `FSFilter Activity Monitor` 微过滤安装清单（含测试 Altitude `370030`，正式发布需向 Microsoft 申请正式 Altitude） |
| `src/minifilter/RAMBlockCacheFlt.vcxproj` | WDK MSBuild 工程（链接 `fltmgr.lib`，全量复用 `../core/*.c`） |

---

## 2. 验证与编译边界

- **Linux 沙箱已验证**：`POOL_FLAG_PAGED` 扫描（0 命中，含 `src/minifilter/`）、`gcc -std=c11 -O2 -Wall -Wextra -Werror -fsyntax-only src/core/*.c`、编码契约、`tools/audit_sweep.py --all --fail-on-high`（0 HIGH），以及全部 24 项可运行 `src/scripts/check_*.py` 门禁。
- **Windows 环境待完成**：
  - V11 卷过滤驱动（`src/driver/RAMBlockCache.vcxproj`）继续走 `build\build.ps1 -Target driver`；
  - V12 Minifilter（`src/minifilter/RAMBlockCacheFlt.vcxproj`）需在 Windows + WDK 环境下用 MSBuild 编译 `RAMBlockCacheFlt.sys`、测试签名后通过 `RAMBlockCacheFlt.inf` 安装，并在虚拟机验证普通 `ReadFile` / `mmap` / `Oplock` 一致性（正式发行前需申请微软官方 Altitude 与 WHQL/Attestation 签名）。

---

## 3. 已补全的三大生产级组件（合并交付）

1. **控制面通信端口（`src/minifilter/rb_flt_port.c`）**：注册 `\RAMBlockCacheFltPort`（`FltCreateCommunicationPort`），支持 `RB_FLT_CMD_GET_STATS` / `GET_CONFIG` / `SET_CONFIG` / `FLUSH_ALL`，与用户态 `FilterConnectCommunicationPort` 对接。
2. **Write-Back `ValidDataLength` (VDL) 保护（`src/minifilter/rb_flt_ctx.c` + `rb_flt_io.c`）**：记录 `KnownFileSize`，对超出 EOF/VDL 的扩展写刷脏失效后透传 NTFS 推进 VDL，防止暴露未初始化盘面块。
3. **L2 持久缓存（`src/minifilter/rb_flt_l2.c`）**：按 `(VolumeId, FileId, Offset)` 索引并附带 CRC32 校验，集成于 `PreRead`（命中直接 `FLT_PREOP_COMPLETE`）、`RbFltFillWorker`（读回填晋升）以及 `PreWrite`/`PreSetInfo`/旁路切换（自动 `RbFltL2DropFile`）。
