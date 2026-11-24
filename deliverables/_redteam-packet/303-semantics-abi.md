# 303 红队评审材料包（team-lead 摘录）

> 来源：`deliverables/301-kernel-batch2-fix-design-2026-11-21.md`（r4）
> 行号即原文行号。不要整篇读 301。

---

## A. P1-1 温度护栏（原文 §1.4，行 554-914）

### §1.4 P1-1 —— 温度护栏读出恒 0℃（自写结构偏移错 + 单位错 + 哨兵未处理）

#### 1.4.1 真实行号（HEAD `73503c7`）

```
$ grep -n "RB_ST_TEMP\|TemperatureInfo\|NumberOfTemperatures\|offsetof\|/ 10" src/driver/rbthermal.c
65:    typedef struct _RB_ST_TEMP {
66:        ULONG Version, Size, Flags, NumberOfTemperatures, FeatureFlags;
67:        SHORT TemperatureInfo[1];
68:    } RB_ST_TEMP;
69:    RB_ST_TEMP *di = (RB_ST_TEMP *)outBuf;
81:            ret >= offsetof(RB_ST_TEMP, TemperatureInfo) + sizeof(SHORT) &&
82:            di->NumberOfTemperatures >= 1)
84:            c = di->TemperatureInfo[0] / 10;     /* 0.1C -> 摄氏度 */
```

闸门与阈值：

```
$ grep -n "RB_THERM_PAUSE_C\|RB_THERM_RESUME_C\|s_PauseC" src/driver/rbthermal.c
19:#define RB_THERM_PAUSE_C    68
20:#define RB_THERM_RESUME_C   58
27:static ULONG    s_PauseC = RB_THERM_PAUSE_C, s_ResumeC = RB_THERM_RESUME_C;
102:    if (c <= -100) return;                    /* 查询失败不摆动状态 */
103:    if (!t->Paused && c >= (LONG)s_PauseC) {
```

#### 1.4.2 机理

**（1）偏移错在哪。**

自写结构 5 个 `ULONG` 占偏移 0/4/8/12/16，`SHORT TemperatureInfo[1]` 落在 **20**。而官方（`ntddstor.h`，SDK 10.0.26100.0 第 2636-2676 行，逐字读过）：

```
STORAGE_TEMPERATURE_DATA_DESCRIPTOR
  ULONG  Version             offset 0   size 4
  ULONG  Size                offset 4   size 4
  SHORT  CriticalTemperature offset 8   size 2
  SHORT  WarningTemperature  offset 10  size 2
  USHORT InfoCount           offset 12  size 2      ← 自写结构把它当 ULONG 且叫 NumberOfTemperatures
  UCHAR  Reserved0[2]        offset 14  size 2
  ULONG  Reserved1[2]        offset 16  size 8      ← 自写结构的 TemperatureInfo 落在这里（20..21 = Reserved1[1] 的低 2 字节）
  STORAGE_TEMPERATURE_INFO TemperatureInfo[1] offset 24

STORAGE_TEMPERATURE_INFO
  USHORT Index               offset 0   size 2
  SHORT  Temperature         offset 2   size 2      ← 描述符内绝对偏移 24+2 = 26
  SHORT  OverThreshold       offset 4
  SHORT  UnderThreshold      offset 6
  BOOLEAN ×3 + UCHAR         offset 8..11
  ULONG  Reserved1           offset 12  size 4
  sizeof(STORAGE_TEMPERATURE_INFO) = 16
```

⇒ 代码读的是 **偏移 20**，官方 `Temperature` 在 **偏移 26**。20..23 是 `Reserved1`，**规范要求恒 0**，且 `outBuf[512] = {0}` 已预清零 ⇒ **读出恒 0**。

**（2）单位错。** 官方头注释逐字：`SHORT Temperature; // Signed value; in Celsius.` —— **整摄氏度**，不是 0.1℃。`/10` 把任何真实读数缩小 10 倍。

**（3）哨兵未处理。** `#define STORAGE_TEMPERATURE_VALUE_NOT_REPORTED 0x8000`（`ntddstor.h:2634`），即「该值未上报」。因为 `Temperature` 是 `SHORT`，`0x8000` 的**有符号值是 −32768**。

**（4）两个错误互相抵消，这才是本条最凶的地方。**

