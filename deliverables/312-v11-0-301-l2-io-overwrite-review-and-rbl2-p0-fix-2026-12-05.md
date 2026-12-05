# 312 — v11.0.301 L2_IO 覆盖审查：2 处缺陷（含 1 处蓝屏级）已修 + 全门禁

- **日期**：2026-12-05 11:50（GMT+8）
- **输入包**：`C:\Users\陈\Downloads\RAMBlockCache_V11_0_301_L2_IO_Complete_Overwrite.zip`（2,207,940 B / 485 条目）
- **上游指令**：用户「覆盖」→「直接覆盖」
- **本报告结论**：覆盖已落地；**包内 2 处缺陷**（`rbL2.c` 无限自递归 / 记录池永不解引用）已就地修复；
  `BUILD OK` + `ALL GATES PASS`。**驱动未签名、未部署、未上机** ⇒ 无运行时证据。

---

## §1 覆盖结果

481 个可比对文件（485 条目扣除本次临时校验脚本 3 个 + 其输出 1 个）：

| 分类 | 数量 |
|---|---|
| 逐字节一致 | 475 |
| **内容变更** | **6** |
| 包内新增（仓库原本没有） | 0 |
| 包内缺失（仓库有、包未含） | 0 |

> 比对口径：双向 walk 仓库与暂存区，跳过 `.git / node_modules / bin / obj / out / redist / __pycache__ / .vs / x64 / Debug / Release`
> 与二进制扩展名；两侧同文件算 SHA256 全文对比。脚本 `Downloads\_v11301_stage\_diff.py`（仓库外，不入库）。

## §2 六个变更逐项审查

| # | 文件 | 行数 | 改动内容 | 审查结论 |
|---|---|---|---|---|
| 1 | `src/core/cache.c` | −2 | 删除嵌套重复的 `#ifdef RB_POISON_NEW_CHUNKS`（外层同名判断已存在） | 纯清理，无行为变化 |
| 2 | `src/driver/rbio.c` | +14 −5 | 内联全命中快路径的 `RbFeatOnRead` 由「无条件调用」改为「未准入 / 映射失败 / `!allHit` / `RB2F_THERMAL` 时调用」 | 语义变化，见 §5 待判断 |
| 3 | `src/driver/rbio_worker.c` | +27 −13 | ① `RbReadMissRange` 直读快路径准入由 `len>=64KB && 全覆盖` 改为 `全覆盖 && len<=32MB && me<=DiskSize`；② worker 出队改为单次持锁批量摘 ≤8 条 | ① 见 §3；② 顺序性不变（同一 worker 串行 dispatch），`w->Pending` 批量扣减持锁内完成 ✔ |
| 4 | `src/driver/rbL2.c` | +95 −13 | ① CRC32 单表 → slicing-by-4；② 新增 16 槽记录缓冲池；③ `s_Stamp` 改 `InterlockedIncrement` | ① 已验证等价（§4）；② **含缺陷，见 §3**；③ `s_Stamp` 声明为 `ULONG`（`rbL2.c:84`），与 `volatile LONG*` 同宽同对齐，合法 |
| 5 | `src/scripts/buffer_write_baseline.txt` | +4 −1 | Gate14 基线登记 2 行（`for (i = 0; i < 256; i++)` / `while (batchN < 8 ...)`） | 与代码改动同步，Gate14 PASS |
| 6 | `src/ui/web/src/components/ui/icons.tsx` | 0 | **内容零变化**：仅换行由 CRLF 归位为 LF（`git diff` 为空） | `aria-hidden` 仍只 1 处（`:9`），上一轮 311 的修复未被回退 ✔ |

## §3 包内 2 处缺陷（本次修复）

### P0 — `RbL2RecPut` 无限自递归（蓝屏级）

**位置**：`src/driver/rbL2.c` `RbL2RecPut()` 尾部。

```c
static VOID RbL2RecPut(PRB2_L2HDR rec)
{
    ...
    for (idx = 0; idx < RB2_L2_POOL_SLOTS; idx++) {
        if (s_L2RecPool[idx] == rec) { InterlockedAnd(...); return; }
    }
    RbL2RecPut(rec);          /* ← 自递归，无终止条件 */
}
```

**触发条件是活路径，不是理论**：

1. `RbL2RecGet()` 在 16 槽全被同时占用时走 fallback `return (PRB2_L2HDR)Rb2Alloc(RB2_L2REC);` —— 返回**池外指针**。
2. 该指针在 `RbL2RecPut` 的循环里永远匹配不到槽位。
3. ⇒ 无限递归 → 内核栈无界增长 → `0x7F`(STACK_OVERFLOW) / `0x1A`。

**同一包内的改动叠加把概率放大**：`rbio_worker.c` 去掉 64KB 下限后，**4K 随机读每次都会进 `RbL2ProbeFill` 取槽**（`RbFeatOnMiss` 的 L2 分支阈值是 `Len <= 1MB`，4K 满足）。QD > 16 即必然耗尽 16 槽。两条改动叠加后，这条递归从「并发压力下罕见」变成「高压力下必现」。

**修复**：尾部改为 `Rb2Free(rec);`（池外指针必须真释放），并加注释说明两条改动叠加关系。

**为什么不能靠「加大槽数」绕过**：槽数只是推迟耗尽点，QD 无上限（worker 池按 CPU 数 × 队列），递归仍然可达。R10 不扩范围。

### P1 — 记录池永不解引用（每次关闭漏 ~1 MB 非分页池）

**位置**：`RbL2RecPoolDrain()` 原为**只定义、全仓库 0 个调用点**的死代码。

