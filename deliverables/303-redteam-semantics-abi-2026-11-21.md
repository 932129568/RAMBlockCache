# 303 独立红队评审 —— 语义 / ABI 侧

**评审员**：redteam-b（独立红队，语义与 ABI 轴）
**日期**：2026-11-21
**对象**：`deliverables/301-kernel-batch2-fix-design-2026-11-21.md` r4 中的
- §1.4 P1-1 温度护栏（摘录见 `deliverables/_redteam-packet/303-semantics-abi.md`）
- `RB_ACAS32` 三候选修复（原文位置未在摘录中给出，本节按代码事实独立评审）
- gcc 分支严重度措辞

**纪律声明**
- 全部结论带 `file:line`；纯推理标注「推理，未在代码中直接观测」。
- 0x7F 崩溃：**未复现**（本次不涉及该路径，无观测）。
- 不修改任何 `.c` / `.h`；不编译、不签名、不重启。
- 未对被评审文件登记哈希。
- 独立核查基准（非引用主控口述）：
  - `C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\shared\ntddstor.h`（7412 行）
  - `src/driver/rbthermal.c`、`src/driver/rbattach.c`、`src/driver/rb_common.h`
  - `src/core/cache.h`、`cache_internal.h`、`cache.c`、`cache_flush.c`、`cache_read.c`
  - `build/sources.manifest.json`、`.github/workflows/ci.yml`

---

## 0. 三项裁定（摘要）

| # | 项目 | 裁定 | 是否推翻主控 |
|---|---|---|---|
| 1 | P1-1 温度 ABI 逐字段 | 主控的**偏移表与单位结论全部复核通过**（`Temperature`@26 / `sizeof(INFO)`=16 / 单位=整摄氏度 / 偏移 20 恒 0 / 「永不暂停」）。**但因果链有两处必须推翻**：哨兵 `0x8000` 在现状代码中**不可达**（不是「侥幸防护」），且「日志里 c 会变成 4」**不成立**（代码从不输出 c），连带使 §1.4.6 的验收判据**不可执行**。 | **部分推翻（2 条）** |
| 2 | `RB_ACAS32` 三候选 | **B（只修宏）不够**，与主控同向，理由更强：B 在不使用 GNU 语句表达式时**无法用纯宏实现「返回旧值」**，且不触及 27 处直调与 39 处未定义类型 ⇒ gcc 仍编不过。最小且不埋雷的是 **A**（薄封装），但 A 的清单要扩到「49 处」而非 27 处。 | 同向，**加固** |
| 3 | gcc 分支严重度 | **同意「不能标低危」**。**但反对主控的死锁机理**：`cache_flush.c:372/:400` 是**裸 `InterlockedCompareExchange`**，gcc 下**根本没有该符号**（全库无 shim），表现是**编译期失败**而非运行期死锁。真正的「假修复」证据在 `cache.h:44` 注释只修了 `RB_ALOAD32`。 | **同意结论，推翻机理** |

---

## 1. P1-1 温度 ABI 逐字段核对（最高优先级）

### 1.1 官方头逐字段复核 —— 主控的偏移表**完全正确**

逐字取自 `ntddstor.h`（`grep -n` 实测行号）：

```
2634: #define STORAGE_TEMPERATURE_VALUE_NOT_REPORTED           0x8000
2636: typedef struct _STORAGE_TEMPERATURE_INFO {
2638:     USHORT  Index;                      // Starts from 0. Index 0 may indicate a composite value.
2639:     SHORT   Temperature;                // Signed value; in Celsius.
2640:     SHORT   OverThreshold;              // Signed value; in Celsius.
2641:     SHORT   UnderThreshold;             // Signed value; in Celsius.
2642:     BOOLEAN OverThresholdChangable;
2643:     BOOLEAN UnderThresholdChangable;
2644:     BOOLEAN EventGenerated;
2646:     UCHAR   Reserved0;
2647:     ULONG   Reserved1;
2648: } STORAGE_TEMPERATURE_INFO, *PSTORAGE_TEMPERATURE_INFO;
```

`STORAGE_TEMPERATURE_DATA_DESCRIPTOR`（`:2651`）的**行号范围有修正**：

| 字段 | 主控给的行号 | 实测行号 | 偏移 | 大小 |
|---|---|---|---|---|
| `ULONG Version` | `:2651-2676` 整体 | —（`:2652` 起） | 0 | 4 |
| `ULONG Size` | 同上 | — | 4 | 4 |
| `SHORT CriticalTemperature` | 同上 | **`:2660`** | 8 | 2 |
| `SHORT WarningTemperature` | 同上 | **`:2666`** | 10 | 2 |
| `USHORT InfoCount` | 同上 | **`:2668`** | 12 | 2 |
| `UCHAR Reserved0[2]` | 同上 | **`:2670`** | 14 | 2 |
| `ULONG Reserved1[2]` | 同上 | **`:2672`** | 16 | 8 |
| `STORAGE_TEMPERATURE_INFO TemperatureInfo[ANYSIZE_ARRAY]` | 同上 | **`:2674`** | **24** | 16×N |

⇒ **偏移 0/4/8/10/12/14/16/24 与主控一致，无误。** 主控把整个描述符写成 `:2651-2676` 是一个粗粒度区间，不影响结论。

`STORAGE_TEMPERATURE_INFO` 内偏移（默认 `pack(8)`，两个结构都不在 `:6607 pack(1)` 的作用域内——该 pragma 出现在 6607-6679，晚于 2676）：

| 字段 | 偏移 | 大小 |
|---|---|---|
| `USHORT Index` | 0 | 2 |
| **`SHORT Temperature`** | **2** | 2 |
| `SHORT OverThreshold` | 4 | 2 |
| `SHORT UnderThreshold` | 6 | 2 |
| `BOOLEAN ×3` | 8,9,10 | 3 |
| `UCHAR Reserved0` | 11 | 1 |
| `ULONG Reserved1` | 12 | 4 |
| **`sizeof`** | — | **16** |

⇒ 描述符内**绝对偏移 24 + 2 = 26**。**主控的 26 与 16 均正确。**

`ANYSIZE_ARRAY` 实测 `ntdef.h:76: #define ANYSIZE_ARRAY 1` ⇒ `TemperatureInfo` 基址与元素计数无关，恒 24。⇒ 主控 `C_ASSERT(... == 24)` 的绝对断言**稳健**（即使未来有人把 `ANYSIZE_ARRAY` 改成 0，`FIELD_OFFSET` 仍为 24，只是 `sizeof` 变 24 而非 40，而补丁的 `need` 用 `+ sizeof(INFO)` 而非 `sizeof(DESCRIPTOR)`，**不受影响**——见 F4 的讨论，主控判断正确）。

### 1.2 驱动侧逐字段复核 —— 行号与行为全部复现

`src/driver/rbthermal.c` 实测（行号与主控给的一致）：

| 行 | 内容 | 事实 |
|---|---|---|
| `:58` | `static LONG RbThermQueryC(WCHAR Letter)` | — |
| `:60` | `PRB_DEV_EXT ext; LONG c = -1000;` | 失败哨兵 −1000 |
| `:62` | `UCHAR outBuf[512] = {0};` | **栈上**且**初始化清零** |
| `:65-68` | 自写 `RB_ST_TEMP`：`ULONG Version, Size, Flags, NumberOfTemperatures, FeatureFlags; SHORT TemperatureInfo[1];` | 5×ULONG(20) → `TemperatureInfo` 基址 **20** |
| `:69` | `RB_ST_TEMP *di = (RB_ST_TEMP *)outBuf;` | — |
| `:81` | `ret >= offsetof(RB_ST_TEMP, TemperatureInfo) + sizeof(SHORT)` | `offsetof`=20，`sizeof(SHORT)`=2 ⇒ **`ret >= 22`** |
| `:82` | `di->NumberOfTemperatures >= 1` | 该 ULONG 在偏移 12 |
| `:84` | `c = di->TemperatureInfo[0] / 10;` | 读 **偏移 20**，**除以 10** |

`rbattach.c` 的回拷路径（`RbSendSyncIoctl` 内，绝对行号）：

- `:312` `RtlZeroMemory(s->OutPool, outSize);` —— **发 IOCTL 之前**池已清零
- `:347` `if (NT_SUCCESS(st) && out && outSize) RtlCopyMemory(out, s->OutPool, outSize);` —— 成功时把**全部 512 B** 拷回调用方 `outBuf`
- `:348` `if (returned) *returned = NT_SUCCESS(st) ? (ULONG)s->Iosb.Information : 0;`

⇒ **主控的关键补充复核通过，而且比他说的更强**：`outBuf` 有**双重清零**——`rbthermal.c:62` 栈初始化清零 **+** `rbattach.c:312` 池清零，再由 `:347` 整块 512 B 覆盖回栈。设备只要没显式写偏移 20..23，读回值就**确定是 0**，不依赖「池内存恰好干净」这种运气。

（另：`ret` 只在 `NT_SUCCESS` 时被 `:348` 写入 `Iosb.Information`；IOCTL 失败时 `ret` 保持 `:70` 的 0，且 `&&` 短路使 `:81` 不参与，不会误判。✓）

### 1.3 逐条判定

#### 判定 1：偏移 20 落在官方结构哪个字段/保留区？若恒 0，`c` 是否恒 0？

**答：落在 `ULONG Reserved1[2]` 的第二个元素（偏移 20..23）的低 2 字节。**

描述符布局：`Reserved1[0]` 占 16..19，`Reserved1[1]` 占 20..23。自写结构的 `SHORT TemperatureInfo[0]` 位于偏移 20，**恰好是 `Reserved1[1]` 的低半字**。

规范层面：`ntddstor.h:2672` 声明 `ULONG Reserved1[2];` 无注释；WDK 对 `Reserved` 字段的通行约定是「必须为 0」。加上 1.2 的双重清零与「设备即使写也只能写 0」，**偏移 20 的 SHORT 读回恒 0**。

⇒ `c = 0 / 10 = 0`，**恒 0**。✓ 主控正确。

#### 判定 2：官方单位是摄氏度，`/10` 的来源与影响？

**来源（可判定为错误移植）：** `rbthermal.c:64` 注释原文

```c
/* ntddstor.h 未必随 wdm 拉入；本地自包含定义（温度，0.1 摄氏度） */
```

`:84` 注释 `/* 0.1C -> 摄氏度 */`。

⇒ 作者**相信**这个字段是 0.1 ℃ 定点数，因此除 10。这个信念**并非凭空**：很多存储规范的温度字段（S.M.A.R.T. `Temperature`、NVMe `Composite Temperature`、ATA `194 Temperature`）确实是 0.1 K / 0.1 ℃ 定点。**但 `STORAGE_TEMPERATURE_*` 不是**——`ntddstor.h:2639` 逐字为 `SHORT Temperature; // Signed value; in Celsius.`，`CriticalTemperature`（`:2660`）、`WarningTemperature`（`:2666`）、`OverThreshold`（`:2640`）、`UnderThreshold`（`:2641`）**四处的注释全都是 `Signed value; in Celsius.`** ⇒ 整个描述符族统一使用**整摄氏度**，无一处是 0.1 ℃。

**影响（分修正前后两种状态，不要混为一谈）：**

- **现状**：`0 / 10 = 0`。除法**不改变**任何东西（0 除以任何非零数还是 0）⇒ 这层除法目前是**纯死代码**，对现状零影响。
- **只修偏移（保留 `/10`）**：真实 40 ℃ → `4`；真实 68 ℃ → `6`；真实 80 ℃ → `8`。阈值 `s_PauseC = 68`（`rbthermal.c:19`）下的 `c >= 68` **在任何现实盘温下都不可能成立**（需要盘到 680 ℃）⇒ **永不暂停**。
- **只修单位（保留偏移 20）**：`0 / 1 = 0` ⇒ 仍是 0 ⇒ **零影响**。
- ⇒ 单位错误**单独不可观测**，它与偏移错误**串联**才构成「恒 0」。这正是主控 §1.4.4d 三行表的核心，**复核通过**。

**一处需要修正主控的措辞**：主控在 §1.4.5 F2 写「68℃ → 6℃，阈值**永不触发**」，又在 §1.4.4d 表里写「只修 A ⇒ `4 >= 68` 恒假 ⇒ 永不暂停（完全不变）」。**F2 与 1.4.4d 是同一场景（只修偏移），但 F2 把它列为「失败模式」而 1.4.4d 列为「行为不变」——两处定性一致（都是永不暂停），不矛盾。** 无问题，仅提示读者不要误以为 F2 是新场景。

#### 判定 3：哨兵 `0x8000` 被 `:102` 拦下 —— 无意的正确防护，还是巧合？

**答：两者都不是。这个「防护」在现状代码里根本不可达，主控把它当成现状的一部分，是因果倒置。**