- 现状：`c = 0 / 10 = 0`。
- 若只修偏移、不修单位：`c = 68 / 10 = 6` ⇒ 阈值 68 依旧永不触发（**看起来像修好了，实际更隐蔽**）。
- 若只修单位、不修偏移：`c = 0` ⇒ 无变化。
- 若修了偏移 + 单位、**不处理 `0x8000`**：`c = −32768` ⇒ 撞上 `:102 if (c <= -100) return;` ⇒ **被静默吞掉**，恰好无害。
- 若修了偏移 + 单位 + 顺手把 `:102` 的哨兵删掉 ⇒ `c = −32768`，然后 `:108` 的恢复分支 `c <= s_ResumeC(58)` 成立 ⇒ 每拍都在「恢复」路径上打日志（**日志风暴**），而不是误暂停。方向是安全的，但会污染环日志。

⇒ **`0x8000` 必须显式判，不能依赖 `:102` 兜底。** 这是本补丁的第一条失败模式。

**（5）判据过弱（次要）。** `:81 ret >= offsetof(RB_ST_TEMP, TemperatureInfo) + sizeof(SHORT)` = `20 + 2 = 22`。官方最小合法返回是 `24 + 16 = 40`（`InfoCount ≥ 1` 时），所以这个判据**永远成立**，等于没判。

#### 1.4.3 `ntddstor.h` 在 WDK-less 构建下是否可用 —— team-lead 要我核的那一条

**结论：可用，而且现在就已经在用。** 三条证据（从强到弱）：

1. **结构性证明（决定性）**：`src/driver/rbattach.c:363` / `:426` 和 `src/driver/rbthermal.c:61` / `:63` 已经在用 `STORAGE_PROPERTY_QUERY`，该类型只由 `ntddstor.h` 定义；而 `src/driver/x64/Release/obj/rbattach.obj` **已存在**（编译产物）。⇒ `<ntddstor.h>` 在当前内核构建里**解析成功**。
2. `src/driver/rb_common.h:23` 已有 `#include <ntddstor.h>`，所有驱动 TU 都经 `rb_common.h`。
3. 头路径分析：`build/paths.ps1:61` 内核 `INCLUDE` 为
   `"$sdkInc\shared;$sdkInc\ucrt;$wdkInc\km;$wdkInc\shared;$Msvc\include"`，**`$sdkInc\shared` 在首位**；我实测
   - `C:\Program Files (x86)\Windows Kits\10\Include\10.0.26100.0\shared\ntddstor.h` **存在**
   - `.nuget\...\c\Include\10.0.26100.0\km\ntddstor.h` **不存在**
   - `.nuget\...\c\Include\10.0.26100.0\shared\ntddstor.h` **不存在**

   ⇒ 「WDK 包里没有」是真的，但**不需要**：SDK 的 `shared` 目录在 INCLUDE 里且排在 WDK 之前，头由 SDK 提供。

`ntddstor.h` 全文包在 `#if WINAPI_FAMILY_PARTITION(WINAPI_PARTITION_DESKTOP | WINAPI_PARTITION_SYSTEM)`（`:21`）⇒ 内核可用。

**⇒ 无需自写结构体。** 两个方案的取舍：

| 方案 | 改动量 | 风险 | 结论 |
|---|---|---|---|
| **A：改用官方结构体**（`STORAGE_TEMPERATURE_DATA_DESCRIPTOR` / `STORAGE_TEMPERATURE_INFO`） | 删 4 行 typedef，改 3 行判据/取值 | 偏移与单位由 **SDK 保证**，不再靠我算 | **推荐** |
| B：保留自写结构，只把 `TemperatureInfo` 手工挪到偏移 24、`Temperature` 取 +2、去掉 `/10` | 改 2 行 | 偏移靠**人算**，一旦 SDK 改版或换 `pack` 就错，且下一个人看不出为什么是 24 | 备选（仅当评审拒绝引入官方结构体时） |

**我推荐 A**，理由不是「更规范」，而是：**B 的正确性依赖「我在本文件里推导的偏移」这一孤证，而 A 的正确性依赖编译器对同一个头的两次求值**。前者一旦错就没有第二条防线。

#### 1.4.4 补丁文本（方案 A）

**文件**：`src/driver/rbthermal.c`
**位置**：`:63-84`