16 槽 ×（24 B 头 + 64 KB 数据）= **1,048,960 B ≈ 1 MB** `ExAllocatePool2(POOL_FLAG_NON_PAGED)`。tagged pool 不随驱动卸载自动回收 ⇒ 每次卸载 / 每次 `l2 disable`(REFRESH) 漏一份，重装再漏一份。

**附带缺陷**：原实现 `Rb2Free(s_L2RecPool[idx])` 之后才 `s_L2RecPool[idx] = NULL`，两步之间槽仍指向已释放内存，并发 `RbL2RecGet` 会把它当有效记录返回（UAF）。

**修复**：
1. 改为 `InterlockedExchangePointer(&s_L2RecPool[idx], NULL)` 原子摘指针后再 `Rb2Free`（与 `s_Idx` 释放同款纪律）。
2. 接入 `RbL2CloseIntEx()`，位置在 `s_Ops` 已排空（`:958/:977` 两道复查之后）、`s_Idx` 已摘除、`s_Slots = 0` 之后 —— 此刻无 `RbL2ProbeFill` / `RbL2Store` 在飞，槽位不可能被占用。

**未接入的三条提前返回路径**（`:945` 打开路径占用 / `:959` 排空超时 / `:977` 复查到后到者）都表示「容器仍开着」，**不应** drain —— 保持原样。

## §4 CRC32 slicing-by-4 等价性验证（硬证据）

L2 记录以 CRC 判自一致（`rbL2.c` `rec->Crc == RbCrc32(rec + 1, RB2_L2BLK)`）。CRC 若不等价，后果是**全部记录判 MISS**（L2 静默失效、性能归零），不是崩溃 —— 属「不报错但功能失效」类，必须事前证明。

- **方法**：按 C 源码的 32 位 `ULONG` 语义（含 masking）逐行复刻 `RbCrc32`，与 `zlib.crc32`（IEEE 802.3 同源）逐值对照。
- **用例**：57 例 —— 长度 0~17 全覆盖（每长度 3 种内容：全 0 / 全 FF / 递推序列，覆盖 4 的倍数与非倍数、残字节 0~3）+ 64,576 B 序列 + 65,536 B 随机 + 100,003 B 随机。
- **结果**：`CASES=57 FAILS=0 VERDICT=EQUIVALENT`。
- **尾部处理**：主循环 4 字节步进，残字节回落单字节表 —— 与 zlib 一致。

> 该验证为**算法等价性**，非驱动的运行时验证。驱动侧 CRC 仍无真机命中证据。

## §5 待判断 / 未闭环

| # | 项 | 状态 |
|---|---|---|
| J-1 | **`rbio.c` 命中路径不再调 `RbFeatOnRead`** ⇒ `RB2F_PREFETCH` 开启时，全命中读不再喂 `RbPrefStream`（`rbfeat.c:1140` 是它唯一调用点）。thermal 有 `\|\| RB2F_THERMAL` 兜住，不受影响 | **未改回**，等用户判定是否保留原语义 |
| J-2 | `rbio_worker.c` 放开 64KB 下限 ⇒ 4K 读走 L2 时每次从容器读 **64 KB 记录**（读放大 16×）。是否净收益需实测 | **不下结论**。按 R7，无实测即为未验证 |
| J-3 | `RbL2FillSpan` / `RbL2ProbeFill` / `RbL2Store` 三个 `RbL2RecGet` 出口已逐个核对配对（2 / 1 / 1 出口，全部 `RbL2RecPut`）| 已核对 ✔ |
| J-4 | 驱动未签名、未部署、未重启 | **无运行时证据** |

## §6 验证记录（可复现）

| 项 | 命令 | 结果 |
|---|---|---|
| 缓冲写契约 | `python src/scripts/check_buffer_write_contract.py` | `PASS (13 audited write groups, 24 writes, 21 guards)` —— **修复前、修复后各跑一次，均 PASS** |
| 驱动编译 | `pwsh -File build\build.ps1 -Target driver` | `BUILD OK`；**`8c0e1fbc…` / 204,800 B**（未签名）；`stack frame budget (dispatch <= 230 B)` 通过 |
| 全门禁 | `pwsh -File build\build.ps1 -Target gates` | **`ALL GATES PASS`**（`check_ps_syntax` 101 文件 / `fail=0`；`check_signature` Valid，锚点仍指向运行中的旧件 `06e54eb1`） |
| 编码 | `rbL2.c` 字节检查 | 无 BOM / CRLF=0 / 1,365 行全 LF / 82,745 B —— 符合 `.gitattributes` 的 `*.c eol=lf` |

> `check_signature` 显示 `06e54eb1` 且 `Valid`，是**已部署的在跑件**；`dist\RAMBlockCache.sys` 本次未动。新编译件 `8c0e1fbc` 仅在 `src\driver\x64\Release\`，未签名 ⇒ 按 R2 不可部署。

## §7 与上一轮（311）的关系

- 311 的 4 处修复（`BenefitPage` import / `SettingsPage` `form.reset` / `settings-features` 块错位 / `icons.tsx` 重复 `aria-hidden`）**全部保留**：`icons.tsx` 内容零变化，其余文件不在本包内。
- 311 遗留的 **L-1**（`cache_read.c` 4K 快路径无回归断言）本次未处理，仍开放。
- 311 遗留的 **L-2**（`/api/health` 版本仍显 `11.0.0`）本次未处理，仍开放。

## §8 一句话交接

覆盖已落地并修掉 2 个包内缺陷（1 个蓝屏级），编译与全门禁通过；**下一步是签名 + 部署 + 一次重启**才能取得运行时证据，或先判定 §5 的 J-1（预取语义）。