严格推理链：

1. 要让 `c` 等于 −3276，必须先让 `di->TemperatureInfo[0]` 读到 `0x8000`。
2. `di->TemperatureInfo[0]` 在**偏移 20**（判定 1）。
3. 偏移 20 的双重清零（1.2）+ `Reserved1` 规范恒 0 ⇒ **读到的是 0，不是 `0x8000`**。
4. ⇒ `c = 0 / 10 = 0`，`:102 if (c <= -100) return;` 条件为**假**，代码继续走 `:103`，`0 >= 68` 假，什么都不做。

**⇒ 整个哨兵讨论在现状下是「对一个不可达分支的分析」**（推理，未在代码中直接观测；依据为 1.2 的双重清零事实 + `Reserved1` 规范语义）。

主控 §1.4.4 (4) 写的第三条：

> 若修了偏移 + 单位、**不处理 `0x8000`**：`c = −32768` ⇒ 撞上 `:102 if (c <= -100) return;` ⇒ **被静默吞掉**，恰好无害。

这一句**在修复后才成立**，而主控把它排在「现状分析」段落里，读起来像现状的一部分。**这是需要推翻的表述**：哨兵处理不是「对现状的解释」，而是**修复本身的必需组成部分**——因为**只有修完偏移 + 单位之后，哨兵才第一次变得可达**。换句话说：

- 现状：哨兵**不可达** ⇒ 不处理也不出错（不是因为 `:102` 兜底，而是因为永远读不到 `0x8000`）
- 修完偏移 + 单位：哨兵**可达**（真实 `Temperature` 字段可能返回 `0x8000`，例如某些 USB 桥接或虚拟盘不报温度）⇒ **必须显式判**

⇒ 主控的补丁要求在这一点上是**必要且正确的**，但**理由要改写**：不是「修完若不判就撞上：102 的侥幸兜底」，而是「修完若不判就**新增一个现状不存在的失败路径**，那条路径**恰好**被 `:102` 掩住，但掩体随时会被人拆」。

**另外**：−32768 / 10 在 C 里是 −3276（向零截断，`-32768/10 = -3276.8 → -3276`），主控算的 −3276 **正确**。

**副产物（主控未指出，我需要补充）：`0x8000` 在 `rbthermal.c` 里完全没有引用。**

```
$ grep -n "0x8000\|NOT_REPORTED" src/driver/rbthermal.c
(无)
```

⇒ 驱动从未引用过 `STORAGE_TEMPERATURE_VALUE_NOT_REPORTED` 这个宏名，也从未写过 `0x8000` 字面量。**这加强了「从未处理哨兵」的判定**，同时说明补丁必须**新引入**该宏（依赖 `<ntddstor.h>` 已 include，见 `rb_common.h:23`；`rbthermal.c:6` `#include "rb_common.h"` ⇒ 宏在作用域内 ✓）。

#### 判定 4：「`outBuf` 全零 ⇒ 读数恒 0 ⇒ `0 <= 58` 恒真 ⇒ 守护**永不暂停**」逐环复核

| 环 | 命题 | 复核结果 | 依据 |
|---|---|---|---|
| ① | `outBuf` 全零 | **成立，且强于主控所述** | `rbthermal.c:62` 栈清零 + `rbattach.c:312` 池清零 + `:347` 全 512 B 回拷 |
| ② | 读数恒 0 | **成立** | 偏移 20 = `Reserved1[1]` 低半字，规范恒 0 |
| ③ | `c = 0` | **成立** | `0 / 10 = 0` |
| ④ | `0 <= 58` 恒真 | **成立** | `:107 else if (t->Paused && c <= (LONG)s_ResumeC)` |
| ⑤ | ⇒ 守护永不暂停 | **成立** | `:103 if (!t->Paused && c >= (LONG)s_PauseC)` ⇒ `0 >= 68` 恒假 |

**⇒ 主控结论正确，我明确不推翻。** 是「**永不暂停**」（功能不存在），不是「暂停得晚」（参数没调好）。两者运维含义不同，主控的定性区分正确。

**但第 ④ 环有一个必须补的限制**：`:107` 的第二叉需要 `t->Paused` 为真才执行。而 `t->Paused` 只在 `:104` 被置 1，`:104` 又受 `:103` 的 `0 >= 68` 恒假约束 ⇒ **`t->Paused` 永远不可能变成 1**（除非有人手工写内存）。⇒ 「`0 <= 58` 恒真」这个命题**逻辑上为真但语义上无消费者**。主控 §1.4.4d 表里「`:107` 恢复判定：`0 <= 58` 恒真」这一列**技术上无误但会误导**——它让人以为「万一已 Paused 会立刻解除」，而实际「已 Paused」是**不可达状态**。建议改写为「不可达（Paused 恒 0）」。

**此外有一个补救路径主控未评估，我认为值得写进设计：**

若某设备返回 `ret < 22`（`:81` 不成立），`c` 保持 `:60` 的 −1000，`:102 c <= -100` 成立 ⇒ 提前返回 ⇒ **同样不暂停**。⇒ 「永不暂停」在**两条独立路径**上同时成立（偏移恒 0 + 短返回兜底），**冗余稳健**。这不是好消息，它说明「永不暂停」不是某个单点失误，而是**整条判据链都没有能产生非零 c 的路径**。

#### 判定 5：「只修 L1（结构布局）或只修 L2（单位/除法）其中一个，行为都不变」复核

**答：成立。我逐格验算确认，且比主控说的更强。**

设 `T` 为真实盘温（整摄氏度），`s_PauseC = 68`、`s_ResumeC = 58`（`rbthermal.c:19-20`）。

| 组合 | 读到 | `c` | `:103` `c>=68` | `:107` `c<=58`（需 Paused=1） | 行为 |
|---|---|---|---|---|---|
| 都不修 | 偏移 20 = 0 | 0 | 假 | 真但 Paused 恒 0 ⇒ 不可达 | **永不暂停** |
| 只修 L1 | `T`（如 40） | `T/10` = 4 | `4>=68` **假** | `4<=58` 真但 Paused 恒 0 ⇒ 不可达 | **永不暂停**（与现状逐位相同） |
| 只修 L2 | 偏移 20 = 0 | `0/1` = 0 | 假 | 同上不可达 | **永不暂停**（逐位相同） |
| L1+L2 | `T` | `T` | `T>=68` 在 68 ℃+ 成立 | — | ✅ 正确 |

⇒ **行为不变，三级结论全部成立。**

**但主控关于「只修 L1 更难发现」的论证有一处事实错误，必须推翻：**

主控 §1.4.4d：

> 日志里 `c` **不再是 0**，看起来「修好了」；但 `4 >= 68` 仍然恒假……

**实测：代码里根本没有任何地方输出 `c`。**

```
$ grep -rn "thermal:" src/
src/driver/rbthermal.c:106:  RbLog(1, __LINE__, 0, L"thermal: prefetch paused (SSD hot)");
src/driver/rbthermal.c:108:  t->Paused = 0; RbLog(1, __LINE__, 0, L"thermal: prefetch resumed");
$ grep -rn "RbThermQueryC" src/          # 唯一调用点 :99，返回值只赋给局部 c
$ grep -rn "Rb2Count(14" src/driver/     # :105，只记「暂停事件」计数，不记温度
```

⇒ `c` 从未进入：日志（两条 `RbLog` 都不带参数 `c`）、计数器（`Rb2Count(14,1)` 无值）、任何 IOCTL 返回结构（`grep "Therm" ... | grep -i "stat\|ioctl\|report"` 只命中 `:58` 的函数定义本身）。

**⇒ 真实后果：只修 L1 时 `c=4` 这个值在运行期完全不可见。** 日志**一条都不会多**（因为 `:103` 判假、`:107` 需要 `Paused=1`），计数器不变，IOCTL 不返回温度。**可观测差异为零**。

主控说「`4` 看起来像个偏低的温度读数」——**这个场景在实现上不存在**，因为没有显示 `c` 的界面。实际情况比主控描述的**更隐蔽**：不是「看起来像温度」，而是「**完全看不见**」。

**连带后果（这是本节最重要的一条，直接命中设计文档的可执行性）：**

§1.4.6 给出的验收判据——

> ✅ 新判据：**`c` 与外部读数（`Get-StorageReliabilityCounter` / HWiNFO）在 ±2℃ 内一致**

——**在当前代码上不可执行**。要「看到 `c`」，必须先给补丁**额外加一条观测通道**（一行 `RbLog(1, __LINE__, (ULONG)c, L"thermal: c")`，或往 `Rb2Count`/GET_STATS 加一个槽）。设计文档 §1.4.4 的补丁文本**不含**这个观测改动 ⇒ 落地后**无法按文档自带的判据验收**。

⇒ **必须要求：P1-1 的补丁范围增加「温度读数观测通道」一项**，否则 §1.4.6 的验收判据是死条文。这是设计文档的一个实质缺口（不是我的偏好，是判据不可执行）。

**建议的最小观测改动**（供架构师参考，我不落码）：

`:84` 之后、`:86` 的 `} while (0)` 之前加一条带 `__LINE__` 的 `RbLog`，或在 `Ri2Count` 之外新增一个 `Rb2Count(15, c)` 式的「最后读数」槽。注意必须**限频**（`Rb2Tick` 1 Hz ⇒ 每 5 s 一次，已够低），否则污染 512 槽环日志——这正好与 §1.4.4c 情形 2 担心的「日志风暴」是同一个约束。

### 1.4 主控漏掉的两处 ABI 细节（我补，均有代码依据）

#### 1.4.a `di->NumberOfTemperatures` 这条**不是缺陷**，功能上与 `InfoCount` 等价

主控 §1.4.2 (1) 与 F6 把它描述为「把它当 ULONG 且叫 NumberOfTemperatures」并归入缺陷清单。**严格说这是一条「能工作且不可移植」的写法，不是行为缺陷**：

- 自写结构里该 ULONG 位于**偏移 12**，覆盖官方 `InfoCount`（`USHORT`，12..13）+ `Reserved0[2]`（`UCHAR`，14..15）。
- `Reserved0` 规范恒 0，且 `outBuf` 双重清零（1.2）⇒ 高 2 字节**恒 0** ⇒ 读出的 ULONG **数值上等于 `InfoCount`**。
- `InfoCount` 最多 65535，高半字恒 0 ⇒ **无截断、无符号问题**。

⇒ `:82 di->NumberOfTemperatures >= 1` **等价于** `di->InfoCount >= 1`。**功能正确。**

**这条要写进设计，用途是禁止过度修复**：落码的人如果按「三条都要改」去改，可能引入把 `>= 1` 改成 `>= 1 && ret >= 26` 之类的额外条件。**正确的修法是「改用官方结构体后这一行自然变成 `di->InfoCount`，无需单独讨论」**（主控 §1.4.4 (ii) 的 `ret >= need && di->InfoCount >= 1` 正是这样写的 ✓）。

#### 1.4.b `ret >= 22` 判据「永远成立」这个说法**不严谨**

主控 §1.4.2 (5)：

> 官方最小合法返回是 `24 + 16 = 40`（`InfoCount ≥ 1` 时），所以这个判据**永远成立**，等于没判。

**修正**：`ret` 是设备实测返回字节数（`rbattach.c:348` `*returned = Iosb.Information`），**没有下界保证**。`InfoCount == 0` 的设备可以合法返回 24（只有描述符头）；某些虚拟盘/桥接可能返回 0、8、16。⇒ 22 这个阈值**可能被突破**（`ret = 0/8/16` 均 < 22）。

⇒ 准确表述应是：**「22 远低于任何合法的 `InfoCount ≥ 1` 返回（≥40），因此作为『读到 `Temperature`』的边界毫无保护作用；它对 `ret ∈ {0,8,16}` 有拦截效果，但那种情况下 `InfoCount` 也读不到有效值。」** 结论方向（判据无效）**与主控一致**，只是「永远成立」这个词过强。

**这条要写进设计的用途**：补丁把 `need` 改为 40（`24 + sizeof(INFO)`）后，`ret >= need` **真正变成了有效边界**——这是修复的**独立增量价值**，主控在 §1.4.4 (ii) 写了 `ret >= need`（✓）但没把它列为「修复收益」。建议在文档里点明：**need 从 22 → 40 本身就是一个必要修复**，否则 `InfoCount ≥ 1` 但 `ret = 24` 时补丁会读越界的 24..39 区间（读的是 `outBuf` 里的 0，不崩，但语义错）。

### 1.5 对 P1-1 补丁文本的独立复核（方案 A）

逐条验主控 §1.4.4 的补丁，**结论：可落码，但有三处需要补**。

**(1) `C_ASSERT` 可用性 —— 复核通过，证据链完整。**