改动前（原文）：

```c
    /* ntddstor.h 未必随 wdm 拉入；本地自包含定义（温度，0.1 摄氏度） */
    typedef struct _RB_ST_TEMP {
        ULONG Version, Size, Flags, NumberOfTemperatures, FeatureFlags;
        SHORT TemperatureInfo[1];
    } RB_ST_TEMP;
    RB_ST_TEMP *di = (RB_ST_TEMP *)outBuf;
    ULONG ret = 0;
    ...
            ret >= offsetof(RB_ST_TEMP, TemperatureInfo) + sizeof(SHORT) &&
            di->NumberOfTemperatures >= 1)
        {
            c = di->TemperatureInfo[0] / 10;     /* 0.1C -> 摄氏度 */
        }
```

改动后 —— **分两处**：

**(i) 文件作用域**（`rbthermal.c` 顶部 `#include "rb_common.h"` 之后，函数定义之前）：

```c
/* [FIX B2-P1-1] 编译期偏移断言（team-lead 硬要求）。
 * 运行时 ret >= need 只能防「读完越界」，防不住「偏移定义变了但长度还够」
 * —— 那正是 P1-1 现在的形态（长度够、偏移错、静默读 Reserved1）。所以把
 * 偏移关系钉在编译期：断言失败 = typedef 负下标 = MSVC error C2118，构建即炸。
 * 依据：ntdef.h:216-220
 *   #ifndef SORTPP_PASS
 *   #define C_ASSERT(e) typedef char __C_ASSERT__[(e)?1:-1]
 *   #else
 *   #define C_ASSERT(e) /* nothing */
 *   #endif
 * （SORTPP_PASS 是「只跑预处理器」的伪标记，本仓库任何构建都不定义
 *  ⇒ C_ASSERT 恒有效。项目内已有连写先例：rb_common.h:496-497。） */
C_ASSERT(FIELD_OFFSET(STORAGE_TEMPERATURE_INFO, Temperature) == 2);
C_ASSERT(FIELD_OFFSET(STORAGE_TEMPERATURE_DATA_DESCRIPTOR, TemperatureInfo)
         == FIELD_OFFSET(STORAGE_TEMPERATURE_DATA_DESCRIPTOR, InfoCount) + 12);
C_ASSERT(sizeof(STORAGE_TEMPERATURE_INFO) == 16);   /* 决定 need 的值 */
C_ASSERT(FIELD_OFFSET(STORAGE_TEMPERATURE_DATA_DESCRIPTOR, TemperatureInfo) == 24);
/* 上一条是「绝对值」断言，与第二条（相对断言）刻意重复：相对断言防 Reserved
 * 区长度漂移，绝对断言防 InfoCount 之前的字段整体漂移——两者覆盖面不同。 */
```

**(ii) 函数体内**（替换 `:63-84`）：

```c
    /* [FIX B2-P1-1] 改用 ntddstor.h 官方结构（rb_common.h:23 已 include；
     * 本 TU 的 STORAGE_PROPERTY_QUERY 与 rbattach.c 同源，编译通过即证明
     * 该头在内核构建里可用，无需自写）：
     *  官方 STORAGE_TEMPERATURE_DATA_DESCRIPTOR.TemperatureInfo 在偏移 24，
     *  自写结构的 TemperatureInfo 落在 20（= 官方 Reserved1[1] 的低 2 字节，
     *  规范要求恒 0，且 outBuf 已预清零）⇒ 恒读 0。
     *  官方 STORAGE_TEMPERATURE_INFO.Temperature 在描述符内偏移 26，
     *  单位是【整摄氏度】（头注释 "Signed value; in Celsius."），不是 0.1℃
     *  ⇒ 原 :84 的 /10 也是错的（68℃ 会读成 6℃，阈值永不触发）。
     *  另：0x8000 = STORAGE_TEMPERATURE_VALUE_NOT_REPORTED（未上报），
     *  必须显式判，不得依赖 RbThermalTick:102 的 c<=-100 兜底。 */
    const ULONG need =
        FIELD_OFFSET(STORAGE_TEMPERATURE_DATA_DESCRIPTOR, TemperatureInfo) +
        sizeof(STORAGE_TEMPERATURE_INFO);            /* = 24 + 16 = 40 */
    STORAGE_TEMPERATURE_DATA_DESCRIPTOR *di =
        (STORAGE_TEMPERATURE_DATA_DESCRIPTOR *)outBuf;
    ULONG ret = 0;
    ...
            ret >= need && di->InfoCount >= 1)
        {
            SHORT t = di->TemperatureInfo[0].Temperature;
            if ((USHORT)t == STORAGE_TEMPERATURE_VALUE_NOT_REPORTED) break;  /* 未上报 → 保持 c=-1000 */
            c = (LONG)t;                              /* 单位：整摄氏度 */
        }
```

