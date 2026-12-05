# 340 — V12.2 极致企业级架构迭代与定检门禁（对标并超越竞品）

- **日期**：2026-12-06
- **目标**：在 `339`（V12.1）基础上继续做无妥协深度迭代，补齐企业级存储缓存的最后几块关键拼图，并新增自动化静态契约门禁 `check_v12_minifilter_contract.py`。

---

## 1. V12.2 新增极致工程特性

1. **64B 对齐 `per-CPU` 零伪共享计数槽（`rb_flt_common.h`）**：
   - `RB_FLT_CPU_SLOT CpuSlots[64]`（`C_ASSERT(sizeof == 64)`），在多核高频 FastIo / L2 命中与预读路径彻底消除跨核原子指令 RFO 乒乓；端口 `RB_FLT_CMD_GET_STATS` 聚合全核计数。
2. **FastIo 零 IRP 命中上限扩至 `64 KB`（`rb_flt_io.c` + `FastIoBufLa`）**：
   - 新增 `64 KB` 非分页 Lookaside 暂存池，覆盖 4K–64K 全部高频应用/数据库/编译器缓冲读，直接命中返回 `FLT_PREOP_COMPLETE`，零 IRP 分配。
3. **跨重启持久化 L2 索引（`rb_flt_l2.c`）**：
   - L2 容器尾部持久化 `RB_FLT_L2_HDR`（Magic `'RBL2'` + 头 CRC32 + 全量索引 CRC32），在 `RbFltL2Init` 自动校验恢复、`RbFltL2Shutdown` 自动落盘，实现真正的跨重启零冷启动。
4. **Windows 低内存事件自动收缩（`rb_flt_main.c`）**：
   - 监听 `\KernelObjects\LowMemoryCondition`，在系统内存吃紧时自动置 `LowMemActive=1` 暂停预读/回填、刷脏并调用 `rb_engine_set_budget` 减半收缩；压力解除后自动恢复预算；同时新增端口命令 `RB_FLT_CMD_SHRINK` 支持主动在线收缩。
5. **自适应阶梯异步顺序预读（`rb_flt_pref.c`）**：
   - 按 `SeqStreak` 动态爬坡：`2..3 -> 256 KB`、`4..7 -> 512 KB`、`>= 8 -> 1 MB`，并在提交 L1 后按 64 KB 块批量晋升 L2。
6. **新增 V12 自动化定检门禁（`src/scripts/check_v12_minifilter_contract.py`）**：
   - 机器强制校验 `POOL_FLAG_PAGED` 零命中、`PAGING_IO` 双侧透传、禁止 `ZwReadFile`/`ZwWriteFile` 重入、8 类一致性回调全登记、以及 `sources.manifest.json` 与 `RAMBlockCacheFlt.vcxproj` 逐项一致。

---

## 2. 验证边界

- **Linux 沙箱已通过**：`POOL_FLAG_PAGED` 扫描（0 命中）、`gcc -std=c11 -O2 -Wall -Wextra -Werror -fsyntax-only src/core/*.c`、编码契约、`tools/audit_sweep.py --all --fail-on-high`（0 HIGH），以及包含新增 `check_v12_minifilter_contract.py` 在内的 **25 项可运行 `src/scripts/check_*.py` 门禁全绿**。
- **Windows 环境待完成**：执行 `build\build.ps1 -Target minifilter` 编译 `RAMBlockCacheFlt.sys`，签名后通过 `deliverables/RB-friend-deploy.cmd -Track V12` 部署，并在启用 Driver Verifier（Special Pool + Pool Tracking + Force IRQL Checking + I/O Verification）的虚拟机中完成 HLK/IFSTest 级压力验证。