- `ntdef.h:76` 实测 `#define ANYSIZE_ARRAY 1` ⇒ `field_offset(DESCRIPTOR, TemperatureInfo) == 24` 成立。
- `ntdef.h:216-220` 的 `#ifndef SORTPP_PASS` / `#define C_ASSERT(e) typedef char __C_ASSERT__[(e)?1:-1]` / `#else` / `#define C_ASSERT(e) /* nothing */` / `#endif` —— 主控引用的行号 **`:216-220` 精确**（我读的是 194-220 窗口，逐行核对无误）。
- 项目连写先例实测：`rb_common.h:230`、`:496`、`:497`（`:496` 与 `:497` **紧邻**）、`rbfeat.c:58` ⇒ 与主控所述一致。**连写可行，已被既有构建产物反证**（`src/driver/x64/Release/obj/*.obj` 存在）。
- `FIELD_OFFSET` 是常量表达式 ⇒ 可用于 `C_ASSERT`。✓
- 三条断言的**覆盖面论证**（相对断言 + 绝对断言刻意重复）**正确**：相对断言（`TemperatureInfo - InfoCount == 12`）防 `Reserved` 区长度漂移，绝对断言（`== 24`）防 `InfoCount` 之前字段整体漂移。**两者不可互相替代，主控的理由成立。**

**(2) 补丁文本本身 —— 两处需要补。**

- **补 A（观测通道）**：见 1.3 判定 5 的连带后果。**必需**。
- **补 B（哨兵的适用字段）**：主控 §1.4.4c (3) 的表把 `CriticalTemperature` / `WarningTemperature` 的偏移写成「8 / 10（在描述符头上）」——**正确**（`:2660` / `:2666`）。但表头说「适用于哪些字段」，并把 `OverThreshold`/`UnderThreshold` 的偏移写成 28/30 —— 也对（24+4=28, 24+6=30）。✓ **无须修改**。但**注释里要写明「四字段通用哨兵」**这一点主控已要求（✓），我确认这是必要的，因为 `:2631` 的头注释原文是 `temperature/threshold data fields`（**复数、覆盖全部 SHORT 字段**），不是只针对 `Temperature`。

- **补 C（`Index` 的语义要更硬）**：主控 §1.4.4c (6) 说「取 `[0]` 是对的，不要改成遍历 `InfoCount` 求最大」，依据是 `:2638` `Index 0 may indicate a composite value`。**我同意结论，但理由要改**：`Index 0 may indicate a composite value` 中的 **may** 是弱保证——它**可能**是复合值，也可能只是 0 号传感器。若某设备 `Index 0` 只是最冷的那颗传感器（如 NAND 而非 controller），取 `[0]` 会**低估**温度 ⇒ 护栏**偏保守**（该暂停时不暂停），但**不会误暂停**。⇒ 方向安全。**主控的「取 `[0]` 是对的」在「不误暂停」这个安全方向上成立**，但「复合值通常取最热传感器」这句是**推测**（推理，未在代码/文档中直接观测，SDK 头只写 `may`）。建议注释改为「取 `[0]`：SDK 语义为 may-be-composite；即使退化为单传感器，误差方向是低估温度 = 护栏偏保守，不会误暂停」，**去掉「通常取最热」的断言**。

**(3) 补丁**不改** `:58 c = -1000`、不改 `:102` —— 复核通过。** 理由：`-1000` 是「查询失败」的哨兵，与 `-32768`（「未上报」）语义不同，混用会让 `:102` 的 `<= -100` 同时承担两种含义。主控保留两个哨兵**层次清晰**（补丁用 `break` 保持 `c = -1000`，让「未上报」也走 `:102` 的提前返回）⇒ **`0x8000` 与「查询失败」在 `:102` 之后合流，行为都是「不摆动状态」，这是想要的**。✓

**(4) 一处**需要主控明确**的歧义（不是错误）**：补丁 `if ((USHORT)t == STORAGE_TEMPERATURE_VALUE_NOT_REPORTED) break;` 用的是 `break`——在 `do { } while (0)` 内 `break` 跳到 `:86` 之后，**跳过 `RbDerefExt(ext)`？** 不，`RbDerefExt(ext)` 在 `:87`，`break` 落在 `:86` 的 `while(0)` 之后 ⇒ **会执行到 `:87`**。✓ 正确，引用不会泄漏。**但这条要写进注释**，因为 `do{...}while(0)` 里用 `break` 做「提前结束」是**极易被误读为跳过了去引用**的写法。建议改成 `if (...) { /* keep c = -1000 */ } else { c = (LONG)t; }`，语义相同但无 `break` 歧义。

### 1.6 P1-1 节的失败模式表复核（F1–F7）

| # | 主控判定 | 我的复核 |
|---|---|---|
| F1 不判哨兵 | 本次侥幸，下次爆炸 | **方向对，理由错**：现状哨兵不可达（1.3 判定 3），「侥幸」不成立；正确说法是「修完新增失败路径，恰被 `:102` 掩住」 |
| F2 只改偏移保留 `/10` | 隐蔽失效 | ✓ 成立（68→6，永不触发）。**但「比现状更难发现」不成立**：现状与 F2 的可观测差异为零（1.3 判定 5），不是「更难」，是「同样不可见」 |
| F3 漏符号扩展 `(LONG)*(USHORT*)&...` | 负温度变 65xxx ⇒ `c >= 68` 恒成立 ⇒ 立刻误暂停 | ✓ **成立且是最危险的一条**。`-5 ℃` → `0xFFFB` → 无符号读取 65531（若先转 `USHORT` 再提升为 `LONG`，实际是 65531，不是 65xxx 的某个值；主控写「65xxx」是量级示意，**数值精确为 65531**）。`65531 >= 68` ⇒ **任何负温盘立即暂停预取**。建议 F3 补上精确值 |
| F4 用 `sizeof(DESCRIPTOR)` 当 `need` | `ANYSIZE_ARRAY`=1 ⇒ `sizeof = 40` = `need`，巧合；换 SDK 就变 | ✓ **成立**。实测 `ANYSIZE_ARRAY 1`（`ntdef.h:76`）⇒ `40`。若未来 `ANYSIZE_ARRAY` 改 0，`sizeof` = 24 ⇒ **`need` 变成 24，读 `Temperature` 越界 2 字节**（语义越界，物理不越界因 `outBuf` 512 B）。**这个失败模式比主控写的更具体，建议采用** |
| F5 `need = 26` | 只够读 `Index`，读 `Temperature` 越界 2 字节 | ✓ 成立。**补一句**：`outBuf` 512 B ⇒ **无实际越界**，主控已写（✓） |
| F6 `InfoCount` 误读 ULONG | 能工作但不可移植 | ✓ **成立，且是「不是缺陷」**（见 1.4.a）——建议从「失败模式」降级为「风格问题」，避免落码人以为要专门改 |
| F7 `ret ∈ [28,39]` 判为未上报 | 保持现状，不新增风险也不修好 | ✓ 成立 |

**F 表整体质量高**，我唯一的实质修正是 **F2 的「更难发现」应为「同样不可见」**、**F3 补精确值 65531**、**F6 降级为风格问题**。

### 1.7 P1-1 结论

**主控的 ABI 硬数据全对**：`Temperature`@偏移 2 / 描述符内绝对 26 / `sizeof(INFO)`=16 / `TemperatureInfo`@24 / 单位=整摄氏度 / 偏移 20 恒 0 / 「永不暂停」 —— **七项逐项复核通过，一项不推翻**。

**必须推翻的两条（见下节清单 R-1、R-2）**：
1. 哨兵 `0x8000` 在现状**不可达**（不是「侥幸防护」），它是**修复后才出现的新路径**。
2. 「日志里 `c` 不再是 0」**不成立**（代码从不输出 `c`），连带 **§1.4.6 验收判据不可执行**，必须补观测通道。

---

## 2. `RB_ACAS32` 三候选修复审计

### 2.1 先说事实：代码里的 `RB_ACAS32` 与 `Interlocked*` 是**两套东西**

这是全节的前提，也是主控口径需要修正的地方。

**（1）`RB_ACAS32` 只有 2 个调用点，全在 `cache.c`。**

```
$ grep -rn "RB_ACAS32" src/ --include=*.c --include=*.h
src/core/cache.h:24:   #define RB_ACAS32(p,x,c) (rb_u32)InterlockedCompareExchange(...)   [kernel]
src/core/cache.h:37:   #define RB_ACAS32(p,x,c) (rb_u32)InterlockedCompareExchange(...)   [MSVC]
src/core/cache.h:46:   #define RB_ACAS32(p,x,c) __atomic_compare_exchange_n(...)          [gcc]
src/core/cache.c:139:      (LONG)RB_ACAS32(&c->ref,RB_REF_FREED,RB_REF_DYING)==(LONG)RB_REF_DYING){
src/core/cache.c:151:      (LONG)RB_ACAS32(&c->ref,RB_REF_FREED,RB_REF_DYING)==(LONG)RB_REF_DYING){
```

⇒ **`RB_ACAS32` 只影响 `chunk_free` / `chunk_unref` 的释放单主判定**。主控说的「54 个类型」错、他自己订正为「27 处绕过抽象层」也对，但要注意：**那 27 处是裸 `InterlockedXxx`，与 `RB_ACAS32` 无关**。修 `RB_ACAS32` 对那 27 处**零作用**。

**（2）27 处裸调用的口径 —— 我实测是 27，但分布与主控有 2 处差异。**

```
$ grep -c Interlocked src/core/cache.c src/core/cache_read.c src/core/cache_flush.c
cache.c:4   cache_read.c:6   cache_flush.c:19
```

其中**注释行必须剔除**（`cache.c:166`、`cache_read.c:49`、`:246`、`cache_internal.h:165`、`:386` 都只是注释提到 `Interlocked`）：

| 文件 | 代码行（剔除注释后） | 数量 |
|---|---|---|
| `cache.c` | `:387 :582 :588` | **3** ✓ 与主控一致 |
| `cache_read.c` | `:50 :147 :252 :254` | **4** ✓ 与主控一致 |
| `cache_flush.c` | `:218 :220 :251 :300 :345 :372 :380 :400 :402 :419 :437 :446 :456 :459 :466 :468 :473 :504 :509` | **19** ✓ 与主控一致 |
| `cache_internal.h` | `:103` | **1** ✓ 与主控一致 |

⇒ **27 处，分布逐行与主控完全一致。** 但 `cache_internal.h:99` 在 `#ifdef RB_KERNEL_BUILD` 内（`:88 #ifdef`、`:101 #else`、`:104 #endif`），**gcc 不会编到** ⇒ 主控把它排除、只算 `:103` 是**正确**的（301 §1470 的同一口径也写了这一点 ✓）。

**（3）主控口径的一处必须修正：`cache_flush.c:372/:400` 是裸调用，不是 `RB_ACAS32`。**

这是第 3 节机理的根基，我提前在这里固定事实：

```
372:    while (InterlockedCompareExchange((volatile LONG *)&s->flush_active, 1, 0) != 0) {
400:        if(InterlockedCompareExchange((volatile LONG*)&s->flush_active,1,0)!=0)return 0;
```

⇒ 两处**直调 Windows API**。gcc 下 `InterlockedCompareExchange` 是**未声明的标识符**，且**全库没有任何 shim**：

```
$ grep -rn "define Interlocked" src/ tools/ tests/
(无)
$ grep -rn "Interlocked" src/ --include=*.h | grep -v cache.h | grep -v cache_internal.h
src/common/rb_percpu.h:104,117      ← 内核侧，不参与 gcc
src/driver/rb_common.h:163,...      ← 内核侧
```

⇒ **gcc 编 `cache_flush.c` 时，`:372` 与 `:400` 是编译期错误（`implicit declaration of function 'InterlockedCompareExchange'`），不是运行期行为**。这一点直接决定第 3 节的裁定（见 3.2）。

### 2.2 第 1 层到底有多少未定义类型 —— 主控的「45 / 96」两个数字都需要重算

主控给的两个数字口径不同，我逐一实测并分开给：

**口径 X：`src/core/*.c` + `*.h` 全部非注释代码行中的原生类型出现次数（不区分预处理分支）**

| 类型 | 出现次数 | 站点数（文件:行） |
|---|---|---|
| `LONG`（不含 `LONG64`） | **75** | `cache.c:135,137,139(×2),149(×3),150,151(×2)`、`cache_read.c:50,147,251,252,253,254`、`cache_flush.c:218,220,251,300,345,372,380,400,402,419,437,446,457,460,466,468,473`、`cache_internal.h:246-261(内核分支),323,348,356,360,364,387`、`cache.h:18,19,20,23,24,33,34,35,36,37,178,179` |
| `PVOID` | **16** | `cache.c:630`、`cache_evict.c:95,96,104`、`cache_internal.h:16,18,19,22(×2),23,24,26,28,30,67(×2)` |
| `ULONG`（不含 `ULONG64`/`ULONG_PTR`） | **4** | `cache.c:630`、`cache_evict.c:95,106`、`cache_internal.h:67` |
| `BOOLEAN` | **1** | `cache_flush.c:369` |