配套：`:58` 的 `LONG c = -1000;` 不变（失败哨兵）；`RbThermalTick:102 if (c <= -100) return;` **不改**。

#### 1.4.4b `C_ASSERT` 在本构建里能不能用 —— 取证回答

team-lead 要的是「必须是编译期」。我把三件事都查了：

**（1）宏从哪来、有没有可能变空。**

```
$ grep -rn "define C_ASSERT" "<SDK>/Include/10.0.26100.0/shared/ntdef.h"
217:#define C_ASSERT(e) typedef char __C_ASSERT__[(e)?1:-1]
219:#define C_ASSERT(e) /* nothing */
$ sed -n '216,221p' "<SDK>/.../shared/ntdef.h"
216: #ifndef SORTPP_PASS
217: #define C_ASSERT(e) typedef char __C_ASSERT__[(e)?1:-1]
218: #else
219: #define C_ASSERT(e) /* nothing */
220: #endif
```

`SORTPP_PASS` 是「只跑预处理器」的伪标记（`cl /EP` 类工具链用），**本仓库的任何构建都不会定义它**（`build/paths.ps1` 只设 `INCLUDE`/`LIB`，`build.ps1` 不传 `/D SORTPP_PASS`）。⇒ **`C_ASSERT` 恒为负下标实现，恒为编译期**。

头注释自己写了失败形态：`An assertion failure results in error C2118: negative subscript.`

**（2）结构定义在不在作用域内。**

`rb_common.h:23` 有 `#include <ntddstor.h>`，且 `rbthermal.c:6` 有 `#include "rb_common.h"` ⇒ 断言写在 `rbthermal.c` 的 include 之后即可。

**（3）连写多条会不会因 `typedef` 重名报错。**

`ntdef.h:217` 用的是**固定名字** `__C_ASSERT__`。条件成立时每条都展开成 `typedef char __C_ASSERT__[1]` —— 按 C11 6.7/3，**同一作用域内把 typedef 重定义到同一类型是合法的**，MSVC 的 C 模式也接受。**决定性证据：项目内已有连写先例且已编译成功**：

```
$ grep -rn "C_ASSERT" src/driver/rb_common.h src/driver/rbfeat.c
src/driver/rbfeat.c:58:C_ASSERT(sizeof(RB2_CNT_SLOT) == 64);
src/driver/rb_common.h:230:C_ASSERT(sizeof(RB_IOCNT_SLOT) == 64);
src/driver/rb_common.h:496:C_ASSERT(sizeof(RB_DIAG_EVENT) == 80);
src/driver/rb_common.h:497:C_ASSERT(sizeof(RB_DIAG_CRASH_BLOB) == 1384);
```

`rb_common.h:496-497` 是**紧邻两条**，而 `rbdriver.obj` / `RAMBlockCache.sys` 都存在 ⇒ **连写可用，已实测（由既有构建产物反证）。**

**（4）`FIELD_OFFSET` 是不是常量表达式。**

`FIELD_OFFSET(type, field)` 是 `offsetof` 的 WDK 封装（`ntdef.h`），对完整类型展开为 `(size_t)&(((type*)0)->field)` ⇒ **整型常量表达式**，可用于 `C_ASSERT`。✓

**（5）三个必须写在文档里的坑（否则落码的人一定会踩）：**

| 坑 | 后果 | 规避 |
|---|---|---|
| 把 `C_ASSERT` 写在**函数体内** | C 里块作用域 typedef 合法，能编过；但项目先例全在文件作用域 ⇒ 风格不一致，且某些 `#pragma` 组合下会报 warning | **一律放文件作用域**（include 之后） |
| 断言里用 `STORAGE_*` 类型但在 `#include <ntddstor.h>` **之前** | `unknown type name` | 放 `rb_common.h` 之上 **或** 紧随其后 |
| 把 `sizeof(STORAGE_TEMPERATURE_INFO) == 16` 写成 `== 40` | 与 `need` 的 40 混淆 ⇒ 断言立即失败（好事，能当场抓住） | 区分：`sizeof(info)` = 16，`need` = 24+16 = **40** |