**口径 Y：条件栈解析后，落在「非 Windows 分支」的站点数（即 gcc 真正会解析到的）**

我用条件栈解析器逐行跟踪 `#ifdef RB_KERNEL_BUILD` / `#elif defined(_MSC_VER)` / `#else` / `#ifndef RB_KERNEL_BUILD`，结果：

| 类型 | 非 Windows 分支内出现次数 | 说明 |
|---|---|---|
| `LONG` | **41** | 与主控给的「`LONG` 41」**完全一致** ✓ |
| `PVOID` | **5**（非主控的 2） | `cache_evict.c:95,96,104`（3）+ `cache.c:630`（1）+ `cache_internal.h:67`（1） |
| `ULONG` | **3**（非主控的 1） | `cache.c:630`、`cache_evict.c:95,106` |
| `BOOLEAN` | **1** ✓ | `cache_flush.c:369` |

⇒ 主控的 **`LONG` 41 / `BOOLEAN` 1 精确**；**`PVOID` 应是 5（不是 2）、`ULONG` 应是 3（不是 1）**，总数 **50 而非 45**。

**为什么主控漏了 `PVOID`/`ULONG` 的几处 —— 原因是它们藏在一个「看起来是内核」的宏后面：**

`cache_internal.h:16-35` 的 `RBKAllocAligned` / `RBKFreeAligned` **在 `#ifdef RB_KERNEL_BUILD` 里**（`:14` 起），所以**它们本身不在非 Windows 分支**。但 `cache_evict.c:95-96` 的

```c
#if RB_WIRED_L2_ON_EVICT
    PVOID evict_ext=NULL; ULONG64 evict_lba=0; ULONG evict_len=0;
    PVOID evict_src=NULL; ULONG64 evict_hits=0; int have_evict=0;
#endif
```

**不在任何平台分支里** ⇒ gcc 一定编到。而 `RB_WIRED_L2_ON_EVICT` **恒等于 1**（`src/common/rb_wiring.h:8` ⇒ `#define RB_WIRED_L2_ON_EVICT 1`，全库唯一定义）⇒ **这 5 行一定会被 gcc 解析**。

同样 `cache.c:630`：

```c
626: #if RB_WIRED_L2_ON_EVICT && !defined(RB_KERNEL_BUILD) && !defined(RB_EVICT_HOOK_EXTERNAL)
630: void RbFeatOnEvict(PVOID Ext, ULONG64 LbaBytes, ULONG Len, PVOID SrcVa, ULONG64 Hits)
634: #endif
```

`:626` 的条件对 gcc **成立**（`RB_KERNEL_BUILD` 未定义、`RB_EVICT_HOOK_EXTERNAL` 未定义）⇒ **gcc 一定编到 `:630`**，其中 `PVOID`×2 + `ULONG`×1。

⇒ **最终准确数字：非 Windows 分支内原生类型 = `LONG` 41 + `PVOID` 5 + `ULONG` 3 + `BOOLEAN` 1 = 50 处。** 主控的 45 少算了 5 处，原因是把「藏在功能宏（`RB_WIRED_L2_ON_EVICT = 1`）里的」当成「藏在平台宏里的」。**这两者性质不同：功能宏恒 1 ⇒ 编译到；平台宏可能不成立。主控混淆了这一点。**

**影响**：这个 5 处的差额**不改变结论方向**（第 1 层都会炸），但改变了**方案 A 的 typedef 清单**——`PVOID` 和 `ULONG` 必须进 typedef（主控的 8 个类型清单里已经包含了它们 ✓，301 §1599），所以**补丁本身没错**，只是**动机描述少算了 5 处**。

### 2.3 gcc 分支 `RB_ACAS32` 宏本身的三处缺陷（第 4 层的精确解剖）

`cache.h:46`：

```c
#define RB_ACAS32(p,x,c) __atomic_compare_exchange_n((p), &(rb_u32){(c)}, (x), 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)
```

对照 `cache.h:24`（kernel）/ `:37`（MSVC）：

```c
#define RB_ACAS32(p,x,c) (rb_u32)InterlockedCompareExchange((volatile LONG *)(p), (LONG)(x), (LONG)(c))
```

**缺陷 1（主控已识别）：返回类型是 `_Bool`，不是旧值。**

`__atomic_compare_exchange_n` 的 C11 语义是：**成功返回 `true`**，失败返回 `false`；并把**实际旧值**写入 `*expected`（此处是匿名的复合字面量，写进去就再也取不到）。

⇒ 与 `:24/:37` 的「返回内存中的旧值」**根本不同**：前者是「1 bit 状态」，后者是「32 bit 值」。

**缺陷 2（主控已识别但低估）：`&(rb_u32){(c)}` 对复合字面量取址，`expected` 的初始值语义正确，但取址结果在表达式结束后即失效。**

`(rb_u32){(c)}` 是 C99 复合字面量，在**所在块的作用域**内有效（不是「表达式结束后失效」）。所以这一条**实际上是对的**——`__atomic_compare_exchange_n` 在调用期间对 `*expected` 的写入是安全的。**我要修正主控这一条：`&(rb_u32){(c)}` 不是 UB，它是合法的 C99 复合字面量取址。**

但有一个**真实的附作用**：**每次求值都创建一个新对象**。该宏出现在 `while` 循环体里（若有人这么用）时，每次迭代 `expected` 都被**重新初始化成 `c`** —— 这恰好是 CAS 循环想要的（每次都从期望值重试）。⇒ **这个写法在「CAS 循环」场景下是正确的**，不是缺陷。

⇒ **缺陷 2 应撤回。** 它不构成问题，写进设计反而会误导落码人做无谓修改。

**缺陷 3（主控完全没提，我认为是本宏最危险的一处）：参数 `p` 的类型未约束，且与 `LONG`/`rb_u32` 的宽度假定不一致。**

- `:24/:37` 把 `p` 强转成 `(volatile LONG *)` ⇒ **强制 4 字节视图**，即使调用者传的是 `volatile long *`（LP64 下 8 字节），也只操作低 4 字节。
- `:46` **把 `p` 原样传给 `__atomic_compare_exchange_n`** ⇒ 宽度由 `p` 的实际类型决定。

⇒ `cache.c:139/:151` 传的是 `&c->ref`，而 `ref` 声明为 `volatile LONG ref;`（`cache_internal.h:323`）。gcc 下 `LONG` 若 typedef 成 `int32_t`（301 §1599 要求）⇒ `ref` 是 4 字节 ⇒ `:46` 的宽度是 4 ✓ **一致**。

**但如果有人按「看起来更自然」把 `LONG` typedef 成 `long`（LP64 下 8 字节），**`:46` 就变成 8 字节 CAS，而 `:24/:37` 仍是 4 字节** ⇒ **同一个宏在三个分支上操作不同宽度** ⇒ 这是**跨平台 ABI 分裂**。301 §1607 已经用红线写了「`LONG` 必须 typedef 成 `int32_t` 不能是 `long`」——**这条红线恰恰是缺陷 3 的唯一防线，必须保留，且必须解释清楚它是为了 `RB_ACAS32` 而不是为了别的**（301 现在的理由是「与 Windows 布局一致」，理由是**结果导向**的；真正的原因是「三个分支必须同宽度」，是**因果导向**的，更可执行）。

**缺陷 4（我的独立发现）：宏的求值次数不一致 —— `x` 求值 1 次、`c` 求值 1 次，但 kernel/MSVC 分支的 `(LONG)(x)` 与 `(LONG)(c)` 也是各 1 次。⇒ 三路一致，不是缺陷。**

（我原本怀疑 `__atomic_compare_exchange_n` 的 `weak=0` 会重试导致多次求值——但 `weak=0` 是「不强」，即允许底层实现用 LL/SC 循环重试，**重试发生在库内，不重新求值宏参数** ⇒ 求值次数仍为 1。⇒ 不是缺陷。）

⇒ **`RB_ACAS32` 的真实缺陷只有 1 条（返回 `_Bool`），2 条被主控误报（复合字面量取址、求值次数），1 条主控漏报（宽度依赖 `LONG` 的 typedef 选择）。**

### 2.4 「只修宏（B）够不够？」—— 不够，且比主控的理由更强

**主控的判断「不够」正确。我给出三层理由，第三层是主控没有的。**

**理由 1（主控有）：B 只修第 4 层，前三层仍在 ⇒ gcc 仍编不过。**

第 1 层 50 处未定义类型、第 2 层 27 处未声明函数、第 3 层 `DECLSPEC_ALIGN` —— 任一不过就停在解析阶段，**到不了第 4 层**。⇒ B 落码后 **`cache.c:139/:151` 那两行根本编不到**，谈不上「自愈」。301 §1581 自己写了这一点（「前 3 层不解决，`cache.c:139/:151` 那两行根本编不到」）✓。

**理由 2（主控有）：B 的收益是「第 4 层从『第 4 个障碍』变成『唯一且看不见的障碍』」，更难发现。**

301 §1592 写得很清楚 ✓。我同意并强化：**这是「修复风险随修复进度单调上升」的反常形态** —— 每修一层，剩下的错就少一层掩护。⇒ 必须**四层同批交付**，不许分批。

**理由 3（我的独立发现，这也是对 B 最致命的一条）：B 在**当前仓库状态下不可验证**，因此违背项目自己立的「不可验证不改」纪律。**

301 §2382 自己写了：

> **本机无 gcc/clang（实测 `which` rc=3）** ⇒ 改完无法验证「第三分支是否真的返回旧值」。在不可验证的平台上改不可验证的宏，风险与收益不成比例。

我实测确认：`which gcc clang` ⇒ `no gcc/clang`。**且即使有 gcc，前三层不修也到不了第 4 层 ⇒ 第 4 层的修复无法被任何构建验证**。

⇒ **B 的验证前置条件 = 「前三层已修 + 有 gcc 环境」**。而前三层已修 = 方案 A/C 的一部分。⇒ **B 无法独立成立，它与 A/C 是同一批的组成部分，不是替代品。** 主控说「B 不够」——实际比「不够」更准确的说法是：**B 不是一个可独立交付的方案，它只是 A 的一个子步骤。**

### 2.5 三个候选的裁决

先澄清候选定义（避免主控与我的 A/B/C 错位）：

| 候选 | 主控定义 | 我采用的定义（更精确） |
|---|---|---|
| **A** | 「补 typedef + 给 27 处加薄封装」 | **A'**：8 类型 typedef（`cache.h` gcc 分支）+ `Interlocked*` 兼容宏 ~10 行（`cache.h` gcc 分支）+ `DECLSPEC_ALIGN` 1 行 + `RB_ACAS32` 返旧值 3 行 ⇒ **≈22 行 / 3 文件**（= 301 §1604 的「合计（走方案 B）」，但补齐第 4 层） |
| **B** | 「只修 `RB_ACAS32` 宏」 | 只改 `cache.h:46` 一处 ⇒ **3 行 / 1 文件** |
| **C** | 「声明 gcc 不受支持、构建期硬失败」 | `cache.h` 的 `#else` 改为 `#error`；`cache_internal.h:52-54` 的 `usleep` 分支与 `:262-269` 的 `__sync_*` 分支同理 ⇒ **≈15 行删除 + 3 行 `#error` / 3 文件** |

**逐项评估：**

**(1) B —— 不够。** 见 2.4。**3 行改不出一个能编的 gcc 分支，也验证不了。**

**(2) A' —— 技术上正确，但有两个真实风险，主控低估了。**

- **风险 1：10 行兼容宏里藏 6 种返回语义。** 需要覆盖的裸调用有：`InterlockedIncrement`（返新值，`cache_flush.c:218,251,446,466,582`）、`InterlockedDecrement`（返新值，`:220,300,468,473,509`）、`InterlockedExchange`（**返旧值**，`:380,402,419,437`）、`InterlockedCompareExchange`（**返旧值**，`:345,372,400,387,252,456,459`）、`InterlockedExchangeAdd64`（**返旧值**，`cache_read.c:246` 注释区）、`InterlockedCompareExchange64`（`cache_flush.c:457,460` 实际是 32 位 CAS，见下）。**shim 只要把任何一个的「旧值」写成「新值」（C11 `__atomic_*` 的默认行为），就立刻产生第 4 层同款极性 bug**，而且比 `RB_ACAS32` 更隐蔽（因为它是「看起来像 Windows」的替身）。⇒ **这是 A' 唯一的真实雷区，301 §1626 已写「兼容宏的 `InterlockedCompareExchange` 必须返回旧值」——但只点了 1 个函数，实际有 5 个函数各有返回语义，必须逐一列表。**

- **风险 2（我的独立发现，301 完全没有）：`cache_flush.c:456/:459` 的两个「读」用了 `InterlockedCompareExchange`，在 gcc 下 `__sync`/`__atomic` 语义不同。**

```
456: { return s ? (int)InterlockedCompareExchange(
457:                  (volatile LONG*)&s->flush_fail_seq,0,0) : 0; }
459: { return s ? (int)InterlockedCompareExchange(
460:                  (volatile LONG*)&s->flush_exec_seq,0,0) : 0; }
```

`InterlockedCompareExchange(p, 0, 0)` 的语义是「若 *p == 0 则写 0，返回旧值」= **原子读**。用 `__atomic_compare_exchange_n((p), &(rb_u32){0}, 0, ...)` 实现等价 ⇒ **能对**（`expected` 初值 0，写 0，返回旧值由 `expected` 输出），但 shim 若写成 `__atomic_exchange_n` ⇒ 也对。**若 shim 写成 `__atomic_load_n` ⇒ 也对，但返回类型是 `rb_u32` 不是旧值语义（读不需要旧值）**。

⇒ **这条本身不是雷，但它说明：这 2 处「用 CAS 做读」是**冗余写法**（`RB_ALOAD32` 就是干这个的），301 §1721 的 F7 已经禁止用 `RB_ACAS32` 做读。⇒ A' 落地时应把这 2 处直接改成 `RB_ALOAD32`，比写 shim 更安全。**这是我的独立建议。**

- **风险 3：A' 完成后仍然**没有 CI 验证路径**。** `sources.manifest.json` 的 `core` target 只有 MSVC Release + ASan（`:154-169`），`build.ps1` 全部调用 `cl.exe`（`:103 :198 :210 :263 :314 :591`），CI 是 `windows-latest`（`ci.yml:32`）。⇒ **A' 落地后，gcc 分支依然「从未被编过」，只是「理论上能编」**。⇒ **A' 必须同时加一个 gcc 构建步骤（ubuntu runner 或 WSL），否则它和 C 的差别只是「能编但没人编」。**

  （注：`ci.yml:145-147` 的注释已经写了「`src/core` 是纯用户态 C（可跨平台），P1-8 的『`InterlockedIncrement` 混进 core 破坏可移植契约』这类缺陷，只有在真的用 GCC/clang 编一次才会暴露」——**注释写了但步骤没加**。这是**第二处「假修复」物证**，与第 3 节呼应。）

**(3) C —— 我认为这是**当下**最小且不埋雷的解，但主控没把它作为首选，理由不充分。**

C 的事实基础（我实测）：

| 事实 | 证据 |
|---|---|
| 无任何 gcc 构建路径 | `build.ps1` 全文只用 `cl.exe`（`:103 :198 :210 :263 :314 :591`）；`sources.manifest.json` core target 只有 `release`/`asan` 两组 MSVC 参数（`:154-169`） |
| 无 gcc 工具链 | `which gcc clang` ⇒ 空 |
| CI 只有 Windows | `ci.yml:32 runs-on: windows-latest` |
| gcc 分支是「死代码」 | `cache.h:38-46`、`cache_internal.h:52-54`、`:262-269` 三处 gcc 专用分支，从未被任何构建编译 |

⇒ **C 把「死代码」变成「显式拒绝」，效果：**
1. **消灭「假修复」的载体**：没有任何人能再误以为 gcc 分支可用。
2. **消灭 50 处未定义类型的排查负担**：301 §1609 自己承认「真实数字必须在 gcc 下编一次才知道，包括我」——**C 让这个问题消失，而不是留一个「大概 50 处」的猜测**。
3. **零风险**：删的是从未被编译的代码，改动不可能影响 kernel/MSVC 交付。

**C 的代价（主控未评估）：** 如果将来要做 Linux ASan 或 WSL 构建（301 §2382 的「前置条件 ①有 gcc/clang 环境（WSL/容器皆可）」暗示有人想这么干），C 会**显式拦住**，需要先做 A'。**但这正是 C 的价值：它把「隐性欠债」变成「显式 TODO」。**

⇒ **我的裁定：C > A' > B。**
- **C 是当下最优**（最小、不埋雷、把欠债显式化）。
- **A' 是「确定要做 gcc 构建」时的正确解**，但**必须连 CI 步骤一起交付**，否则无效。
- **B 单独不可交付。**

**与主控的差异**：主控问「哪个最小且不埋雷」，我的答案与他的候选顺序**不同**——他认为 A 最小不埋雷（301 §102 推荐 A 用在 P1-1，但 P1-8 的 A/B 取舍他 301 §1621 说「两个都做」）。**我明确反对「两个都做」**：那等于**在没有验证环境的情况下同时改 22 行 + 27 处**，且 CI 不编 ⇒ **不可验证的改动乘以 2**。⇒ **先 C（1 个 commit），等有 gcc 环境再 A'（1 个 commit），B 并入 A'。**

### 2.6 `P1-8d` 漏了 `flush_active` —— 我的独立发现

301 §1750 把双宽度问题定为 **`P1-8d`：`cache_internal.h:362` 单行改动**（`zflush_cnt`）。**实测这里漏了 `:361`。**

```
361:    volatile long flush_active;      /* serial-flush ownership (0/1) */
362:    volatile long zflush_cnt;        /* active zoned flushers (excluded vs serial) */
```

`flush_active` 在**两处**被小写 `long` 读：

```
378:    while ((volatile long)s->zflush_cnt != 0) {      ← zflush_cnt，301 已覆盖
417:          while ((volatile long)s->zflush_cnt != 0) {  ← zflush_cnt
467:    if((volatile long)s->flush_active){             ← flush_active，301 漏了
```

而在 `:437` 用 **`LONG*`**（4 字节视图）写：

```
437:    InterlockedExchange((volatile LONG*)&s->flush_active,0);
```

⇒ **同一字段 `flush_active` 在 `:467` 被当 8 字节（LP64）读、在 `:437/:372/:400/:419/:380/:402` 被当 4 字节读写。**

**当前为何「恰好对」**（推理，未在代码中直接观测）：初值 0，所有写都只写低 4 字节且写 0 或 1，高 4 字节从未被写 ⇒ 保持 0 ⇒ 8 字节读的值 == 4 字节读的值。⇒ **巧合正确。**

**为何是雷**：一旦有人用 `RB_ASTORE32`/`RB_AOR32`（gcc 路 `__atomic_store_n`/`__atomic_fetch_or`，**宽度由 `p` 的实际类型决定**）对 `flush_active` 操作，gcc 下若 `flush_active` 仍是 `long`（8 字节）⇒ 写 8 字节 ⇒ 与 `:437` 的 4 字节视图**分裂** ⇒ `:467` 读到的值与 `:437` 写入的值可能不一致。

⇒ **`P1-8d` 的范围应从「`:362` 一行」扩到「`:361` + `:362` 两行」**，且 `:467` 的 `(volatile long)` 应改为 `(volatile LONG)`（与 `:378/:417` 的 `zflush_cnt` 处理对称）。

**注：这是**推理，未在代码中直接观测**（无 gcc 环境无法实测）。但它与 301 已认定的 `zflush_cnt` 同构，逻辑上必然成立。**

### 2.7 第 2 节结论

1. **`RB_ACAS32` 真实缺陷 1 条**（`cache.h:46` 返 `_Bool` 不返旧值）；主控报的「复合字面量取址」不成立（合法 C99）、「求值次数」不成立（`weak=0` 重试在库内）。
2. **`RB_ACAS32` 漏报 1 条**：`:46` 不约束 `p` 的宽度，宽度由 `LONG` 的 typedef 决定 ⇒ **301 §1607 的红线（`LONG`=`int32_t`）是这条缺陷的唯一防线**，必须保留。
3. **「只修宏 B 不够」—— 成立，且比主控更强**：B 不可独立验证（前三层不修到不了它 + 无 gcc 环境）⇒ **B 不是方案，是 A' 的子步骤**。
4. **三候选排序：C > A' > B**（与主控「A 为首」不同，见 2.5）。
5. **A' 的唯一真实雷区**：10 行 shim 里藏 5 个函数的返回语义（`Increment`/`Decrement` 返**新值**，`Exchange`/`CompareExchange`/`ExchangeAdd` 返**旧值**）⇒ **必须逐一列表，不能只说「CompareExchange 要返旧值」**。
6. **非 Windows 分支原生类型实数 50 处**（`LONG`41 + `PVOID`5 + `ULONG`3 + `BOOLEAN`1），非主控的 45。差额 5 处来自 `RB_WIRED_L2_ON_EVICT` 恒 1 的功能宏内代码（`cache_evict.c:95-96`、`cache.c:630`）。
7. **`P1-8d` 漏 `cache_internal.h:361` `flush_active`**（与 `:362` `zflush_cnt` 同构，且 `:467` 用 `(volatile long)` 读）。

---

## 3. gcc 分支严重度措辞是否低估

### 3.1 先把事实钉死：`cache_flush.c:372/:400` 在 gcc 下**编不过**

这是本节全部结论的地基，我实测三遍：

```
$ awk 'NR==372 || NR==400' src/core/cache_flush.c
372:    while (InterlockedCompareExchange((volatile LONG *)&s->flush_active, 1, 0) != 0) {
400:        if(InterlockedCompareExchange((volatile LONG*)&s->flush_active,1,0)!=0)return 0;
```

**两处都是裸 `InterlockedCompareExchange`，不是 `RB_ACAS32`。**

**全库没有任何 `Interlocked*` 的 gcc 替身**：

```
$ grep -rn "define Interlocked" src/ tools/ tests/
(无)

$ grep -rn "Interlocked" src/ --include=*.h | grep -v "cache.h" | grep -v "cache_internal.h"
src/common/rb_percpu.h:104,117        ← 内核侧（RB_KERNEL_BUILD 分支）
src/driver/rb_common.h:163,250,331,... ← 驱动侧
```

⇒ `cache.h` 的 gcc 分支（`:38-46`）只给了 **9 个 `RB_A*` 宏** 的 `__atomic_*` 替身，**一个裸 `Interlocked*` 都没替**（301 §1577 自己写了这一点 ✓）。

⇒ **gcc 编 `cache_flush.c` 时，`:372`/`:400` 在第 2 层（未声明函数）就炸**，报 `implicit declaration of function 'InterlockedCompareExchange'`；`-Werror=implicit-function-declaration` 下直接失败，即使不 `-Werror`，`LONG` 也已在第 1 层未定义。

**⇒ 结论：「gcc 语义下 `acquires(1)` → `!=0` 真 → 继续等待 → 死锁」这个链条在现状代码里**不可达** —— 那两行根本到不了运行期。**

### 3.2 主控的机理描述**基于一个错误前提**，必须推翻

主控给我的表述：

> - MSVC 语义（返回旧值）：`acquires(0)` → `!=0` 假 → **退出等待** ✓
> - gcc 语义（返回 bool）：`acquires(1)` → `!=0` 真 → **继续等待** ✗ **死锁**

**这个分析假设 gcc 下 `InterlockedCompareExchange` 存在且返回 `_Bool`。实际它不存在。**

**错误来源可追溯**：301 文档把 `cache_flush.c:372/:400` 当成 `RB_ACAS32` 的「第三分支」来推演。但 301 §1673 自己写的是「**保留裸 `InterlockedCompareExchange`**」—— 也就是说 301 **知道**这两处是裸调用，却在 §1549-1550 / §84-86 的推演里**把裸调用的语义套用了 `RB_ACAS32` 的 gcc 分支**（`_Bool`）。**这是两个不同的东西混在了一起。**

**精确的三层区分（必须写进设计）：**

| 场景 | `:372`/`:400` 的实际形态 | gcc 下的结果 | 是否正确 |
|---|---|---|---|
| **现状** | 裸 `InterlockedCompareExchange` | **编译期错误**（未声明） | 不可达 ⇒ 「死锁」命题**无对象** |
| **方案 B 落地，shim 返旧值**（301 §1626 要求） | 裸调用 → shim → `__atomic_compare_exchange_n` 取 `expected` 输出 | 返旧值 ⇒ `!=0` 语义与 MSVC 一致 | ✅ 正确 |
| **方案 B 落地，shim 写错返 bool** | 同上但 shim 返 `_Bool` | 极性反转（301 §1549-1550 的分析） | ❌ 错误，但这是**方案 B 的实施缺陷** |

⇒ **主控描述的后果属于第三行，而他把第三行的后果当成「gcc 分支」的固有属性来讲。** ⇒ 「gcc 分支会导致死锁」这个命题**在现状为假**（编译期）、**在正确实施方案 B 后也为假**（返旧值）。**它只在「方案 B 写错」时为真。**