⇒ **结论：可以用 `C_ASSERT`，且这是唯一满足「编译期」要求的写法。team-lead 给的 `typedef char __chk[...?1:-1]` 备选方案不需要——`C_ASSERT` 本身就是它。**

#### 1.4.4c `0x8000` 到底是什么 —— 取值 / 适用字段 / 处理 / 不处理的后果

team-lead 要求「不要只写『未处理』」。这里把我从 SDK 头里读到的原文和推论都摊开。

**（1）出处原文**（`<SDK>/Include/10.0.26100.0/shared/ntddstor.h:2630-2634`，逐字）：

```c
//
// Out parameters for StorageAdapterTemperatureProperty (or StorageDeviceTemperatureProperty) & PropertyStandardQuery
// For temperature/threshold data fields, the smallest value of SHORT type - 0x8000 indicates the value is not reported.
//
#define STORAGE_TEMPERATURE_VALUE_NOT_REPORTED           0x8000
```

**（2）取值是什么。**

`SHORT`（有符号 16 位）的**最小可表示值** `−32768`，位模式 `0x8000`。也就是说它不是「某个温度」，而是**「本字段无数据」的哨兵**，借用该类型的最负值——所以它**不可能与任何真实温度冲突**（真实温度要低到 −32768 ℃ 才撞上）。

**（3）适用于哪些字段（这一条我先前没写，是关键遗漏）。**

头注释说的是 `temperature/threshold data fields`，即 `STORAGE_TEMPERATURE_INFO` 里**全部四个 `SHORT`**：

| 字段 | 描述符内偏移 | 是否适用哨兵 |
|---|---|---|
| `Temperature` | 26 | ✅（本补丁读的就是它） |
| `OverThreshold` | 28 | ✅（本补丁不读） |
| `UnderThreshold` | 30 | ✅（本补丁不读） |
| `CriticalTemperature` | 8（在描述符头上） | ✅（本补丁不读） |
| `WarningTemperature` | 10（在描述符头上） | ✅（本补丁不读） |

⇒ 本补丁只需处理 `Temperature` 一个，但**断言/注释里要写明「这是四字段通用哨兵」**，否则将来有人加 `OverThreshold` 判据时会漏。

**（4）怎么处理（三种写法，只有一种对）。**

```c
SHORT t = di->TemperatureInfo[0].Temperature;

/* ❌ 错法 1：直接比有符号常量 */
if (t == 0x8000) { ... }
/*    t 提升为 int 后是 −32768，0x8000 是 int 32768 ⇒ −32768 == 32768 ⇒ 恒假
 *    ⇒ 哨兵永远不被识别。这是 C 里最经典的符号提升陷阱。 */

/* ❌ 错法 2：用「负数」当哨兵 */
if (t < 0) { ... }
/*    −5℃ 的盘是真实存在的（工业级/低温环境），会被误判成「未上报」
 *    ⇒ 该盘温度永久读不到 ⇒ 护栏失效（比现状更坏：现状是 0℃，至少是常量）。 */

/* ✅ 对法：按无符号位模式精确比较 */
if ((USHORT)t == STORAGE_TEMPERATURE_VALUE_NOT_REPORTED) { /* 未上报 */ }
/*    位模式相等，无符号提升，不涉及符号语义。
 *    必须「精确相等」而不是「>= 0x8000」：头注释只定义了 0x8000 一个值，
 *    0x8001..0xFFFF 未定义，不得擅自归入「未上报」。 */
```

**（5）不处理的后果（分三种情形，别只写「有害」）。**

补丁里**不判**哨兵时，`t = −32768` ⇒ `c = −32768`，然后进 `RbThermalTick:102 if (c <= -100) return;`：