### 3.3 301 内部已自我订正过「死锁」——主控给我的表述落后于 r4

301 §88 逐字：

> **⚠️ 同时订正我自己上一轮汇报里的一句话**：我说 `:372` 会「**死循环**」，**不准确**。`flush_acquire` 的自旋是**有界**的（`#define RB_FLUSH_ACQUIRE_SPINS 2000u`…）… **真实后果是「有竞争时未持锁却判定已持有」**，比死循环更坏：死循环至少会超时退出，而「以为自己持锁」会让两个 flusher 同时进 `flush_pass`。

⇒ **301（r4）已经撤回了「死锁/死循环」，改成「互斥失效」。主控给我的消息仍在用 r4 之前的「死锁」表述。** ⇒ 这是**主控与 301 的版本不同步**，需在最终裁决里统一到 r4 口径（「互斥失效」）。

**我复核 301 §88 这条订正：正确。** `:369-382` 的 `flush_acquire` 确实有 `RB_FLUSH_ACQUIRE_SPINS 2000u`（`:368`）上界，`:373` `if (++spin > RB_FLUSH_ACQUIRE_SPINS) return FALSE;`。⇒ **无界死锁不成立，有界互斥失效成立。**

**但 301 §1550 的 `:400` 分析里「`flush_active` 永久钉在 1」这一条仍然成立且是唯一真正的「永久」后果**——因为它不依赖循环，只依赖「成功 → `return 0` → 不清 `flush_active`」。这条是**状态污染**，不是死锁。⇒ **`:400` 的后果应表述为「永久状态污染」而非「死锁」，`:372` 应表述为「互斥失效」。** 两者都不是「死锁」。

### 3.4 「假修复」论据 —— 我同意结论，但**证据位置必须改**

主控的论据：

> 因为注释里写着 `/* FIX: 原 InterlockedCompareExchange 为 Windows 专属，gcc 下不可用 */`——**有人以为已经修好了**，这是假修复。

**这句话的存在性我核实了，但它在 `cache.h:44`，不在 `cache_flush.c:372` 附近。**

```
$ awk 'NR==44' src/core/cache.h
44:  #define RB_ALOAD32(p)   (rb_u32)__atomic_load_n((p), __ATOMIC_SEQ_CST)  /* FIX: 原 InterlockedCompareExchange 为 Windows 专属，gcc 下不可用 */

$ awk 'NR>=355 && NR<=372' src/core/cache_flush.c | grep -i "gcc\|fix\|windows"
356: /* [FIX DEADLOCK-1 2026-11-04] 有界获取串行 flush 所有权。
```

⇒ `cache_flush.c:356` 的 `[FIX DEADLOCK-1]` 是**另一个**修复（`:372` 的有界化），与 gcc 无关。**`cache.h:44` 的 FIX 注释是 gcc 可移植性的唯一一处「已修」标记。**

**这条注释的精确性质（比「假修复」更准确）：**

- `RB_ALOAD32` 的修改**本身是对的**：`InterlockedCompareExchange(p,0,0)` → `__atomic_load_n` 语义等价（都是原子读），改得没问题。
- **问题在于「改了一个，没说明其余 8 个宏 + 27 处裸调用怎么办」**。
- ⇒ 准确表述是「**局部真实修复 + 其余未修且无说明**」，不是「假修复」。

**为什么这个区别重要**：如果说是「假修复」，落码人会觉得「有人在骗人」；如果是「改了一个就以为改完了」，那是**认知盲区**，可以用「补一张清单」解决。**后者更可修，也更符合代码事实**（`:44` 的修改确实是真修复）。

**但主控的结论我完全同意**：**这条注释的存在，把「未修」变成了「看起来已修」** ⇒ **这是本项不能标低危的核心理由**，比「运行期后果」的理由更强，因为运行期后果在现状不存在。

### 3.5 独立裁定

**裁定：同意「不能标低危」，但必须换定级维度；反对「运行期死锁」的机理。**

**（1）为什么「不能标低危」—— 我给三个可量化判据，不靠修辞：**

| 判据 | 事实 | 若标「低危」会怎样 |
|---|---|---|
| **A. 修复成本被系统性低估** | 301 §1595-1605 估「≈22 行 / 3 文件」走方案 B；实测第 1 层就有 **50 处**原生类型（非主控的 45），第 2 层 **27 处**裸调用 | 标低危 ⇒ 排期按 22 行估 ⇒ **实际要动 5 个文件、77 处** ⇒ 排期失真 |
| **B. 验证不可行** | 本机 `which gcc clang` 空；`build.ps1` 全文只调 `cl.exe`（`:103 :198 :210 :263 :314 :591`）；`sources.manifest.json` core target 只有 MSVC release/asan（`:154-169`）；`ci.yml:32 runs-on: windows-latest` | 标低危 ⇒ 落码后**无法验证**，且**没有 CI 会红** ⇒ 「改完就以为好了」重演 `cache.h:44` 的剧本 |
| **C. 认知债会被继承** | `cache.h:44` 的 FIX 注释 + `ci.yml:145-147` 的注释（「只有真的用 GCC/clang 编一次才会暴露」）—— **注释承认了问题，但没有对应构建步骤** | 标低危 ⇒ 「注释已记录」被当成「已处理」⇒ 下一轮审计会像本轮一样**重新发现**同一批问题 |

⇒ **三条都独立成立，任一条都足以否掉「低危」。** 其中 **B 最硬**：一个「改不了、验不了、CI 不拦」的缺陷，其严重度不能按「当前不影响交付」来定，因为它的成本在**未来兑现时无人知道有多大**（301 §1609 自己写「没人知道它到底差多少，包括我」）。

**（2）为什么反对「运行期死锁」机理 —— 见 3.1/3.2/3.3。**

「死锁」这个词会带来两个错误决策：
- **误判紧急度**：死锁 ⇒ 需立即修。但现状它是**编译期错误**，不可能在运行期造成死锁 ⇒ **不需要紧急修**。
- **误判修法**：若相信「`:372/:400` 在 gcc 下会死锁」，就会去改这两行的比较式（`!=0` → `==0` 或引入新宏）。**301 §1552-1559 已经论证过这条路走不通**（`!=0` 与 `==0` 各对一半）。⇒ **基于错误机理去找修法，会走进 301 已经排除的死胡同。**

**（3）我给的定级（替换 301 §38 的「只影响可移植性」和 §2240 的「低」）：**

| 维度 | 定级 | 依据 |
|---|---|---|
| **对 Windows 交付的运行风险** | **零** | gcc 分支不参与任何 Windows 构建（`sources.manifest.json:154-169` 只有 MSVC） |
| **对「gcc 分支可用」这一声称的风险** | **高** | 该声称**从未被任何构建验证**；一旦有人按注释相信它可用，会得到 50 + 27 + 1 处错误，且**无一条来自 CI** |
| **认知债（误导后续开发者）** | **中—高** | `cache.h:44` 的 FIX 注释 + `ci.yml:145-147` 的注释 = **两次「记录了但没做」** |

⇒ **综合定级：中（不是低，也不是高）。** 理由：「低」忽略了 B/C 两条判据；「高」又会让它挤占 P0-1/P2-6 的资源，而它对交付零风险。**「中 + 明确的消灭路径（C 方案）」是最诚实的定级。**

**（4）一个比「严重度」更有效的处置：把它变成「不可能被误解」的状态。**

严重度是**标签**，标签不改变行为。**能改变行为的是「构建期硬失败」**（= 第 2 节的 C 方案）：

```c
/* cache.h 的 #else 分支，替换 :39-46 */
#else
  #error "RAMBlockCache core: the non-Windows (gcc/clang) atomics branch is NOT \
supported and has NEVER been compiled. It has 50 undefined Windows types \
(LONG/PVOID/ULONG/BOOLEAN), 27 bare Interlocked* calls, and RB_ACAS32 returns \
_Bool instead of the old value. To enable it, see P1-AP-1 / P1-AP-1b and add a \
gcc build step to CI. See cache.h:44 for the one partial fix that was made."
#endif
```

⇒ **效果：`cache.h:44` 的误导性注释被 `#error` 直接覆盖**（编不过就没法「以为已修」）；**「50 处 / 27 处 / 1 处」写进错误信息**（下一个人拿到的不是猜测而是清单）；**「需要加 CI 步骤」写进错误信息**（堵住「改了但没验证」的循环）。

这比「定级为高」有用得多。**⇒ 我的最终立场：严重度定为「中」，处置手段定为「`#error` 硬失败」；两者都比「低危 + 注释」强。**

### 3.6 我对 301 「档 2 无需迁」的实质反对 —— 有一个**现成的正确修法**被漏掉了

301 §1673 / §1552-1559 的核心论证是：`:372/:400` 只能在两种坏修法（改比较式 / 迁 `RB_ACAS32`）之间选，所以「保留裸调用 + 修宏」是唯一解。

**这个论证漏了第三条路，而且是最好的一条。**

`cache_internal.h:245-269` **已经有三路齐全的抽象**（主控自己也在消息里指出了这一点）：

```c
#ifdef RB_KERNEL_BUILD
  #define RB_FL_TRY(s)   (InterlockedCompareExchange((volatile LONG*)&(s)->flush_active,1,0)==0)
  ...
#elif defined(_MSC_VER)
  #define RB_FL_TRY(s)   (InterlockedCompareExchange((volatile LONG*)&(s)->flush_active,1,0)==0)
  ...
#else
  #define RB_FL_TRY(s)   (__sync_val_compare_and_swap(&(s)->flush_active,0,1)==0)
  ...
#endif
```

`cache_flush.c:6` 有 `#include "cache_internal.h"` ⇒ **`RB_FL_TRY` 在 `cache_flush.c` 内可用。**

**而 `RB_FL_TRY(s)` 的三路语义完全一致**（都是「抢到返非 0」）：
- kernel/MSVC：`InterlockedCompareExchange(p,1,0)` 返旧值，`==0` 即「旧值 0 = 抢到」⇒ TRUE ✓
- gcc：`__sync_val_compare_and_swap(p,0,1)` 返旧值，`==0` 即「抢到」⇒ TRUE ✓

⇒ **把 `:372` 改写成用 `RB_FL_TRY`，三路全对，且不依赖 `RB_ACAS32` 是否修好：**

```c
/* 现状 :372 */
while (InterlockedCompareExchange((volatile LONG *)&s->flush_active, 1, 0) != 0) {
    if (++spin > RB_FLUSH_ACQUIRE_SPINS) return FALSE;
    RB_BACKOFF(spin);
}

/* 建议：改用已有抽象（语义等价，三路一致） */
while (!RB_FL_TRY(s)) {
    if (++spin > RB_FLUSH_ACQUIRE_SPINS) return FALSE;
    RB_BACKOFF(spin);
}
```

同样 `:400`：`if (!RB_FL_TRY(s)) return 0;`

**这个修法的优势（对比 301 的两个候选）：**

| 方案 | 正确性来源 | 依赖 `RB_ACAS32` 修好吗 | 改动量 |
|---|---|---|---|
| 保留裸调（301 §1673） | 依赖「将来有人加对 shim」 | **是**（301 §1626） | 0 |
| 改比较式（301 已否） | 无（各对一半） | — | 2 行 |
| **改用 `RB_FL_TRY`（我的建议）** | **该宏本身三路已对** | **否** | **2 行** |

⇒ **`:372/:400` 根本不需要等 `P1-AP-1`。** 301 把它们捆在 `P1-AP-1` 上的**唯一理由**是「保留裸调后靠修宏自愈」——而**改成 `RB_FL_TRY` 就绕开了这个依赖**。

**这样 §1.7.1b 的结论要再改一次：不是「2 处有条件无需迁」，而是「2 处应迁到已有的 `RB_FL_TRY`，无条件、零依赖」。** 这也是对 301 §2244（「计数订正（两次）」）的第三次订正 —— **从「0 处需迁」改成「2 处应迁（迁到已有抽象，不是迁到 `RB_ACAS32`）」**。

**代价与限制（我如实列出）：**
- `RB_FL_TRY` 自身有双宽度问题（`flush_active` 是 `volatile long`，gcc 下 `__sync_val_compare_and_swap` 按 8 字节操作，而 kernel/MSVC 分支强转 `(volatile LONG*)` 按 4 字节）⇒ **这依赖 `P1-8d` 把 `:361` 改成 `volatile LONG`**（见 2.6）。⇒ **`:372/:400` 的迁移前置 = `P1-8d` 完成，而不是 `P1-AP-1`。** 依赖更轻、更可控。
- `RB_FL_TRY` 目前**无任何调用者**（`grep "RB_FL_TRY("` 只命中定义）⇒ 它是**从未被使用过的抽象**，迁移后它第一次被真正使用。**这是一把双刃剑：好处是「设计时就考虑了三路」，风险是「三路都没被编过」**（gcc 路 `__sync_*` 同样从未编译）。⇒ **迁移可以消灭「裸调用」这一层的可移植债，但不能消灭「gcc 分支从未编译」这个根债。** 后者只有第 2 节的 C 或 A'+CI 能解决。