| 情形 | 实际后果 | 判定 |
|---|---|---|
| 现状（`RbThermalTick` 一字不改） | `−32768 <= −100` 成立 ⇒ **提前返回，状态不摆动** ⇒ 恰好和「未上报就不管」同义 | **侥幸无害**——但这是 `:102` 的**失败哨兵语义**在替 P1-1 兜底，不是设计意图 |
| 有人日后把 `:102` 改成 `c < 0` 或删掉 | `−32768` 进入 `:108` 的恢复分支（`c <= s_ResumeC(58)` 成立）⇒ 每 5 s 打一条 `thermal: prefetch resumed` ⇒ **1 条/5s 的日志环污染**，把 512 槽环冲掉（环里更早的故障记录丢失） | **有害（延迟爆发）** |
| 有人日后加低温保护（`c <= 某下限` ⇒ 限速） | `−32768` 触发低温分支 ⇒ **误限速** | **有害** |

⇒ 所以 F1（不判哨兵）的正确定性是：**「当前无害，但无害性依赖另一处代码（`:102`）的一个恰好覆盖该值的常量；删任一侧即暴露」**。这正是我把它列为「本次侥幸、下次爆炸」的依据。

**（6）还有一个必须点明的点：`Index` 字段也有讲究。**

`STORAGE_TEMPERATURE_INFO.Index` 的注释是 `Starts from 0. Index 0 may indicate a composite value.` ⇒ `TemperatureInfo[0]` 是**复合值**，可能不是某个具体传感器。对「SSD 过热就暂停预取」这个用途，复合值正是想要的（它通常取最热传感器）。**⇒ 取 `[0]` 是对的，不要改成遍历 `InfoCount` 求最大。** 这条要写进补丁注释，防止后人「优化」。

#### 1.4.4d 三行效果表 —— 「只修任意一个都不改变行为」

team-lead 指出我只写了「`/10` 是错的」，漏了更致命的一层。**这一节是他的裁决，我验算后确认成立，且比他说的更严。**

**先纠正定性**：后果**不是**「温度偏低 / 阈值偏移」，而是**护栏恒失效**：

```
c = 0  ⇒ :103  if (!t->Paused && c >= s_PauseC(68))   → 0 >= 68 恒假 ⇒ 永不进入暂停
       ⇒ :107  else if (t->Paused && c <= s_ResumeC(58)) → 0 <= 58 恒真 ⇒ 万一已 Paused，下一拍立刻解除
```

⇒ **SSD 实际 80℃ 时，护栏表现为「永不暂停」**，而不是「暂停得太晚」。这两者在运维上是完全不同的故障形态：前者是功能不存在，后者是参数没调好。

**三行效果表**（A = 修偏移 20→26；B = 去掉 `/10`）：

| 组合 | 读到什么 | `c` 的值 | `:103` 暂停判定 | `:107` 恢复判定 | 行为 |
|---|---|---|---|---|---|
| **现状（都不修）** | `Reserved1[1]` 低 2 字节 | `0 / 10 = 0` | `0 >= 68` 恒假 | `0 <= 58` 恒真 | **永不暂停** |
| **只修 A（偏移）** | 真实温度（如 40） | `40 / 10 = 4` | `4 >= 68` 恒假 | `4 <= 58` 恒真 | **永不暂停（完全不变）** |
| **只修 B（`/10`）** | `Reserved1[1]` 低 2 字节 | `0 / 1 = 0` | `0 >= 68` 恒假 | `0 <= 58` 恒真 | **永不暂停（完全不变）** |
| **同修 A + B** | 真实温度（40） | `40` | `40 >= 68` 在 68℃ 以上成立 | `40 <= 58` 在 58℃ 以下成立 | ✅ **正确** |

**两个错叠加才产生「恒 0℃」这个确定结果 ⇒ 只修任意一个都不改变行为。**

**⚠️ 而这正是本补丁最危险的地方 —— 「只修 A」会让 `c` 从 0 变成 4（或 30-45 之间的某个 1/10 值）**：

- 日志里 `c` **不再是 0**，看起来「修好了」；
- 但 `4 >= 68` 仍然恒假 ⇒ **行为一点没变**；
- 而且比现状更难发现，因为「0」这个值本身就像 bug，**「4」看起来像个（偏低的）温度读数**。

⇒ **验收判据必须是「`c` 与外部温度计的读数在 ±2℃ 内一致」，不是「`c` 不为 0」。** 我在 §1.4.6 的验证判据要从「看 `c` 是否为 0」升级成这一条。**这一处我也改了。**