⇒ **所以我的最终建议一致指向同一个顺序：C（`#error`，1 commit，立刻消灭误导）→ 有 gcc 环境后 A'（含 CI 步骤）→ 期间顺手把 `:372/:400` 迁到 `RB_FL_TRY`（2 行，与 `P1-8d` 同批）。** 不需要等 `P1-AP-1`。

### 3.7 第 3 节结论

1. **「gcc 分支会导致运行期死锁」—— 推翻。** `cache_flush.c:372/:400` 是裸 `InterlockedCompareExchange`，gcc 下无声明 ⇒ **编译期错误**，运行期不可达（3.1/3.2）。
2. **301（r4）已自行撤回「死锁」改为「互斥失效」（§88），主控给我的表述是 r4 之前的版本** ⇒ 需版本对齐（3.3）。
3. **「不能标低危」—— 同意，但理由换成三条可量化判据**（成本低估 77 处 vs 22 行 / 验证不可行 / 认知债继承），不依赖「运行期后果」（3.5）。
4. **综合定级：中**。对 Windows 交付运行风险 = 零；对「gcc 可用」声称的风险 = 高；认知债 = 中—高（3.5 (3)）。
5. **「假修复」—— 同意结论，修正性质**：`cache.h:44` 的修改本身是真的，问题是「改了一个就以为改完了」。准确表述「局部真实修复 + 其余未修且无说明」（3.4）。
6. **301 §1673「保留裸 `InterlockedCompareExchange`」—— 推翻**：`cache_internal.h:245-269` 已有的 `RB_FL_TRY` 三路齐全，`:372/:400` 应迁到它（2 行、无条件、不依赖 `P1-AP-1`，前置仅 `P1-8d`）（3.6）。
7. **最有效的处置不是定级，是 `#error` 硬失败**（同第 2 节 C 方案），并把「50 / 27 / 1」写进错误信息（3.5 (4)）。

---

## 4. 推翻主控结论清单

主控明确要求被推翻。以下逐条列「主控说了什么 / 错在哪 / 正确是什么」。**标 ⛔ 的是我认为必须改文档才能落码的；标 ⚠ 的是措辞/口径订正，不改也不影响落码正确性。**

### ⛔ R-1　「哨兵 `0x8000` 被 `:102` 的 `c <= -100` 拦下 = 无意的正确防护/巧合」

- **主控说**：「`c = -3276` ⇒ 被 `:102` 的 `<= -100` 拦下。**这是无意的正确防护，还是巧合？**」并在 §1.4.4 (4) 第三条写「修了偏移 + 单位、不处理 `0x8000`：`c = −32768` ⇒ 撞上 `:102 if (c <= -100) return;` ⇒ **被静默吞掉**，恰好无害」。
- **错在哪**：**该分支在现状不可达。** `c` 的取值来自偏移 20（`rbthermal.c:84`），而偏移 20 是官方 `Reserved1[1]` 低半字，规范恒 0 **且** `rbthermal.c:62` 栈清零 + `rbattach.c:312` 池清零 + `:347` 全 512 B 回拷（**双重清零**）⇒ 读回恒 0 ⇒ `c = 0`，`:102` 条件为假 ⇒ **哨兵路径一次都不会被走到**。另实测 `rbthermal.c` 全文无 `0x8000` / `NOT_REPORTED` 引用（`grep` 零命中）⇒ 从未处理过哨兵，也无从「被拦下」。
- **正确是什么**：哨兵**不是现状的一部分**，它是**修复后才第一次变得可达的新路径**。因此：①「防不防护」这个问题在现状无对象；②补丁必须判哨兵的理由不是「`:102` 恰好兜底」，而是「**修复引入了现状不存在的失败路径，那条路径恰好被 `:102` 掩住，掩体随时会被人拆**」；③文档必须把这段从「现状分析」移到「**修复的风险面**」。

### ⛔ R-2　「只修 A（偏移）⇒ 日志里 `c` 不再是 0 ⇒ 看起来修好了 ⇒ 比现状更难发现」

- **主控说**：「日志里 `c` **不再是 0**，看起来「修好了」；但 `4 >= 68` 仍然恒假 ⇒ 行为一点没变；而且比现状更难发现，因为「0」这个值本身就像 bug，「4」看起来像个（偏低的）温度读数。」
- **错在哪**：**代码从不输出 `c`。** 实测：`grep -rn "thermal:" src/` 只命中 `rbthermal.c:106`（`prefetch paused`）与 `:108`（`prefetech resumed`），两条 `RbLog` **都不带 `c`**；`Rb2Count(14,1)`（`:105`）只计「暂停事件」次数、不带温度；`RbThermQueryC` 的返回值只赋给局部 `c`（唯一调用点 `:99`），**不进入任何日志/计数器/IOCTL 返回结构**（`grep "Therm" | grep -i "stat\|ioctl\|report"` 只命中函数定义）。
- **正确是什么**：只修 A 时 `c = 4` 这个值**在运行期完全不可见**，日志一条都不会多（`:103` 判假、`:107` 需 `Paused=1` 而 `Paused` 恒 0）。**可观测差异为零** ⇒ 不是「看起来像温度」，而是「**完全看不见**」——比主控描述的**更隐蔽**。
- **连带必改**：§1.4.6 的验收判据「`c` 与外部读数在 ±2℃ 内一致」**在当前代码上不可执行**（没有任何通道能看到 `c`）。⇒ **P1-1 的补丁范围必须增加「温度读数观测通道」一项**（一行限频 `RbLog` 或新增计数槽），否则文档自带的验收判据是死条文。

### ⛔ R-3　「gcc 分支下 `cache_flush.c:372/:400` 会导致**死锁 / 继续等待**」

- **主控说**：「MSVC 语义（返回旧值）：`acquires(0)` → `!=0` 假 → **退出等待** ✓；gcc 语义（返回 bool）：`acquires(1)` → `!=0` 真 → **继续等待** ✗ **死锁**」。
- **错在哪**：`cache_flush.c:372/:400` 是**裸 `InterlockedCompareExchange`**（实测原文），**不是 `RB_ACAS32`**。而 gcc 分支**不提供任何 `Interlocked*` 替身**（`cache.h:38-46` 只替了 9 个 `RB_A*`；`grep -rn "define Interlocked" src/ tools/ tests/` 零命中）⇒ gcc 下这两行是**编译期错误（未声明标识符）**，**运行期不可达**。⇒「继续等待/死锁」的前提（「gcc 下该函数存在且返 `_Bool`）不存在。
- **正确是什么**：
  1. 现状：**编译期错误**，不是运行期死锁。
  2. 该「极性反转」后果只在「**方案 B 的 shim 写错成返 bool**」时出现，属于**实施方案的实施缺陷**，不是「gcc 分支的固有属性」。
  3. `:372` 的正确后果表述是「**有竞争时未持锁却判定已持有 ⇒ 互斥失效**」（**有界**：`RB_FLUSH_ACQUIRE_SPINS 2000u`，`cache_flush.c:368/:373`）；`:400` 是「**抢到锁后 `return 0` 且不清 `flush_active` ⇒ 该字段永久钉在 1 ⇒ 该流 flush 系统性失效**」（**状态污染**）。**两者都不是「死锁」。**
  4. **301（r4）§88 已经自行撤回过「死锁/死循环」并改成「互斥失效」** ⇒ 主控给我的表述是 r4 **之前**的版本，需对齐。

### ⛔ R-4　「`cache_flush.c:372/:400` 必须等 `P1-AP-1` 修宏后才能正确」

- **主控/301 说**（301 §1673、§1626）：「**保留裸 `InterlockedCompareExchange`**（靠 P1-AP-1 修宏后语义正确）」，⇒ 这 2 处「**有条件无需迁**，条件 = P1-AP-1 已修」。
- **错在哪**：漏了一条现成的第三条路。`cache_internal.h:245-269` 的 **`RB_FL_TRY` 三路分支齐全**（kernel/MSVC 用 `InterlockedCompareExchange(p,1,0)==0`，gcc 用 `__sync_val_compare_and_swap(p,0,1)==0`），**三路语义一致**（都是「抢到返非 0」），且 `cache_flush.c:6` 有 `#include "cache_internal.h"` ⇒ **可用**。改成 `while (!RB_FL_TRY(s))` / `if (!RB_FL_TRY(s)) return 0;` 即三路全对，**完全不依赖 `RB_ACAS32`**。
- **正确是什么**：`:372/:400` 应**迁到已有的 `RB_FL_TRY`**（2 行），**前置条件只依赖 `P1-8d`（`cache_internal.h:361` `flush_active` 改 `volatile LONG`，否则 `__sync_*` 按 8 字节操作与 4 字节视图分裂），不依赖 `P1-AP-1`**。⇒ 301 §1.7.1b 的结论需第三次订正：不是「0 处需迁」也不是「2 处有条件无需迁」，而是「**2 处应迁（迁到 `RB_FL_TRY`）**」。

### ⚠ R-5　「`PVOID` 2 处 / `ULONG` 1 处 / 原生类型 45 处」

- **主控说**：非 Windows 分支内 Windows 原生类型 **45 处**（`LONG` 41 / `PVOID` 2 / `ULONG` 1 / `BOOLEAN` 1）。
- **错在哪**：**只数了 `cache_internal.h:67` 那一个原型**。漏了 `cache_evict.c:95,96,104,106` 与 `cache.c:630` —— 这些**藏在 `#if RB_WIRED_L2_ON_EVICT`** 里，而该宏**恒为 1**（`src/common/rb_wiring.h:8` `#define RB_WIRED_L2_ON_EVICT 1`，全库唯一定义）⇒ **gcc 一定编到**。
- **正确是什么**：**≈50 处**（`LONG` 41 ✓、`PVOID` 5、`ULONG` 3、`BOOLEAN` 1 ✓）。**性质区别**：藏在**功能宏**（恒 1）里的会被编到，藏在**平台宏**里的不会 —— 主控混淆了这两类。（注：精确数字仍需 gcc 实编确认，本机无 gcc，见「未评审」。）

### ⚠ R-6　「`RB_ACAS32` 的 `&(rb_u32){(c)}` 是缺陷」

- **主控说**（消息中列为宏缺陷之一）：「`&(rb_u32){(c)}` 对复合字面量取址」。
- **错在哪**：这是**合法的 C99 复合字面量**，在其所在**块作用域**内有效，`__atomic_compare_exchange_n` 在调用期间对 `*expected` 的写入是安全的。**不是 UB，不构成缺陷。** 而且「每次求值重新初始化 `expected`」在 CAS 循环场景下**恰好是想要的语义**。
- **正确是什么**：**撤回这一条。** 写进文档反而会误导落码人做无谓修改。

### ⚠ R-7　「`RB_ACAS32` 的缺陷只有『返 `_Bool`』一条」

- **主控说**：缺陷是「gcc 版返回 `_Bool`，MSVC 版返回旧值」。
- **漏在哪**：**漏了宽度约束**。`cache.h:24/:37` 强转 `(volatile LONG *)`（**强制 4 字节视图**）；`:46` **把 `p` 原样传下去**（宽度由 `p` 的实际类型决定）。⇒ 若 `LONG` 被 typedef 成 `long`（LP64 = 8 字节），同一个宏在三路操作**不同宽度** ⇒ ABI 分裂。
- **正确是什么**：301 §1607 的红线「**`LONG` 必须 typedef 成 `int32_t`，不能是 `long`**」**就是这一条缺陷的唯一防线，必须保留**。但理由要从「与 Windows 布局一致」（结果导向）改成「**三分支必须同宽度**」（因果导向）——前者不解释为什么，后者能防住「只改 typedef 不改宏」的半修。

### ⚠ R-8　「B（只修宏）不够」的**理由**需要换

- **主控说**：「只修宏（B）够不够？我判断不够」。
- **我的裁定**：**结论正确，但『不够』这个词太弱。** B 的真正问题是：**它不是一个可独立交付的方案。** ①前三层（50 处类型 + 27 处裸调用 + `DECLSPEC_ALIGN`）不修，到不了第 4 层；②本机无 gcc（`which gcc clang` 空）、`build.ps1` 只调 `cl.exe`、`ci.yml` 是 `windows-latest` ⇒ 第 4 层**无法被任何构建验证**。⇒ **B 只是 A' 的子步骤**，不能独立立项。
- **正确是什么**：候选排序 **C > A' > B**（不是主控的「A 为主」）。**C（`#error` 硬失败）是当下最优**：零风险、消灭「假修复」载体、把「50/27/1」写成错误信息。**A' 只在确定要做 gcc 构建时才是正确解，且必须连 CI 步骤一起交付** —— 否则 A' 与 C 的差别只是「能编但没人编」。

### ⚠ R-9　「`cache.h:44` 是假修复」

- **主控说**：注释里写着 `/* FIX: 原 InterlockedCompareExchange 为 Windows 专属，gcc 下不可用 */` ——「**有人以为已经修好了**，这是假修复，比没修更危险」。
- **部分错**：**该注释在 `cache.h:44`（`RB_ALOAD32`），不在 `cache_flush.c:372/:400` 附近**（`:356` 的 `[FIX DEADLOCK-1]` 是另一件事，与 gcc 无关）。且 `RB_ALOAD32` 的修改**本身是真修复**（`InterlockedCompareExchange(p,0,0)` → `__atomic_load_n` 语义等价）。
- **正确是什么**：**「局部真实修复 + 其余 8 个宏与 27 处裸调用未修且无说明」**，不是「假修复」。**结论我完全同意**（这条注释把「未修」变成「看起来已修」⇒ 不能标低危），但性质要说准：**这是认知盲区（改了一个就以为改完了），不是欺骗**。这个区别决定了修法 —— **补一张清单 + `#error`** 就能解决，不需要「追责式」的处置。

### ⚠ R-10　「`ret >= 22` 判据**永远**成立，等于没判」

- **主控说**：「官方最小合法返回是 24+16=40（`InfoCount ≥ 1` 时），所以这个判据**永远成立**，等于没判。」
- **错在哪**：`ret` 是设备实测返回字节数（`rbattach.c:348` `*returned = Iosb.Information`），**无下界保证**。`InfoCount == 0` 的设备可合法返回 24；虚拟盘/桥接可能返回 0/8/16 ⇒ `ret < 22` **可以发生**。
- **正确是什么**：**「22 远低于任何 `InfoCount ≥ 1` 的合法返回（≥40），因此对『读到 `Temperature`』毫无保护作用」** —— 结论方向（判据无效）一致，但「永远成立」过强。**并且要补一句正面价值：补丁把 `need` 从 22 改成 40，本身就是一个独立必要修复**（否则 `InfoCount ≥ 1` 但 `ret = 24` 时补丁会读 `outBuf` 中 24..39 的 0 区，语义错）。

### ⚠ R-11　「`NumberOfTemperatures` 误读是缺陷（F6）」

- **主控说**（§1.4.2 (1) / F6）：「把它当 ULONG 且叫 `NumberOfTemperatures`」「能工作但不可移植」。
- **错在哪（指定性）**：**功能上完全正确**。该 ULONG 位于偏移 12，覆盖 `InfoCount`(12..13) + `Reserved0[2]`(14..15)；`Reserved0` 规范恒 0 **且**双重清零 ⇒ 高 2 字节恒 0 ⇒ **读出的 ULONG 数值上等于 `InfoCount`**，`InfoCount ≤ 65535` 无截断、无符号问题。⇒ `:82 >= 1` **等价于** `di->InfoCount >= 1`。
- **正确是什么**：从「失败模式」**降级为「风格问题」**，并写一句「**改用官方结构体后这一行自然变成 `di->InfoCount`，无需单独讨论**」—— 防止落码人以为要专门加条件（如 `>= 1 && ret >= 26`）。

### ⚠ R-12　「`Index 0 may indicate a composite value` ⇒ 取 `[0]` 通常取最热传感器」

- **主控说**（§1.4.4c (6)）：「对『SSD 过热就暂停预取』这个用途，**复合值正是想要的（它通常取最热传感器）**。」
- **错在哪**：SDK 头 `:2638` 原文只有 `may`（`Index 0 may indicate a composite value`），**未规定复合值取最热**。「通常取最热」是**推测**（推理，未在代码或文档中直接观测）。
- **正确是什么**：保留「取 `[0]`」的结论（我同意），但理由改成**安全方向论证**：「SDK 语义为 may-be-composite；即使退化为单传感器，误差方向是**低估**温度 ⇒ 护栏**偏保守**（该暂停时不暂停），**不会误暂停**」。**去掉「通常取最热」的断言** —— 因为若实际取的是最冷传感器而文档说是最热，下一个人会基于错误前提去「优化」成遍历求最大。

### ⚠ R-13　`P1-8d` 范围「`cache_internal.h:362` 单行」

- **主控/301 说**（301 §1750、§2239）：「`P1-8d`：`cache_internal.h:362` 单行改动，独立一个补丁」（指 `zflush_cnt`）。
- **漏在哪**：**`:361` `flush_active` 同构，301 漏了。** `:467` 用 `(volatile long)s->flush_active`（LP64 下 8 字节读），而 `:372/:400/:419/:437/:380/:402` 全用 `(volatile LONG*)`（4 字节）。⇒ 同一字段双宽度。
- **正确是什么**：`P1-8d` 范围扩到 **`:361` + `:362` 两行**，且 `:467` 的 `(volatile long)` 改为 `(volatile LONG)`（与 `:378/:417` 对 `zflush_cnt` 的处理对称）。**注：这是推理，未在代码中直接观测**（无 gcc 环境无法实测）；但与 301 已认定的 `zflush_cnt` 完全同构，逻辑必然成立。

### ⚠ R-14　「`break` 在 `do{}while(0)` 内是安全的」

- **主控补丁**（§1.4.4 (ii)）：`if ((USHORT)t == STORAGE_TEMPERATURE_VALUE_NOT_REPORTED) break;`
- **不是错，是易误读**：`break` 跳到 `:86` 的 `while(0)` 之后 ⇒ **会执行到 `:87` 的 `RbDerefExt(ext)`** ⇒ 引用**不泄漏** ✓。但在 `do{...}while(0)` 里用 `break` 做「提前结束」，**极易被误读为「跳过了去引用」**。
- **正确是什么**：建议改写成无 `break` 的形式（`if (...) { /* keep c = -1000 */ } else { c = (LONG)t; }`），语义相同、无歧义。**不改也不影响正确性**，故标 ⚠ 而非 ⛔。

### 我**不**推翻的主控结论（明确列出，避免团队误以为我全盘否定）

| # | 主控结论 | 我的复核 |
|---|---|---|
| 1 | `Temperature` 在 `STORAGE_TEMPERATURE_INFO` 内偏移 **2**，`sizeof` = **16** | ✅ 逐字段复核通过 |
| 2 | `TemperatureInfo` 在描述符内基址 **24**，`Temperature` 绝对偏移 **26** | ✅ 通过 |
| 3 | 单位是**整摄氏度**（`// Signed value; in Celsius.`），`/10` 是错的 | ✅ 通过（四处注释统一 `in Celsius`） |
| 4 | 偏移 20 落在 `Reserved1[1]` 低半字 ⇒ **恒 0** | ✅ 通过，且清零是**双重**的（`:62` + `rbattach.c:312/:347`） |
| 5 | 现状 = **永不暂停**（不是「暂停得晚」） | ✅ 通过；更强的旁证：`Paused` 恒 0（`:104` 不可达），`ret < 22` 是第二条「不暂停」路径 |
| 6 | 只修 L1 或只修 L2 其中一个，**行为都不变** | ✅ 逐格验算通过 |
| 7 | 修偏移 + 单位 + 不判哨兵 ⇒ `c = -3276` ⇒ 被 `:102` 吞掉 | ✅ 数值正确（`-32768/10 = -3276`，向零截断） |
| 8 | 必须**显式判哨兵**（`(USHORT)t == 0x8000`），不能依赖 `:102` | ✅ 结论通过（但理由要按 R-1 改写） |
| 9 | `C_ASSERT` 在本构建可用（`ntdef.h:216-220`，`#ifndef SORTPP_PASS`） | ✅ 通过；项目连写先例 `rb_common.h:496-497` 已编译 |
| 10 | `need = 24 + 16 = 40`（不是 26，不是 `sizeof(DESCRIPTOR)`） | ✅ 通过；`ANYSIZE_ARRAY 1`（`ntdef.h:76`）使 F4 的巧合成立 |
| 11 | 推荐**方案 A**（改用官方结构体），理由是「偏移由 SDK 保证而非人算」 | ✅ 通过，理由成立 |
| 12 | 27 处裸 `Interlocked*` 的**分布逐行正确**（`cache.c` 3 / `cache_internal.h:103` 1 / `cache_flush.c` 19 / `cache_read.c` 4） | ✅ 逐行核对通过 |
| 13 | **只修宏 B 不够** | ✅ 结论通过（理由按 R-8 加强） |
| 14 | 不能把 gcc 分支标「低危」 | ✅ 同意（理由按 3.5 换成三条可量化判据） |
| 15 | 301（r4）§88 的「有界 ⇒ 不是死循环」自我订正 | ✅ 通过（`:368 RB_FLUSH_ACQUIRE_SPINS 2000u`、`:373` 上界） |

---

## 5. 未评审

以下内容**我未评审**，不得据此推断"已通过"：

- **301 全文**（201 KB / 2713 行）。我按指示只读摘录包 + 按行号精确取用（`grep -n` / `awk NR`），读了约 12 个片段（§0.3、§1.4 全、§1.7.1b 尾、§1.7.2、§3.3、§6 摘录）。**§1.5 P1-2（注册表热路径）、§1.9 F-2-b、附录 A.8 完全未读**。
- **机制正确性轴**（并发 / 发布序 / 重建链）—— 属 redteam-a 职责，我未评审。本次不涉及 `flush_pass` 内部并发正确性、`chunk_free`/`chunk_unref` 的引用计数竞态（只审了宏的返回值语义，未审协议的并发正确性）。
- **0x7F / DOUBLE_FAULT 崩溃** —— **未复现**，未评审。
- **精确的 gcc 编译错误清单** —— 本机 `which gcc clang` 返回空，**未编译**。第 2/3 节的「50 处 / 27 处」是**条件栈静态计数**，非编译器实测输出。⇒ **「50」这个数字需要在有 gcc 的环境下复核**（301 §1609 的自我警告同样适用：真实数字必须编一次才知道）。
- **`RB_FL_TRY` 三路语义的正确性** —— 我论证了「语义一致」，但 `__sync_val_compare_and_swap` 那条路径**从未被任何构建编译过**（`grep "RB_FL_TRY("` 只命中定义，零调用者）。⇒ 3.6 的建议是**静态推导**，未经运行验证。
- **`cache_testhook.inc` 与 `RB_EVICT_HOOK_EXTERNAL`** —— 只确认了 `cache.c:626` 的条件对 gcc 成立，未审 `.inc` 内容是否还有平台依赖。
- **用户态 ASan 宿主（`tests/core`）** —— 只看了 `pthread.h` / `stdatomic.h` 两个 shim 的存在，未审其正确性；未评审 P1-1 在 user-mode 下是否有等价路径。
- **P1-1 的实际盘温验证** —— 未实测（无 68 ℃ 的真实盘、未热开 `RB2F_THERMAL`）。§1.4.6 的「可免重启验证」路径我**只核了门控存在**（`rbfeat.c:526`），未实际执行。
- **`RbSendSyncIoctl` 的并发/超时正确性** —— 只读了 `:295-355` 用于确认「清零 + 回拷」，未审其 ownership/引用计数（另有 DEADLOCK-1 相关注释在 `:356` 附近，未展开）。

---

## 6. 一页纸给 team-lead

**P1-1 温度护栏**：主控的 ABI 硬数据**七项全对**（偏移 2/16/24/26、整摄氏度、偏移 20 恒 0、永不暂停）。**但两条必须推翻**（R-1/R-2）：哨兵在现状**不可达**（不是「侥幸防护」），且**代码从不输出 `c`** ⇒ §1.4.6 验收判据不可执行，**补丁必须补观测通道**。方案 A + `C_ASSERT` + 判哨兵，我全部同意。

**`RB_ACAS32`**：真实缺陷只有 **1 条**（返 `_Bool`）；主控报的「复合字面量取址」**不成立**；漏报「宽度依赖 `LONG` typedef」。**B 不够**（且不可独立验证）。**排序 C > A' > B**：先 `#error` 硬失败，等有 gcc 环境再 A'（必须带 CI 步骤）。

**gcc 分支严重度**：**「不能标低危」同意，但机理推翻**（R-3）——`:372/:400` 是裸调用，gcc 下是**编译期错误**不是运行期死锁；301 §88 已自行撤回「死锁」。**综合定级「中」**。**并且 `:372/:400` 应迁到已有的 `RB_FL_TRY`（2 行，不依赖 `P1-AP-1`）**，这是 301 漏掉的第三条路（R-4）。

---