（另：`0x8000` 哨兵与 `/10` 的关系见 §1.4.4c —— 现状能侥幸不报错，正是靠 `:102` 的 `c <= -100` 恰好吞掉 `−32768`。三处错误互为掩体，动任何一处都要同时看另外两处。）

#### 1.4.5 失败模式

| # | 错误改法 | 后果 | 方向 |
|---|---|---|---|
| **F1** | 改偏移 + 去 `/10`，**不判 `0x8000`** | `c = −32768` 被 `:102` 吞掉 ⇒ 侥幸无害；但一旦有人日后把 `:102` 改成 `c < 0` 或删掉，立刻变成日志风暴/误判 | **本次侥幸，下次爆炸** |
| **F2** | 只改偏移、保留 `/10` | 68℃ → 6℃，阈值**永不触发**，但数值「看着像温度」 ⇒ **比现状更难发现** | 隐蔽失效 |
| F3 | `c = (LONG)*(USHORT *)&di->TemperatureInfo[0].Temperature;`（漏符号扩展） | 负温度变 65xxx ⇒ `c >= 68` 恒成立 ⇒ **立刻误暂停预取** | 立即功能退化 |
| F4 | 判据用 `ret >= sizeof(STORAGE_TEMPERATURE_DATA_DESCRIPTOR)` 并以为它 ≠ 40 | `ANYSIZE_ARRAY` 通常为 1 ⇒ `sizeof = 24+16 = 40`，与 `need` 巧合相等；但这是**巧合**，换 SDK 就变 | 脆弱 |
| F5 | 把 `need` 取成 `FIELD_OFFSET(...TemperatureInfo) + sizeof(SHORT)`（=26） | 只够读 `Index`，读 `Temperature` 时越界 2 字节（`outBuf` 是 512 B，不会真越界，但语义错） | 语义错、无实际越界 |
| F6 | 把 `InfoCount` 误读成 `ULONG`（沿用旧代码风格） | `InfoCount` 是 `USHORT`（12..13），读 4 字节会把 `Reserved0` 一起读入；`outBuf` 预清零所以值相同 | 能工作但不可移植 |
| F7 | 用 `need = 40` 后，某设备返回 `ret ∈ [28, 39]` | 判为「未上报」→ `c` 保持 −1000 → 不暂停 ⇒ **保持现状**（不新增风险，但也不修好） | 退化到现状 |

#### 1.4.6 可达性与验证

- 门控：`rbfeat.c:526 if ((g_Rb2Flags & RB2F_THERMAL) && (n % 5 == 0)) RbThermalTick();`，`RB2F_THERMAL = 0x40` ⇒ Flags=0 时**不可达**。
- 阈值配置：`rbthermal.c:32-38`（`Rb2GetDW` 读 `Features\ThermalPauseC` / `ThermalResumeC`，校验 `30 ≤ r < p ≤ 100`）。
- **可免重启验证**：热开启 `THERMAL` 位 + `RB2_IOCTL_REFRESH` 后，`Rb2Tick` 每 5 拍调一次（1 Hz 拍 ⇒ 5 s 一次），日志里会打 `thermal: prefetch paused (SSD hot)`。若温度补丁生效，`c` 应为**盘的实际摄氏温度**（可对照 HWiNFO / `Get-StorageReliabilityCounter`），而不是 0。**该项未实测。**
- **验收判据（已按 §1.4.4d 升级，不要用旧的那条）**：
  - ❌ 旧判据「`c` 不再是 0」——**不够**。只修偏移不改单位时 `c` 会变成 4，也不为 0，但行为完全没变（§1.4.4d）。
  - ✅ 新判据：**`c` 与外部读数（`Get-StorageReliabilityCounter` / HWiNFO）在 ±2℃ 内一致**。这一条同时验证了「偏移对」和「单位对」，缺任一个都对不上。
  - ✅ 辅判据：人为把 `Features\ThermalPauseC` 设到外部读数以下（如读数 40℃、设 35℃）+ `REFRESH`，应在 5 s 内看到 `thermal: prefetch paused (SSD hot)`。**这是唯一能证明「护栏真的能暂停」的判据**——旧判据永远证明不了这一点。

---

### §1.5 P1-2 —— 回写热路径每作业两次注册表（成本量化 + 缓存设计）
