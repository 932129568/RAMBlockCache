# 305 — 内核 Batch 2 八项：可执行观测矩阵（2026-11-21）

- **基线**：`HEAD = 73503c7`（与 301 同源）。八项**均未落码**（`git status` 中 `src/core/*.c`、`src/driver/*.c` 对八项涉及的函数零改动）。
- **被测设计的权威文本**：`deliverables/301-kernel-batch2-fix-design-2026-11-21.md`（下称 301）。
- **本文档的边界**：只做只读侦察（读源码 / 读现有日志定义 / `grep` / 读构建脚本）。**本轮不改 `src/` 下任何 `.c`/`.h`，不改 `build/`，不改 `docs/handover/OPEN-ISSUES.md`，不改 301，不 `git commit`，不执行任何写注册表 / 部署 / 重启动作。**
- **现场姿态（引证，非本轮实测）**：`Features\Flags = 0`（301 §1.4.6 引 `OPEN-ISSUES.md §1 B-1`；本轮 `reg.exe` 被安全策略拦截，与 301 同一处境，**无法复验**）；Verifier **开着**（`VerifyDriverLevel=1182139` / `VerifyDrivers=RAMBlockCache.sys`，`docs/handover/OPEN-ISSUES.md:315`）；`CachePagingIo=0`；本机 8 个卷。

---

## §0 读法（先读这一节，否则后面每一个「判据」都会被误读）

### 0.1 这份矩阵**不证明任何东西已经修好**

它只回答一个问题：**假如某项落了码，我在真机上到底看到什么才算「它生效了」，看到什么不算。**

本文档里出现的每一条「判据」都是**待执行的动作**，不是**已取得的结果**。本文档不含任何实测数据、不含任何性能数字、不含任何「通过」结论。八项在本轮的全部结论只有四种取值：

| 取值 | 含义 |
|---|---|
| **有通道** | 判据可写在真机/宿主上跑，缺的只是「跑」这个动作 |
| **无通道，需先落码补日志** | 代码当前根本不输出这个量，判据写出来也是废纸（P1-1 的 `c` 就是先例） |
| **不可执行（条件不满足）** | 通道存在，但物理/配置条件这台机器给不了（如盘温 ≤ 30℃ 时 J1） |
| **未复现** | 唯一允许用于「跑了但没看到症状」的措辞 |

### 0.2 R7 口径（无证据不算验证）

1. **「没看到」≠「不存在」。** 没有触发证据 = 未验证，不是「已通过」。全文凡涉及 **0x7F / DOUBLE_FAULT** 的，措辞只允许是「**未复现**」，不允许是任何形式的「不成立 / 不会发生 / 排除」。
2. **空集不判 PASS。** 判据运行了 0 次（日志 0 条、样本 0 个、卷 0 个）一律记「不可执行」，不记通过。
3. **不可读不判 PASS。** `reg query` 返回拒绝、日志拉取失败、`stats` 打不开设备 —— 都是「不可执行」，不是「值是默认值所以没事」。
4. **弱判据不许顶替强判据。** 301 §1.4.6 已经把这条写死（J2 不许顶 J1）。本文档对每一项都标了「这个判据证明什么 / 不证明什么」，替换判据 = 把测不了伪装成测了。
5. **文档里的旧判据必须能被本文档推翻。** 301 里已经有两处判据被证伪（`c` 不输出；`thermalStops` 绝对值为 1）。本文档 §10 又登记了**第三处**（`FlushJobs` 归零不可执行），见 §2。

### 0.3 本文档对「一次 UAC」的定义

沿用 301 §4.2：**一次 UAC = 一次提权会话 + 一次驱动部署**。在同一引导内通过 `reg add` + `RB2_IOCTL_REFRESH` 热刷特性位**不算额外 UAC**。因此「能否在同一次 UAC 内完成」这一栏问的是：**这一项走完它的判据，要不要第二次提权 / 第二次重启 / 拆一次卷 / 换一台机器。**

### 0.4 八项与 301 章节的对应

| # | 本文 | 301 | 一句话 |
|---|---|---|---|
| 1 | §1 | §1.1 | P0-1 读快路径几何 off-by-one（静默脏数据 + 假 MISS） |
| 2 | §2 | §1.2 | P0-5 关停窗口 TOCTOU |
| 3 | §3 | §1.3 | P0-6 热区预热裸引用 |
| 4 | §4 | §1.4 | P1-1 温度恒 0℃ |
| 5 | §5 | §1.5 | P1-2 每作业两次注册表 |
| 6 | §6 | §1.6 | P1-3 PID 复用投毒 |
| 7 | §7 | §1.7 | P1-8 core 混入 Windows 原子 |
| 8 | §8 | §1.8 | P2-6 `rblog` 锁内变长拷贝 |

**先给结论（§9 有完整表；**但 §9.2 的清单已被 §12.6 覆盖，以 §12.6 为准**）**：按落码前的代码，8 项里有 4 项「无观测通道」、1 项「路径不可达」。**落码后（§12）其中 P1-1 的通道真的开了，P0-5 的「无通道」不仅没变、还多了一个看起来像证据的幽灵计数。** 这不是态度问题，是代码里有没有这个量。

### 0.5 ⚠️ 行号口径：本文件记录**三个**基线（2026-11-21 追加）

- **基线 A = HEAD `73503c7`（落码前）**：§1~§8 正文里的源码行号**默认指这个基线**。301 引的也是这个基线。
- **基线 B = 当前工作树（core 侧落码后）**：core 侧 4 个补丁在本文档初稿写完之后落码（作者 `impl-core`），工作树已不等于 HEAD ⇒ **§11 给出逐条重映射，且 §11 的每一条都是我对当前工作树 `grep`/读出来的**。
- **基线 C = 当前工作树 + driver 侧落码后**：`src/driver/` 下 **6 个文件**在 §11 写完之后落码（作者 `impl-driver-*`）⇒ **§12 给出逐条重映射**，并且——**这一点比行号重要得多**——**§12 同时记录了「哪几条『无观测通道』的判定已被落码改变」**（P1-1 的通道真的开了；P0-5 的新计数器是个死写）。
- **冲突规则**：凡 §11/§12 与正文的行号冲突，**以 §11/§12 为准**；§11 与 §12 之间冲突，**以 §12 为准**（它最新）。正文我保留基线 A 的行号不删，原因是「判据为什么这么写」的推导过程只对基线 A 成立；把旧行号抹掉会让下一个人无法复核推导。
- **一句话**：行号是坐标，不是事实。**判据本身（看什么量）不随行号变；能变的是「去哪一行看」。**
- **⚠️ 读 §1~§8 时必读的一条**：正文里所有「**当前无通道**」的判断，**都已经在 §12.6 过了一遍**——其中 **P1-1 的那条已经作废**（通道已落码）。**先读 §12.6 的判断表，再读正文**，否则会拿一个已经不成立的结论去做验收。


---

## §1 P0-1 读快路径几何：排他上界当包含用

**位置**：`src/core/cache_read.c:128-130`（`si=sub_index(eng,pos)` / `ei=sub_index(eng,cend)` / `if(ei<=si){…return 0;}`）。
**落码后位置（基线 B，§11 已复核）**：`si` 仍在 `:128`，`ei` 移到 **`:140`** 且已改为 `sub_index(eng,cend-1u)+1u`，防御分支移到 **`:141`**（判断体未动，注释改成「新式下恒不成立，留作契约断言」）。`cend` 的两行（`:116`/`:120`）**未漂移**。
**缺陷两个方向**（301 §1.1 / 宿主用例文件头已逐条钉死）：

- **方向 A（静默脏数据，危险方向）**：`cend` 非子块对齐时，`mask` 只覆盖到 `sub(ei-1)`，而 `memcpy` 拷到 `cend-1` ⇒ 末尾最多 `B-1` 字节取自**从未加载**的子块。`B = 4096` ⇒ 最多 4095 B；`B = 65536` ⇒ 最多 65535 B。
- **方向 B（假 MISS）**：`cend` 正落 chunk 边界时 `sub_index(chunk)=0` ⇒ `ei=0 ≤ si` ⇒ 16 子块全加载也返回 0。

### 五栏

| 栏 | 内容 |
|---|---|
| **判据** | **① 宿主（主判据）**：`test_readgeom_subalign.exe` 退出码 `0`，且 stdout 同时出现三组 `[ok]`：`[P0-1/V0-2] bs=… 16 子块全加载 → 返回 1 且 … 字节逐字节等于盘上真值`、`[P0-1/V0-1] …`、`[P0-1/V0-3] …`。<br>**可测量量 = 退出码 + 打印出的 `first_bad_off` / `leaked` 计数**（修复前 V0-2 会打印 `[FAIL] … 仍返回 0 = 假 MISS`，V0-3 打印 `leaked = B-1`）。<br>**② 在机（数据正确性方向）**：一个「先 4 KB 读、再 5 KB 读」的序列，第 2 步返回的 5120 字节**逐字节**等于盘上真值（`first_bad_off` 应为空）。<br>**③ 在机（假 MISS 方向）**：**无判据**（见右栏与「什么不算证据」）。 |
| **观测通道** | **宿主**：`tests/core/test_readgeom_subalign.c`（登记在 `build/sources.manifest.json:687-691`）。<br>⚠️ **这条通道的接线状态在本轮内变过两次，必须按「index 里是什么」判，不能按工作树判**：<br>• **工作树（磁盘）**：`"suite": "regression"` ⇒ `Build-Core` 的过滤 `$_.suite -eq 'regression'`（`build.ps1:181`）**会编它、也会跑它**，非零退出码直接 `Fail`；<br>• **暂存区（index）**：我实测时一度**仍是 `"suite": "qa"`**（`git status --short` 显示 `MM`）⇒ 那一刻若提交，编进产物的会是 `qa`，这条用例从门禁里静默消失，而所有人看磁盘都觉得「已经接好了」。**该分叉在本文档修订期间已被消解**（再查时 index 也是 `regression`，`MM → M `）。完整时序见 **D-9**。<br>⇒ **结论：通道已接线，但「查过 index」这个动作必须留在验收流程里**（§1 骨架的 **A0** 步）—— 这类偏差 `grep`/读文件**查不出来**，只有 `git status` / `git show :<path>` 能查。<br>即便如此，§1 脚本骨架里的手工 `cl` 仍保留作补充：`Build-Core` 只跑 manifest 里那一组固定参数，验收时如果要用别的几何组合（如 64 K 块 / `len=2B-1`）还得手工编。<br>**在机（方向 A）**：`tests/support/rbc_uncached_read.c` 是现成的 64 KB NO_BUFFERING 只读器，**但它的块长恰好等于 `chunk_size`，只能踩方向 B 的前半、踩不到方向 A**（见下）⇒ 方向 A **需新增一个 ~60 行 loader**（骨架给出 `ReadFile` + `FILE_FLAG_NO_BUFFERING` 的 4 KB/5 KB 两段读）。<br>**在机（方向 B）**：**无通道**。原因不是缺工具，而是缺计数器：`rb_read_try_cache` 返回 0 后驱动 `goto workerpath`，worker 里 `rb_read()` 用的是**另一套正确的 run-based 逻辑**（`cache_read.c:23-60`），命中后照常 `RbFeatOnHit`（`rbio_worker.c:493`）⇒ **`STATS2.Hits` 会把「内联假 MISS + worker 命中」记成一次 Hit**，把这个缺陷完全掩盖。 |
| **前置条件** | **无 `RB2F_*` 位**（本条与特性层无关，`rbio.c:527-535` 在任何 `Flags` 下都走）。`CachePagingIo=0` **不构成干扰**：本负载是应用直发的非分页 IRP（`IRP_PAGING_IO` 不置位），不被 `rbio.c:456` 的旁路门挡掉。<br>**单卷**即可，**不需要拆卷**，**不需要等待**（宿主 < 5 min；在机 < 1 min）。<br>读负载要求：必须 `FILE_FLAG_NO_BUFFERING`（否则被页缓存吃掉，压根不下发 IRP），且 `len ≤ 1 MB`（`rbio.c:524` 的内联快路径门；超过 1 MB 走 worker，测不到本缺陷）。 |
| **能否在同一次 UAC 内完成** | **是**（甚至不需要 UAC：宿主判据与真机无关；在机判据只读，不写注册表、不改配置）。<br>唯一「否」的子项：宿主用例当前**没有 runner**，需要一次手工 `cl` 编译（写 `tests/core/build/` 下的产物），这属于**构建动作**，不占 UAC 配额。 |
| **什么不算证据** | ① **`Hits` 计数上涨** —— worker 路径同样计 Hit（`rbio_worker.c:493`），方向 B 被掩盖；这是本项最容易被当成的假阳性。<br>② **现有 `test_spinfast` / `test_cache*` 全绿** —— `test_spinfast.c` 的长度恒为子块整数倍、起点恒子块对齐（301 §4.3 已定论），只覆盖「整 chunk 假 MISS」一格，对方向 A **零覆盖**。<br>③ **返回 1** —— 方向 A 修复前**也返回 1**，只是数据错。只看返回值会把最危险的方向判成「已通过」。<br>④ **越界字节是 `0x00` 就说安全** —— 零页运气，不是安全性。生产上同一位置是上一个使用者的残留（`cache.c` 的 `slab_get` 不清零）。判据必须逐字节比对，不许对 `0x00` 特判。<br>⑤ **ASan 干净** —— 这类读在**自己的堆分配内**、语义有界、物理不越界，Redzone 永不响。<br>⑥ **一次命中/一次不一致就下结论** —— 要求整段逐字节 + 两趟盘值翻转（V0-1/V0-3 已内建该手法），单趟会把「残留碰巧等于盘值」当成通过。<br>⑦ **`bench` 的 `secondHitRate`** —— `ctl_bench.c` 用 8 MB 块（`RB_BENCH_CHUNK_MAX`），8 MB > 1 MB ⇒ 走 worker 路径，**根本不经 `rb_read_try_cache`**。 |

### 最小可执行脚本骨架

```powershell
# ---- A. 宿主用例（【只读源码】+【写构建产物 tests/core/build/*.exe|obj】；不需要 UAC）----
# A0 【只读】先查 index 与工作树是否分叉 —— 这一步查不出「代码对不对」，但能查出
#    「交付物是不是你以为的那一份」。本文档修订期间实测出现过 build/sources.manifest.json = MM
#    （index 是 qa / 工作树是 regression，见 D-9），后来被重新 add 才消解。
git status --short build/sources.manifest.json tests/core/test_readgeom_subalign.c
# 判据：上面两条都必须是【只有一列】，即 `A ` 或 `M `（已全量 add）。
#      出现 `MM` / ` M` / `??` ⇒ 先 git add，再往下做；否则你编的是工作树、
#      别人提交的是 index，两份不是同一个东西
git show :build/sources.manifest.json | Select-String -Context 0,2 'test_readgeom_subalign'
# 判据：index 里这条的 suite 必须是 regression（不是 qa）

# A1 先跑「落码前」基线，把 FAIL 输出原样存档（没有对照物就无法排除「本来就没问题」）
$repo = 'C:\Users\陈\Desktop\RAMBlockCache-V10.4.3-build19-源码包'
$msvc = 'C:\Program1\VC\Tools\MSVC\14.44.35207'
$sdk  = 'C:\Program Files (x86)\Windows Kits\10'
$env:INCLUDE = "$msvc\include;$sdk\Include\10.0.26100.0\ucrt;$sdk\Include\10.0.26100.0\um;$sdk\Include\10.0.26100.0\shared"
$env:LIB     = "$msvc\lib\x64;$sdk\Lib\10.0.26100.0\ucrt\x64;$sdk\Lib\10.0.26100.0\um\x64"
$env:PATH    = "$msvc\bin\Hostx64\x64;$env:PATH"
Set-Location "$repo\tests\core"
cl.exe /nologo /O2 /W4 /utf-8 /I..\..\src\core /I. `
    test_readgeom_subalign.c `
    ..\..\src\core\cache.c ..\..\src\core\cache_stats.c ..\..\src\core\cache_read.c `
    ..\..\src\core\cache_write.c ..\..\src\core\cache_flush.c ..\..\src\core\cache_evict.c `
    /Fe:test_readgeom_subalign.exe /Fobuild\
.\test_readgeom_subalign.exe > "$env:TEMP\305-p01-baseline.out" 2>&1
"exit=$LASTEXITCODE" | Tee-Object -Append "$env:TEMP\305-p01-baseline.out"
# 存到 %TEMP% 而不是仓库里：本轮是纯文档轮，不往 deliverables/ 里塞运行残留
# 期望：落码前 exit != 0，且 out 里能看到 [P0-1/V0-2] [FAIL] … 假 MISS / [P0-1/V0-3] leaked=…

# ---- B. 在机方向 A（【只读】盘面 + 缓存；需要一次 attach，不需要写注册表）----
# B1 造一个 8 MB 图案文件（【写用户数据到被加速卷，不入注册表】）
#    图案必须随偏移变化（0x00 常量会让「残留 == 真值」永远成立）
# B2 第一次 4 KB 读：ReadFile(h, buf, 4096, …, NULL)  ← 只把 sub0 装进 cache
# B3 第二次 5 KB 读：ReadFile(h, buf, 5120, …, NULL)  ← 修复前 buf[4096..5119] 来自未加载子块
# B4 判定：把 buf[0..5119] 与「同一区间的不经缓存真值」逐字节比对
#    真值取法（两条任选，二者都只读）：
#      (a) 停机后直接读原始磁盘（离线）；或
#      (b) 该文件是我们自己写的 ⇒ 按偏移重算图案（推荐，无需第二次 IO 路径）
#    判据：first_bad_off 必须为「无」；且重复 100 轮不得出现一次不一致
# B5 反证（必须做）：把 B2 换成「不预热」，确认第二次读走 worker 后数据是对的
#    ⇒ 证明不一致确实来自 cache 而不是我的图案算法

# ---- C. 收尾 ----
# 只删自己造的文件；无注册表项要还原（本项不写注册表）
```

### 事实来源（已逐条核过）

```
【基线 A = HEAD 73503c7（缺陷形态）】
src/core/cache_read.c:116   rb_u64 cend=cs+eng->chunk_size;
src/core/cache_read.c:120   if(cend>end)cend=end;
src/core/cache_read.c:128   si=sub_index(eng,pos);
src/core/cache_read.c:129   ei=sub_index(eng,cend);              /* exclusive */
src/core/cache_read.c:130   if(ei<=si){ chunk_unref(eng,c); return 0; }

【基线 B = 当前工作树（落码后，§11 已复核）】
src/core/cache_read.c:116   rb_u64 cend=cs+eng->chunk_size;      ← 未漂移
src/core/cache_read.c:120   if(cend>end)cend=end;                ← 未漂移
src/core/cache_read.c:128   si=sub_index(eng,pos);               ← 未漂移
src/core/cache_read.c:140   ei=sub_index(eng,cend-1u)+1u;        ← 原 :129
src/core/cache_read.c:141   if(ei<=si){ chunk_unref(eng,c); return 0; }  ← 原 :130
src/core/cache_internal.h:275   #define RB_SUBS_FIXED 16u
src/core/cache_internal.h:540-541  sub_index = (offset & chunk_mask) >> sub_shift
src/driver/rbio.c:524-527   len <= (1u<<20) 门 + RbFeatOnRead
src/driver/rbio.c:532       rb_read_try_cache(...) != 0   ← 唯一快路径调用点
src/driver/rbio_worker.c:471  rc = rb_read(...)            ← worker 用的是另一套逻辑
src/driver/rbio_worker.c:493  if (allHit) RbFeatOnHit(...)  ← 掩盖假 MISS 的地方
tests/core/test_readgeom_subalign.c  （V0-1 / V0-2 / V0-3 三条用例）
build/sources.manifest.json  name=test_readgeom_subalign
                             ├─ 工作树 :690  suite="regression"  ⇒ Build-Core 会编会跑
                             └─ index        suite="qa"          ⇒ 提交后从门禁消失（见 D-9）
build/build.ps1:181          Build-Core 过滤 $_.suite -eq 'regression'
build/build.ps1               Build-Core 只挑 suite -eq 'regression'
```

---

## §2 P0-5 关停窗口：持锁入队不复验 `s_Stop`

**位置**：`src/driver/rbio_flush.c:92`（`if (RbWbActive(NULL))`）→ `:97`（`RbWbSubmit(...)`）之间的 TOCTOU；`src/driver/rbwback.c:52-63` 的 `RbWbSubmit` 内部**不复查** `s_Stop`（`:75` 的复查在**线程**里，不在提交端）。
**后果链**：作业在 `RbWbStop` 排空并退出之后才入队 ⇒ 滞留；`RbDerefExt` 永不与之配对 ⇒ 引用泄漏；`g_Rb.FlushJobs` 永不归零 ⇒ `rbio_flush.c:365` 的 `KeWaitForSingleObject(..., NULL)` **无限等待**（无超时参数）。

### 五栏

| 栏 | 内容 |
|---|---|
| **判据** | **运行时判据：无。** 唯一能写的运行时量是「`g_Rb.FlushJobs` 回到 0」，但它**没有用户态出口**（`RB_STATS`（`rb_proto.h:155-233`）与 `RB2_STATS2`（`rb_common2.h:30-43`）都不含该字段；它只被 `rbio_flush.c:25/:361`、`rbrebuild.c:384` 在驱动内部使用）⇒ **301 §1.2.4「验证必须看 `FlushJobs` 归零」这条判据本身不可执行**（详见 §10 差异 D-3）。<br>**可执行判据只剩静态的**：`RbWbSubmit` 入口在**取引用之前**存在 `s_Stop` 复查，且复查命中时**直接 `Fn(Ctx)` 直投 + 不取引用**（即不产生新引用、不留队列项）。核法：读 `rbwback.c:52-63` 那 12 行，确认存在该分支且位置在 `RbWbTryAddRef` **之前**。 |
| **观测通道** | **无通道 + 路径不可达。** 两层门：`RbWbActive`（`rbwback.c:46-51`）要求 `(g_Rb2Flags & RB2F_WBCOAL) && !s_Stop`；而 `flags on WBCOAL` 已被控制面**无条件封死**（`src/ctl/rbfeatctl.c:270-277`，`[P0-3] R4 红线`，打印 `[blocked] WBCOAL red line (R4)`）。⇒ 红线姿态下 `RbFlushSubmit` 永远走 `:102` 的直投分支 ⇒ **缺陷路径一次都不执行**。<br>这比「难以观测」更硬：**没有「运行」这回事**。 |
| **前置条件** | **`RB2F_WBCOAL (0x08)` —— 红线，不可用。** 另需：**≥ 2 个卷**（拆 A 卷时 B 卷仍在提交）、第一次 `RbWbStop` 期间（`RbWbStop` 之后 `s_Stop` 永久为 1，见 `rbwback.c:162` 与 `RbWbInit:116` 的复位条件）、以及**精确交错**（检查 TRUE → 抢占 → Stop 走完 → 恢复后入队）。 |
| **能否在同一次 UAC 内完成** | **否。** 卡在第一步就过不去：**必须置 `0x40` 之外的 bit3（WBCOAL），而红线禁止**。<br>即便由 team-lead 裁决破例，仍卡在第二步：TOCTOU 是**窄窗口**（301 §1.2.5 的定级），单次拆卷命中概率极低，需要**很多轮拆卷**；而第一次拆卷之后 `RbWbActive` 恒 FALSE（`s_Stop` 永久为 1）⇒ **同一引导内只有一次机会**，第二轮必须重启。⇒ 即使破例也是「一次 UAC 内不可完成」。 |
| **什么不算证据** | ① **detach 在 60 s 内返回** —— 这是本项最强的假阳性。`RbVolumeRemove` 的排空判据是**轮询** `Refs`（`rbattach.c:807`，20 ms × 3000），**不是**等 `RemoveEvent`；而且**全仓没有任何 `KeWaitForSingleObject(&ext->RemoveEvent, …)`**（只有两处 `KeInitializeEvent` 与一处 `KeSetEvent`，见 §10 差异 D-5）⇒ 「不唤醒」在这个版本里**没有等待者**，缺事件也 hang 不了。<br>② **拆卷没蓝屏 / 没 hang** —— 窗口没命中时一切正常，这是期望行为，不是证据。<br>③ **`FlushJobs` 归零** —— 无用户态通道（同上），任何声称「看到归零了」的说法都缺取数路径。<br>④ **`wbQueued` / `wbDone` 为 0** —— WBCOAL 关时它们本来就恒 0，是「路径没跑」不是「路径正确」。<br>⑤ **代码 review「看起来复验了」** —— 需确认复查在**取引用之前**、且命中分支**不调用 `Fn` 的同时还 `Rb2Free`**（301 §1.2.4 的 F1/F2/F4 三个错法都能通过肉眼 review）。<br>⑥ **宿主模型测试** —— `rbwback.c` 依赖 `KeInitializeSpinLock` / `KeReleaseSemaphore` / `PsCreateSystemThread`，**不是** core 层可移植代码，把它 POSIX 化后跑通只能证明「我的模型对」，不证明 `rbwback.c` 对。 |

### 最小可执行脚本骨架

```powershell
# ⛔ 本项【没有运行时步骤】。可执行的动作只有静态核对，下面全是【只读】。
Set-Location 'C:\Users\陈\Desktop\RAMBlockCache-V10.4.3-build19-源码包'

# S1 确认缺陷点在窗口里（只读）
Select-String -Path src\driver\rbio_flush.c -Pattern 'RbWbActive|RbWbSubmit' | Select-Object LineNumber,Line
#   期望落码前：92 = if (RbWbActive(NULL))，97 = RbWbSubmit(...)   ← 窗口就是 92..97

# S2 确认提交端没有复验（只读）
Get-Content src\driver\rbwback.c | Select-Object -Skip 51 -First 13
#   落码后这里必须出现 s_Stop 的原子读，且【在 RbWbTryAddRef 之前】

# S3 确认红线封堵仍然有效（只读，不执行）
Select-String -Path src\ctl\rbfeatctl.c -Pattern 'WBCOAL red line'
#   ⇒ 只要这条还在，本项在红线姿态下不可达这条结论就成立

# ---- 以下动作【本轮禁止执行】，仅登记，供将来红线解除后参考 ----
# [写注册表 + 需要 UAC + 违红线]  reg add ...\Features /v Flags /d 0x08 /f
# [会重启] 二次引导才能拿到第二次拆卷窗口
```

### 事实来源

```
src/driver/rbio_flush.c:92    if (RbWbActive(NULL)) {
src/driver/rbio_flush.c:97    RbWbSubmit((PVOID)..., 0, 0, RbWbDeferredFlush, wj);
src/driver/rbio_flush.c:365   KeWaitForSingleObject(&g_Rb.FlushDone, Executive, KernelMode, FALSE, NULL);  ← 无超时
src/driver/rbwback.c:46-51    RbWbActive：if (s_WbDead) return FALSE; return ((g_Rb2Flags & RB2F_WBCOAL) && !s_Stop);
src/driver/rbwback.c:52-63    RbWbSubmit 函数体（无 s_Stop 复查）
src/driver/rbwback.c:75       if (InterlockedCompareExchange(&s_Stop, 0, 0))   ← 线程内，不是提交端
src/driver/rbwback.c:162      if (InterlockedExchange(&s_Stop, 1))            ← 唯一置位点（rbwback.c）
src/driver/rbattach.c:784     { extern VOID RbWbStop(VOID); RbWbStop(); }     ← 卷拆除路径
src/ctl/rbfeatctl.c:270-277   flags on WBCOAL ⇒ [blocked]（红线）
src/ctl/rb_proto.h:155-233    RB_STATS 字段全表 —— 无 FlushJobs
src/driver/rb_common2.h:30-43 RB2_STATS2 字段全表 —— 无 FlushJobs
```

---

## §3 P0-6 热区预热：裸引用原语绕过 `RbGetExt`/`RbDerefExt`

**位置**：`src/driver/rbhot.c:85`（`InterlockedIncrement(&ext->Refs);`）、`:86`（`InterlockedDecrement`）。
**两个独立错误**：(a) 裸增不校验 `Magic` / `Removed` / `Refs<=0` ⇒ 0→1 复活 ⇒ UAF；(b) 裸减不触发 `KeSetEvent(&ext->RemoveEvent)`。

### 五栏

| 栏 | 内容 |
|---|---|
| **判据** | **① 回归判据（可执行，量是时间 + 行数）**：`RB2F_HOT` 置位后做 10 轮 attach→detach，**每轮 detach 耗时 < 5 s**，且全窗口内 `ramboostctl log` 输出中 `refs underflow` 行数 **= 0**、`zombie ext deleted` 行数 **= 0**。<br>**② 原缺陷判据（0→1 复活 / 不唤醒）**：**无正向判据**。这两条只有「没崩」「没 hang」，而这两者按 §0.2 都是「未复现」。 |
| **观测通道** | `ramboostctl.exe log`（走旧 GET_LOG 信封，48 wchar 截断）能看到 `refs underflow: RbDerefExt without matching increment`（`rbdev.c:69`）与 `zombie ext deleted`（`rbdriver.c:572`）。<br>`detach` 耗时 = 用户态命令耗时（**这是本项唯一可量化的数**，因为 60 s 排空超时会把耗时顶到 60 s+）。<br>**「Refs 是否回到 0」本身没有通道**：`Refs` 不进 `RB_STATS`、不进 `RB2_VOLSTATUS_LIST`（`rb_common2.h:53-60` 只有 `Letter/State/Reason`）。 |
| **前置条件** | **`RB2F_HOT = 0x02`**（**非红线**，可开，`rbfeatctl flags on HOT` + `refresh` 热刷即生效，`rbhot.c:84` 是唯一的门）。**单卷即可**（attach 就是 `rbattach.c:1204`/`:1588` 的调用点）。**不需要拆卷**：detach 本身就是拆除动作。**不需要等待**：10 轮约 1 min。<br>`ExcludeDirs` 无关、`ThermalPauseC` 无关。 |
| **能否在同一次 UAC 内完成** | **是。** HOT 热刷 + 10 轮 attach/detach 全部在一次提权会话内完成，不需要重启（HOT 没有独立线程，是纯标志位）。 |
| **什么不算证据** | ① **detach 成功** —— 泄漏引用也会「成功」很久之后才暴露；且排空是轮询不是事件（§2 同一条），所以 detach 不 hang **不**证明引用配对正确。<br>② **UAF 没触发** —— 0→1 复活需要 prewarm 与 IoDeleteDevice 精确交错；跑 10 轮没崩只能写「未复现」。<br>③ **`zombie ext deleted` 出现一次就判失败** —— 要按轮数对账：10 轮 attach/detach 的**正常**路径不应产生僵尸；出现 1 次即说明有引用泄漏，但**它属于哪一项泄漏无法从这一行区分**（`zombie ext deleted` 还有其它来源）。<br>④ **`RbHotCount()`/`HotZones` 数字变化** —— 那是热区指纹（`rbhot.c:32-37`），与引用原语无关。<br>⑤ **改了函数体但没改文件头注释**（301 §1.3.4 F5）—— 运行时完全看不出，只能靠 diff 复核。 |

### 最小可执行脚本骨架

```powershell
# 前置：一次提权会话（【需要 UAC】，因为要写 Features\Flags）
# 全部动作都在同一次引导内；不需要重启。

# ---- 步骤 0：基线（【只读】）----
rbfeatctl.exe stats | findstr "flags="            # 记基线，红线姿态应为 0x0
ramboostctl.exe log | findstr /C:"refs underflow" /C:"zombie ext deleted"
# 记两条的行数，后面全用差值；⚠ 日志环只有 512 条且关机末刻会丢，所以必须【先拉基线】

# ---- 步骤 1：开 HOT（【写注册表】+ REFRESH，两条都在命令内部）----
rbfeatctl.exe flags on HOT
rbfeatctl.exe refresh
rbfeatctl.exe stats | findstr "flags="            # 必须含 0x2（驱动内存值，不是注册表值）

# ---- 步骤 2：10 轮 attach / detach（【不写注册表】；每轮记耗时）----
1..10 | ForEach-Object {
    $t0 = Get-Date
    ramboostctl.exe attach D:                     # ← 卷符按现场改；失败即停
    Start-Sleep -Seconds 2
    ramboostctl.exe detach D:
    $el = ((Get-Date) - $t0).TotalSeconds
    "round $_ detect_seconds=$el" | Tee-Object -Append "$env:TEMP\305-p06-rounds.txt"
}

# ---- 步骤 3：收证（【只读】）----
ramboostctl.exe log | findstr /C:"refs underflow" /C:"zombie ext deleted"
# 判据：refs underflow 差值 = 0；zombie ext deleted 差值 = 0；每轮 detach < 5 s
# 任一轮 > 5 s ⇒ 立刻停，别再继续（说明排空被引用钉住了）

# ---- 步骤 4：还原（【写注册表】；红线 R3 要求默认姿态 Flags=0）----
rbfeatctl.exe flags off HOT
rbfeatctl.exe refresh
rbfeatctl.exe stats | findstr "flags="            # 必须逐字符等于步骤 0 的基线值
```

### 事实来源

```
src/driver/rbhot.c:81-87     RbHotPrewarm：:84 门 / :85 裸 ++ / :86 裸 --
src/driver/rbdev.c:37-53     RbGetExt：Magic + Removed + 拒 0→1
src/driver/rbdev.c:55-73     RbDerefExt：==0 时 KeSetEvent + <0 时 refs underflow 日志
src/driver/rbdriver.c:572    RbLog(0, __LINE__, 0, L"zombie ext deleted")
src/driver/rbattach.c:807    for (i = 0; i < 3000; i++)     ← 排空是轮询，60 s 上限
src/driver/rbattach.c:1204 / :1588   RbHotPrewarm 两个调用点（attach 尾部）
src/driver/rb_common2.h:53-60 RB2_VOLSTATUS_LIST：只有 Letter/State/Reason
```

---

## §4 P1-1 温度护栏读出恒 0℃

**位置**：`src/driver/rbthermal.c:65-68`（手写结构 `TemperatureInfo` 落在偏移 20）、`:84`（`/10`）、`:102`（`c<=-100` 吞掉 `0x8000` 哨兵 ⇒ `-32768`）。
**正确几何**：`STORAGE_TEMPERATURE_DATA_DESCRIPTOR` 头 24 B（`Version/Size/CriticalTemperature/WarningTemperature/InfoCount/Reserved[2]`），`STORAGE_TEMPERATURE_INFO` 内 `Index` 在 +0、`Temperature` 在 **+2** ⇒ 温度绝对偏移 **26..27**；`sizeof(STORAGE_TEMPERATURE_INFO)=16`；最小可判长度 **28**（`24+2+2`），不是 26。单位：**整摄氏度**。

### 五栏

| 栏 | 内容 |
|---|---|
| **判据** | **J1（主）**：日志出现 `thermal: prefetch paused (SSD hot) c=<n>C`，且 `|n − T_ext| ≤ 3`（`T_ext` 取外部读数：`Get-StorageReliabilityCounter` / HWiNFO，两侧尽量同时）。<br>**J3**：同一次暂停窗口内 `thermalStops` 相对基线 **+1**（**必须差值**，`Rb2CountersInit` 是空函数，`REFRESH` 不清零）。<br>**J2（弱）**：间隔 ≥ 80 s 的两条 `paused` 行，两个 `c=` 值差 ≤ 3 且都落在 `20..70`。<br>**可测量量**：日志行里的十进制整数 + `thermalStops` 计数差。 |
| **观测通道** | **当前无通道**：`c` 是 `RbThermalTick` 的局部变量（`rbthermal.c:93`），只参与 `:102/:103/:107` 三个比较，**从不进日志、计数器或 IOCTL 响应**（`:106`/`:108` 两行 `thermal:` 文本都不带 `c`）。⇒ **必须先在落码时补一条日志**（301 §1.4.4e 乙方案：`RbLog(1, __LINE__, 0, L"thermal: prefetch paused (SSD hot) c=45C")`，正文最坏 43 wchar ≤ `RB_LOG_TEXT_MAX(48)`（`rb_proto.h:323`）⇒ CLI 与 UI 两条读取路径都不截断）。<br>**`Status` 字段不可用**：`statusOf`（`diagnostics-facts.ts:72-78`）对 `0` 与 `0xFFFFFFFF` 都返回 `null` ⇒ `0℃`（当前故障值）与 `-1℃` **恰好不显示**。这是 301 选乙否决甲的唯一理由，本文档沿用。 |
| **前置条件** | **①`RB2F_THERMAL = 0x40` 三重门控**：采样 `rbfeat.c:526`、槽位注册 `rbfeat.c:1030`、消费端 `rbthermal.c:50-56` + `rbfeat.c:1036`。<br>**②必须持续「读」≥ 180 s**：单卷采样周期 = 5 s × 16 槽 = **80 s**（`rbthermal.c:21/:96` + `rbfeat.c:519/:526`），而新鲜度窗口是 **60 s**（`rbthermal.c:99`）⇒ **80 > 60，间歇访问的卷永远落在窗口外，且 `:99` 是裸 `return` 无日志**。⇒ **写负载完全无效**（`LastSeen` 唯一写入点 `RbThermalNote` 只被 `RbFeatOnRead` 调，挂在 `rbio.c:527` / `rbio_worker.c:449`）。<br>**③盘温 > 31℃**：`rbthermal.c:37` 的合法区间是 `31 ≤ PauseC ≤ 100` 且 `ResumeC ≥ 30` ⇒ 压不到读数以下就建不出 `paused` 行。<br>**④该卷已 attach 且读加速启用**（`rbio.c:435-439`）。<br>**单卷即可**，不需要拆卷。 |
| **能否在同一次 UAC 内完成** | **是（有条件）**：`flags on THERMAL` + 写阈值 + `refresh` + 持续读，全在一次提权会话内。<br>但**受物理条件约束**：加热后盘温仍 ≤ 30℃ ⇒ **J1 与 J3 记为「不可执行（条件不满足）」**，**不许以 J2 顶替**（301 §1.4.6 的 r8 裁决）。此时唯一合法结论：「J1/J3 不可执行，J2 通过但它不证明偏移与单位」。 |
| **什么不算证据** | ① **「`c` 不再是 0」** —— 只修偏移时 `c` 会变成 4，同样不是 0，行为不变。<br>② **paused 行里出现 30..60** —— 该现象**不会发生**：`[58,68)` 是死区，两个分支都不进。<br>③ **注册表里 `ThermalPauseC` 读回是我写的值** —— 驱动**不回写**注册表；`29`（下界）与 `101`（上界）都会被 `:37` **静默拒收**且零日志，`reg query` 看起来完全正常。<br>④ **`thermalStops` 绝对值 = 1** —— 计数器跨 `REFRESH` 不清零，只能用差值。<br>⑤ **`RbLog` 关机末刻** —— 只写内存环，**关机即丢**，不能作 R7 证据。<br>⑥ **`Status` 字段承载温度** —— `0` 与 `-1` 两个真实读数会被前端当 `null`。<br>⑦ **`Flags` 注册表 = `0x40`** —— 要看 **驱动内存**的 `stats` 的 `flags=`（`Rb2StatsFill` 的 `o->Flags = g_Rb2Flags`）；「注册表写了但 REFRESH 没送到」与「没写注册表」两种失败长得一模一样（都没有 paused 行）。<br>⑧ **加热到 45℃ 后看到一条 `resumed`** —— 恢复路径要求先 `Paused==1`（`:107`）。<br>⑨ **一次 `paused` 行** —— 温度在漂，至少要两条不同轮（J2）。 |

### 最小可执行脚本骨架

```bat
rem 全程一个提权会话（【需要 UAC】）。目标卷 <X:> 已 attach 且读加速启用。
rem 前置：新驱动已部署，且 §1.4.4e 乙的日志行已落码（否则本脚本第 5 步永远空）

rem ---- 0 基线（【只读】）----
rbfeatctl.exe stats
rem   记 flags=0x? 与 thermalStops=N0
ramboostctl.exe log | findstr "thermal:"
rem   记基线行数

rem ---- 1 置 THERMAL（【写注册表】+ REFRESH，命令内部完成）----
rbfeatctl.exe flags on THERMAL
rem   ⚠ 它打印的图例是旧的（:142 只列到 ETW=32）⇒ 不用它的输出判
rbfeatctl.exe stats | findstr "flags="
rem   期望含 0x40（若 PREFETCH 已开则 0x41）——这是驱动内存值

rem ---- 2 压阈值（【写注册表】）----
reg add "HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Features" /v ThermalPauseC  /t REG_DWORD /d 33 /f
reg add "HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Features" /v ThermalResumeC /t REG_DWORD /d 31 /f
rbfeatctl.exe refresh
rem   必须！RbThermalReloadCfg 挂在 Rb2ReloadFlags 尾部（rbfeat.c:506）

rem ---- 3 加热 + 持续读 ≥ 600 s（【只读】；先读外部温度确认 > 31℃）----
rem   外部读数：Get-StorageReliabilityCounter 或 HWiNFO（两者都只读）
ramboostctl.exe bench X:\big.bin -passes 12
rem   没有大文件时：先跑 deliverables\RB-write-load.ps1 造 900 MB
rem   ⚠ 必须是「读」；中途停读 ⇒ LastSeen 过期 ⇒ rbthermal.c:99 静默跳过

rem ---- 4 收证（【只读】）----
ramboostctl.exe log | findstr "thermal:"
rem   J1：出现 paused 行且 c= 与外部读数 ±3
rem   J2：第二条 paused（≥180 s 后）的 c= 与第一条差 ≤3
rbfeatctl.exe stats | findstr "thermalStops"
rem   J3：差值 ≥ 1

rem ---- 5 还原（【写注册表】；红线 R3：默认 Flags=0）----
rbfeatctl.exe flags off THERMAL
reg delete "HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Features" /v ThermalPauseC  /f
reg delete "HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Features" /v ThermalResumeC /f
rbfeatctl.exe refresh

rem ---- 6b 收尾判据（【只读】，两条都要过，缺一条判「验收流程 FAIL」而非「补丁 FAIL」）----
rbfeatctl.exe stats | findstr "flags="
rem   A：逐字符等于步骤 0 的基线值
reg query "HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Features" /v ThermalPauseC
reg query "HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Features" /v ThermalResumeC
rem   B：两条都必须 ERROR_FILE_NOT_FOUND（值不存在）；留 68/58 不算过
```

### 事实来源

```
src/driver/rbthermal.c:19-21   PAUSE 68 / RESUME 58 / SLOTS 16
src/driver/rbthermal.c:37      if (r >= 30 && p <= 100 && r < p)   ← 两个方向都静默
src/driver/rbthermal.c:65-68   自写 RB_ST_TEMP：5×ULONG + SHORT[1] ⇒ TemperatureInfo 在 20
src/driver/rbthermal.c:81      ret >= offsetof(...)+sizeof(SHORT)   ← 只要求 22，应为 28
src/driver/rbthermal.c:84      c = di->TemperatureInfo[0] / 10      ← 偏移错 + 单位错
src/driver/rbthermal.c:96      t = &s_Th[s_Cursor++ % RB_THERM_SLOTS];
src/driver/rbthermal.c:99      > 600000000LL (60 s) ⇒ 裸 return，无日志
src/driver/rbthermal.c:102     if (c <= -100) return;               ← 吞掉 0x8000 哨兵
src/driver/rbthermal.c:106/108 L"thermal: prefetch paused (SSD hot)" / "resumed"（都不带 c）
src/driver/rbfeat.c:519        t.QuadPart = -10000000LL（1 s 一拍）
src/driver/rbfeat.c:526        (n % 5 == 0) ⇒ RbThermalTick()（5 s 一次）
src/driver/rbfeat.c:1030       RbThermalNote（槽位注册，只在 RbFeatOnRead 里）
src/driver/rbfeat.c:1036       if (!RbThermalPrefBlocked(...)) RbPrefStream(...)
src/driver/rb_common2.h:28     RB2F_THERMAL 0x40
src/ui/web/src/features/diagnostics/diagnostics-facts.ts:72-78  statusOf：0 与 0xffffffff ⇒ null
src/ctl/rb_proto.h:323         RB_LOG_TEXT_MAX 48（ramboostctl log 走这条，rblog.c:116 截断）
src/ctl/rb_logq.h:36           RB_LOGQ_TEXT_MAX 96（环内）
src/ctl/rbfeatctl.c:265        THERMAL ⇒ 64（flags on/relevant 已支持，只是图例旧）
```

---

## §5 P1-2 回写热路径每作业两次注册表

**位置**：`src/driver/rbwback.c:88`（`RbPolGetFor(((PRB_DEV_EXT)w->Ext)->Letter, &pol);` —— **每作业、无缓存**）→ `rbfeat.c:159` + `:172` 两次 `Rb2GetDW` → `rbdriver.c` 的 `RbRegisterQueryValue`（`ZwOpenKey` + `ZwQueryValueKey` + `ZwClose` + 池分配）。
对照：`rbpref.c:55-69` 的 `RbPolCached` **已有 10 s 缓存**（`rbpref.c:198` 消费）。

### 五栏

| 栏 | 内容 |
|---|---|
| **判据** | **主收益（「每作业注册表操作数」下降）：不可判** —— 唯一无缓存的调用点 `rbwback.c:88` 只在 `RbWbThread` 里跑，而线程只在 WBCOAL 开时有作业 ⇒ **红线不可用**（同 §2）。<br>**可执行的替代判据（C2 跨卷串档回归）**：给三个卷配**三个不同** `ReadAheadMB`（8 / 16 / 64），**逐卷单独**跑同一读负载，读 `pref=` 增量与 `ReadaheadBytes/ReadBytes`；要求 **(a) 三卷的比值随配置档单调，(b) 任何两卷之间不出现「档位互换」**。这是「缓存键仍是 `Letter`、没串档」的可测量形态。 |
| **观测通道** | `rbfeatctl.exe stats` 的 `pref=<PrefIssued>/<PrefFillOk>`（`Rb2CntSum(4)/(5)`，写入点 `rbpref.c:131`）+ `ramboostctl.exe stats` 的 `ReadaheadBytes`（`rbctl.c:139` ← core `readahead_bytes`，填充点 `cache.c:334`）。<br>**「注册表调用次数」当前无任何计数器** ⇒ 若真要取「每作业 2 次」这个原量，只有两条路：**① Procmon / ETW 注册表 provider 抓 `\Services\RAMBlockCache\Policies` 路径的事件数**（**可行性未核验**：内核态 `Zw*` 调用是否被这两个采集器归到 `System` 进程并逐条记录，我没验证过，**不作为判据来源**）；**② 落码时加 `Rb2Count` 槽**（301 §4.3 V2 步骤 5 的建议）。<br>⚠ 即使走 ②，`WbQueued/WbDone`（槽 10/11）在 WBCOAL 关时恒 0 ⇒ **分母拿不到**。 |
| **前置条件** | **`RB2F_PREFETCH = 0x01`**（非红线，热刷生效）+ **3 个卷** + 每卷一个 `Policies\<X>\ReadAheadMB`。**回写分支（`rbwback.c:88`）需要 `RB2F_WBCOAL = 0x08` —— 红线不可用。**<br>不需要拆卷；每卷 bench ≥ 60 s。 |
| **能否在同一次 UAC 内完成** | **部分**：`rbpref` 侧（C2 串档回归）**是**，一次提权会话内可完成。<br>**回写侧（真正被修的那个调用点）：否** —— 卡在 WBCOAL 红线；即便破例，`Policies\MaxWriteIops` 要让每作业成本显形还需要把 `MaxWriteIops` 提到 `100000`（`rbfeat.c:173` 的上限），那又是一次写注册表 + 一次 REFRESH，且会让回写拥塞 —— 属于「用高风险配置换一个未核验的数字」。 |
| **什么不算证据** | ① **`pref=` 上涨** —— 只证明预取在跑，**不证明**策略取值正确（`RbPolGetFor` 读失败也会回退 16，照样预取）。<br>② **`wbQueued/wbDone` 上涨** —— WBCOAL 关时恒 0；上涨了说明有人违规开了 WBCOAL。<br>③ **bench 吞吐变了** —— VRF 开着（`VerifyDriverLevel=1182139`），**任何性能数字不得宣称**（`OPEN-ISSUES.md:315-317`）；只能做同机相对比较，且必须标 VRF 栈税。<br>④ **单卷测** —— 单卷**结构上**测不到 C2（串档只在多卷共存时暴露）。<br>⑤ **`reg query Policies\X\ReadAheadMB` 读回正确** —— 取值正确 ≠ 缓存键正确。<br>⑥ **「改动只有 ~50 行，风险低」** —— 那是代码量不是证据。 |

### 最小可执行脚本骨架

```powershell
# 一次提权会话（【需要 UAC】，要写 Features\Flags 与 Policies\<X>）
# 本脚本只能覆盖 rbpref 侧（C2 串档回归）；rbwback 侧【红线不可用】，不在脚本内

# ---- 0 基线（【只读】）----
rbfeatctl.exe stats | findstr "flags="
ramboostctl.exe stats | Select-String "readahead|hit|latency"   # 记 ReadaheadBytes

# ---- 1 开 PREFETCH（【写注册表】）----
rbfeatctl.exe flags on PREFETCH
rbfeatctl.exe refresh
rbfeatctl.exe stats | findstr "flags="        # 必须含 0x1

# ---- 2 三卷三档（【写注册表】）----
reg add "HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Policies\D" /v ReadAheadMB /t REG_DWORD /d 8  /f
reg add "HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Policies\E" /v ReadAheadMB /t REG_DWORD /d 16 /f
reg add "HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Policies\F" /v ReadAheadMB /t REG_DWORD /d 64 /f
rbfeatctl.exe refresh

# ---- 3 逐卷单独跑（【只读】盘面；一次只让一个卷有负载）----
foreach ($v in 'D','E','F') {
    rbfeatctl.exe stats | findstr "pref=" | Tee-Object -Append "$env:TEMP\305-p12-pref-$v.before.txt"
    ramboostctl.exe bench "$v`:\big.bin" -passes 3
    rbfeatctl.exe stats | findstr "pref=" | Tee-Object -Append "$env:TEMP\305-p12-pref-$v.after.txt"
}
# 判据：三卷 pref 增量 / ReadBytes 的比值随 8<16<64 单调；D 与 F 的比值不得互换
# ⚠ 这【不证明】回写路径的注册表成本下降，只证明 rbpref 侧没串档

# ---- 4 还原（【写注册表】）----
rbfeatctl.exe flags off PREFETCH
reg delete "HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Policies\D" /v ReadAheadMB /f
reg delete "HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Policies\E" /v ReadAheadMB /f
reg delete "HKLM\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Policies\F" /v ReadAheadMB /f
rbfeatctl.exe refresh
rbfeatctl.exe stats | findstr "flags="        # 必须等于基线
```

### 事实来源

```
src/driver/rbwback.c:88    RbPolGetFor(((PRB_DEV_EXT)w->Ext)->Letter, &pol);   ← 每作业、无缓存
src/driver/rbpref.c:55-69  RbPolCached：16 槽 + 100000000LL(10 s)
src/driver/rbpref.c:198    RbPolCached(ext->Letter, &pol);                     ← 已带缓存
src/driver/rbfeat.c:148-179 RbPolGetFor：:159 ReadAheadMB / :172 MaxWriteIops
src/driver/rbfeat.c:173    if (tmp > 100000)                                   ← MaxWriteIops 上限
src/driver/rbpref.c:131    Rb2Count(4, 1); Rb2Count(5, (LONG64)p->Len);
src/driver/rbfeat.c:83-84  o->PrefIssued = Rb2CntSum(4) / PrefFillOk = Rb2CntSum(5)
src/core/cache.c:334       RB_AADD64(&eng->readahead_bytes, bytes)
src/driver/rbctl.c:139     out->ReadaheadBytes = st.readahead_bytes;
```

---

## §6 P1-3 PID 复用投毒（`s_ExPid` 单键）

**位置**：`src/driver/rbfeat.c:208`（`static struct { ULONG Pid; BOOLEAN Excluded; } s_ExPid[64];`）、`:329-370`（`Rb2PidInExcludeDirs`，缓存键只有 `Pid`，无 `CreateTime`）。

### 五栏

| 栏 | 内容 |
|---|---|
| **判据** | **正判据（要造 PID 复用）**：进程 A（镜像在某排除目录下，IO 被拒）占槽后退出，新建进程 B 取得**同一 PID** 但镜像**不在**排除目录 ⇒ B 的读必须**被加速**（`admitRejects` 不该为 B 增加），且缓存里 A 的旧判定不得复用。<br>**可测量量 = `admitRejects` 的增量 + 是否为 B 记了 `RB_BYPASS_ADMIT`**。<br>**负判据（不造 PID 复用，无条件可执行）**：排除目录内进程持续读 ⇒ `admitRejects` 增量 ≈ IO 数；非排除进程读 ⇒ 增量为 0。这条只证明缓存在工作，**不证明键正确**。 |
| **观测通道** | `rbfeatctl.exe stats` 的 `admitRejects=<n>`（槽 15，`rbfeat.c:96`）。<br>**「缓存键里有没有 `CreateTime`」没有任何观测通道** —— `s_ExPid` 是文件内 `static`，不进 `RB_STATS` / `RB2_STATS2` / `RB2_VOLSTATUS_LIST`。⇒ 键的正确性**只能靠静态读代码**，不能靠真机。<br>PID 复用的制造需要用户态观测：`Get-Process` 的 `Id` + `StartTime` 双字段轮询（只读）。 |
| **前置条件** | **`Features\ExcludeDirs` 非空**（`REG_MULTI_SZ`）+ `refresh`（`rbfeat.c:504` 的 `Rb2LoadExcludeDirs` 会顺带把 `s_ExPidN` 清 0，`rbfeat.c:222`）。**单卷**即可。<br>**不需要 `RB2F_*` 位**（排除名单不经特性位，`rbfeat.c:451` 只看 `s_ExDirN`）。<br>造 PID 复用：**无确定性手段**（Windows 不保证、也不在可接受时间内回绕）。 |
| **能否在同一次 UAC 内完成** | **否。** 卡在「制造 PID 复用」这一步：单次引导内不保证发生；`spawn + exit` 循环要几千到几万次才有机会，且**即使发生也无法提前知道**（只能事后按 `Id` 撞上）。⇒ 一次 UAC 窗口内**不可执行**。<br>（`ExcludeDirs` 的配置与还原本身只需一次 UAC，但那不是本项的判据。） |
| **什么不算证据** | ① **`admitRejects` 增长** —— 只证明排除生效。<br>② **同一进程重复 IO 全被排除** —— 缓存命中本来就该这样。<br>③ **代码 review 通过** —— 静态，不是 R7 证据（但它**是**本项当前唯一能拿出来的东西，必须如实标为「静态」）。<br>④ **`s_ExPidN` 达到 64 后整表清零再重建** —— 这是既有设计（`rbfeat.c:355-360`），看到「满则清零」不代表复用被处理。<br>⑤ **`refresh` 之后旧判定消失** —— `Rb2LoadExcludeDirs` 会清表（`:222`），所以「改配置后重新判定正确」**与 PID 复用无关**，这一点极易被当成本项通过。 |

### 最小可执行脚本骨架

```powershell
# 一次提权会话（【需要 UAC】，写 Features\ExcludeDirs）
# ⚠ 本脚本只能跑到「负判据」；PID 复用那一段【当前不可执行】，脚本里只能登记

# ---- 0 基线（【只读】）----
rbfeatctl.exe stats | findstr "admitRejects"

# ---- 1 配一个排除目录（【写注册表】）----
# REG_MULTI_SZ 需要用 PowerShell 写，reg.exe 的 /d 不支持多字符串
$k = 'HKLM:\SYSTEM\CurrentControlSet\Services\RAMBlockCache\Features'
New-ItemProperty -Path $k -Name ExcludeDirs -PropertyType MultiString -Value @('D:\EXCL') -Force
rbfeatctl.exe refresh
rbfeatctl.exe excl                                      # 【只读】确认名单加载

# ---- 2 负判据（【只读】盘面）----
# 2a 把一支小 exe 放到 D:\EXCL\ 下，让它读被加速卷上的大文件 200 次
# 2b 同一支 exe 放到 D:\ 根下，做同样的 200 次读
# 3 收证（【只读】）
rbfeatctl.exe stats | findstr "admitRejects"
#   判据：2a 窗口增量 ≈ 200；2b 窗口增量 = 0
#   ⚠ 这条【不证明】PID 复用安全，只证明缓存在工作

# ---- 4（登记，不执行）：PID 复用正判据 ----
# 需要的动作：spawn/exit 循环直到 Get-Process 撞见同一个 Id（两个不同 StartTime）
# 阻塞原因：Windows PID 回收时机不可控 ⇒ 单次 UAC 窗口内不可执行 ⇒ 判「未复现」

# ---- 5 还原（【写注册表】）----
Remove-ItemProperty -Path $k -Name ExcludeDirs
rbfeatctl.exe refresh
rbfeatctl.exe stats | findstr "flags="                  # 必须等于基线
```

### 事实来源

```
src/driver/rbfeat.c:208     static struct { ULONG Pid; BOOLEAN Excluded; } s_ExPid[RB2_EXPIID_MAX];
src/driver/rbfeat.c:207     #define RB2_EXPIID_MAX 64
src/driver/rbfeat.c:222     InterlockedExchange(&s_ExPidN, 0)      ← refresh 会清表
src/driver/rbfeat.c:329-370 Rb2PidInExcludeDirs：读侧 :342 只比 Pid / 写侧 :364-366 只写 Pid
src/driver/rbfeat.c:451-452 if (s_ExDirN && Rb2PidInExcludeDirs()) Rb2Count(15, 1);
src/driver/rbfeat.c:96      o->AdmitRejects = Rb2CntSum(15)
src/driver/rbfeat.c:504     Rb2LoadExcludeDirs()（Rb2ReloadFlags 内，REFRESH 热载）
```

---

## §7 P1-8 core 层混入 Windows 专属原子操作

**位置（基线 A = HEAD `73503c7`）**：`src/core/cache_flush.c` 内 **19 处**裸 `Interlocked*`（`:218/:220/:251/:300/:345/:372/:380/:400/:402/:419/:437/:446/:456/:459/:466/:468/:473/:504/:509`）。core 其它文件亦有（见 §10 差异 D-6 的计数口径）。
**位置（基线 B = 当前工作树，§11 已复核）**：`cache_flush.c` 已 **0 处**（迁移后文件从 513 行变 511 行）；`cache_read.c` / `cache.c` / `cache_write.c` / `cache_evict.c` / `cache_stats.c` **剔除注释后全部 0 处**。
**已有的可移植层**：`cache.h:16-48` 的 `RB_A*` 三分支（`RB_KERNEL_BUILD` / `_MSC_VER` / gcc）与 `cache_internal.h:245-267` 的 `RB_FL_*` / `RC_*` / `EXCL_*` 三分支 —— **缺陷是「能用的宏没被用」**，不是「没有宏」。

### 五栏

| 栏 | 内容 |
|---|---|
| **判据** | **① 静态（唯一可执行的主判据）**：**剔除注释后**，core 下 `.c` 里 `Interlocked*` 的**代码行**为 0。<br>⚠ **必须剔除注释再数**：直接 `grep -c "Interlocked" src/core/*.c` 在落码后会返回 **3**（`cache_read.c:49`、`cache_read.c:257`、`cache.c:166` —— 三行都是**注释**），把「已迁移」误判成「还有残留」。可执行的正确写法见下方脚本第 2 步（`grep -vE ':[0-9]+: *(\*|/\*|//)'`）。<br>**可测量量 = 计数**：基线 A `cache_flush.c` = **19**；基线 B（当前工作树）**全 6 个文件剔除注释后 = 0**。<br>**② 回归判据**：`build.ps1 -Target core` 全绿（33 个 `regression` 宿主），特别是 `test_flushpar` / `test_parflush` / `test_a2flush` / `test_flush_many`（flush 语义等价）。**截至本文档修订时尚未跑**（`impl-core` 明确「没有编译，也没有跑任何测试」）⇒ **本项的回归证据为空集，按 §0.2 第 2 条不得判通过**。<br>**③ 非 MSVC 编译**：**无通道**（见右栏）。 |
| **观测通道** | **静态 grep**（可执行、可复核）。<br>**MSVC 宿主单测**（可执行）。<br>**非 MSVC 编译：无通道。** 本机 `which gcc clang cc g++` 全部为空（只有 `cl.exe`：MSVC 14.44@`C:\Program1`、14.51@VS18 BuildTools）⇒ **连一次 gcc 编译都跑不了**。而且即使装上 gcc 也不能直接把「编过」当判据：301 §A.7 已记录 gcc 分支的 **4 层失败链**，第 1 层就是 `LONG`/`PVOID`/`ULONG`/`BOOLEAN` 无来源（`cache_internal.h:49-54` 的 `#else` 分支只 `#include <unistd.h>`，全仓无 `LONG` typedef 兜底）⇒ **在修掉第 1–3 层之前，「编过」这个判据根本到不了**。 |
| **前置条件** | 无 `RB2F_*` 位；**不需要真机、不需要卷、不需要 attach、不需要等待**。 |
| **能否在同一次 UAC 内完成** | **是**（严格说：**不需要 UAC**，纯构建 + grep）。这也是八项里唯一一项**完全不占真机资源**的。 |
| **什么不算证据** | ① **MSVC 编过** —— MSVC 分支本来就能用 `Interlocked*`（`cache.h:31-39`），编译通过率对 gcc 分支**零信息**。<br>② **「语义等价」的口头断言** —— 必须逐处核对「返回值用途」（301 §1.7 把 27 处按用途分成 25 迁 `RB_A*` + 2 迁 `RB_FL_TRY`），`InterlockedCompareExchange(p,0,0)` 当**纯读**用与 `InterlockedExchange(p,1)` 当**强制置位**用，迁移目标完全不同。<br>③ **ASan 全绿** —— ASan 与编译器分支无关，对「用了哪个原子宏」零覆盖。<br>④ **grep 到 0 但宏体仍是 `Interlocked`** —— 要看 `cache.h` 的 `_MSC_VER` 分支（那里**应该**有 `Interlocked`，那是实现，不是缺陷）。<br>⑤ **`RB_ACAS32` 的 gcc 分支** —— `cache.h:46` 用的是 `__atomic_compare_exchange_n((p), &(rb_u32){(c)}, ...)`，**返回 `bool`**；而 MSVC/内核分支（`:24`/`:37`）的 `InterlockedCompareExchange` **返回旧值**。⇒ 三平台**返回值语义不一致**。core 里有**两处依赖「返回旧值」**：`cache.c:139`、`cache.c:151` 的 `(LONG)RB_ACAS32(&c->ref, RB_REF_FREED, RB_REF_DYING) == (LONG)RB_REF_DYING`（`RB_REF_DYING = 0x80000000L`）。gcc 下 `(LONG)bool` 只可能是 0/1，**恒不等于 `0x80000000`** ⇒ 该分支永假。**这两行今天在 gcc 上连编都编不过（`LONG` 无来源，301 §A.7 第 1 层）**，所以后果是「编译停在那里」而不是「跑错」；但两种说法的方向一致：**`RB_ACAS32` 自身的返值语义没落码，不能算作「已迁移」**（301 §1.7 把它单列为 P1-8a，本批显式不落码）。<br>⑥ **内存序混用（这条口径经 `impl-core` 反馈后我订正过一次，按订正后的写）**：落码后 gcc 分支的 `flush_active` 上共存三种原语 —— `RB_FL_TRY` = `__sync_val_compare_and_swap`（**full barrier**，GCC 文档明示）、`RB_ASTORE32` = `__atomic_store_n(SEQ_CST)`、以及**既有的** `RB_FL_REL` = `__sync_lock_release`（**release-only，弱于 seq_cst**，`cache_internal.h:265`）。<br>• **我原来的说法（「`__sync` 与 `__atomic` 混用有理论重排风险」）不准确，撤回**：两者都 ≥ seq_cst 要求，**不是重排风险源**；`cache_flush.c` 的 4 处释放已全部用 `RB_ASTORE32`（不是 `RB_FL_REL`）。<br>• **但登记仍然要做，且要写准**：真正弱屏障是 `RB_FL_REL`/`RC_REL`/`EXCL_REL` 的 gcc 实现，属**既有代码、不在本轮改动行上**；而 **MSVC 分支的对应释放是 `InterlockedExchange`（full barrier）** ⇒ 同一个「解锁」动作在两平台上屏障强度**不同**。<br>• ⇒ 落码结论只能是：**「gcc 分支 `flush_active` 上三种原语共存、跨平台解锁屏障强度不一致，未做一致性审计」**。**不能**写成「已审计」或「无风险」。<br>⑦ **`LONG` 残留** —— `cache_flush.c:378/:417/:465` 仍是 `(volatile LONG)` 强转读、`cache.c:135-151` 仍是 `LONG r`、`cache_read.c:262-265` 仍是 `LONG` 形参。**这三处 `(volatile LONG)` 都是「非原子 volatile 读」**（`:465` 是 `if((volatile LONG)s->flush_active)`、`:378`/`:417` 是 `while ((volatile LONG)s->zflush_cnt != 0)`），与同一字段上别处的原子写**配对不上**（正确形式应是 `RB_ALOAD32`）；它们**不含 `Interlocked` 字样**，所以既不会出现在「裸 Interlocked 计数」里，也**不应该**被当成「还有裸 `Interlocked`」。⇒ 本轮**没有**动它们，这是一条**仍未闭合**的项（不属 P1-8 的计数口径，属「同一字段访问形态不统一」），请在台账里单列，别混进 P1-8 的「已迁移」里。**（team-lead 已裁决本批不改；裁决依据、台账原文与「为什么不是缺陷」的推导见 §12.8.3。另：`(volatile long)`→`(volatile LONG)` 这三行是纯类型名替换、原子性零变化，与 26 处原语迁移要分开计数，见 §12.8.4。）** |

### 最小可执行脚本骨架

```powershell
# 全程【只读源码】+【写构建产物】；不需要 UAC，不需要真机

# ---- 1 基线 A（落码前）的原始计数，留档用（【只读】）----
# ⚠ 这一条【会数到注释行】，落码后它不会归零，不能当判据 —— 只用来记录历史基线
Set-Location 'C:\Users\陈\Desktop\RAMBlockCache-V10.4.3-build19-源码包'
foreach ($f in 'cache.c','cache_read.c','cache_write.c','cache_flush.c','cache_evict.c','cache_stats.c') {
    $n = (Select-String -Path "src\core\$f" -Pattern 'Interlocked').Count
    "raw $f = $n" | Tee-Object -Append "$env:TEMP\305-p18-baseline.txt"
}
# 期望：基线 A 时 cache_flush.c = 19；基线 B 时 cache_flush.c = 0，
#       但 cache_read.c 仍有 2、cache.c 仍有 1 ——【这三处是注释，不是残留】

# ---- 2 判据：剔除注释后的代码行计数（【只读】；必须走 git bash 的 grep）----
bash -lc "cd '$PWD' && grep -n 'Interlocked' src/core/*.c | grep -vE ':[0-9]+: *(\*|/\*|//)'"
# 判据：输出为空（= 0 处代码行）。基线 B 实测为空。
# ⚠ 这是【启发式】：它靠「行首是 * 或 /* 或 //」排除注释。
#    行尾注释（code; /* Interlocked */）不会被这条规则排除 ⇒ 若将来出现这种写法，
#    必须人工看一眼，不能因为「输出为空」就放过（§0.2 第 3 条的同类风险）

# ---- 3 回归（【写构建产物】；build.ps1 会重新编 driver/core/ctl/...，注意范围）----
.\build\build.ps1 -Target core
# 判据：RUN_FAIL=0，且 test_flushpar / test_parflush / test_a2flush / test_flush_many 均在
#       tests\core\build\rel_*.out 里存在且非空

# ---- 4 非 MSVC 编译（【当前无通道】，仅登记命令）----
# which gcc clang cc g++   ⇒ 本机全部为空 ⇒ 判「不可执行（缺工具链）」
# 即使装好，也要先修 cache_internal.h:49-54 的 LONG/PVOID/BOOLEAN 兜底（301 §A.7 第 1 层）
```

### 事实来源

```
【基线 A = HEAD 73503c7】
src/core/cache_flush.c        19 处裸 Interlocked（行号见本节首段）

【基线 B = 当前工作树（§11 已复核）】
src/core/cache_flush.c        剔除注释后 0 处（文件 513 → 511 行）
src/core/cache_read.c         剔除注释后 0 处（原始 grep 命中 2 行，均为注释：:49 / :257）
src/core/cache.c              剔除注释后 0 处（原始 grep 命中 1 行，为注释：:166）
src/core/cache_write.c / cache_evict.c / cache_stats.c   0 处（原始 grep 也 0）

src/core/cache.h:16-48        RB_A* 三分支（RB_KERNEL_BUILD / _MSC_VER / gcc）
src/core/cache.h:46           RB_ACAS32 gcc 分支返回 bool（≠ 另两分支的「旧值」）
src/core/cache.c:139 / :151   两处依赖 RB_ACAS32 的「旧值」语义
src/core/cache_internal.h:245-267  RB_FL_* / RC_* / EXCL_* 三分支
src/core/cache_internal.h:49-54    #ifdef _MSC_VER → windows.h / #else → unistd.h
build/build.ps1:153-245       Build-Core（release + asan，suite=regression）
build/sources.manifest.json   targets.core.engineSources = 6 个 core .c
```

---

## §8 P2-6 `rblog` 锁内变长拷贝

**位置**：`src/driver/rblog.c:58`（`RtlStringCchCopyW(s->Text, RB_LOGQ_TEXT_MAX, local);` 在 `KeAcquireSpinLock` 之内）。`:42-46` 的注释承诺「锁内只做固定长度的内存搬运」，而 `RtlStringCchCopyW` 是**遇 NUL 停止**的变长扫描 ⇒ 锁持有时间随文本长度变化。

### 五栏

| 栏 | 内容 |
|---|---|
| **判据** | **① 静态（唯一直接判据）**：`rblog.c:52-60` 的锁临界区内**不再出现 `RtlStringCchCopyW`**（应为定长 `RtlCopyMemory`，长度在锁外算好）。可测量量 = grep 命中数（锁内 1 → 0）。<br>**② 定量侧面（可用）**：从环里拉出的 `Text` 长度分布（最大长度 / 均值 / 全部记录中长度 ≥ 80 的比例）—— 它决定「锁内变长」的**暴露面**（最坏 95 次 wchar 扫描）。<br>**③ 时序判据（锁持有时间）：无通道。** |
| **观测通道** | **`IOCTL_RB_LOGQ = 0x809`**（`rbctl.c:1257-1270`，96 wchar 全文）；用户态消费方是 **Web 桥**（`src/ui/web/bridge/native/src/lib.rs`）→ Diagnostics 页。<br>⚠ **`ramboostctl log` 不能用来测长度分布**：它走旧 GET_LOG 信封，`RB_LOG_TEXT_MAX = 48`（`rb_proto.h:323`），`rblog.c:116` 处 `RtlStringCchCopyW(dst->Text, 48, …)` **静默截断** ⇒ 用 CLI 数出来的「最长 48」是**测具的上限**，不是日志的上限。<br>**锁持有时间无通道**：没有 spinlock 计时的计数器；零售内核上能否用 WPR/ETW 采到第三方驱动自旋锁的持有时长，**我没核验过，不作为判据**。 |
| **前置条件** | **无 `RB2F_*` 位**。要产生日志只要跑一次任意负载（`RbLog` 有 61+ 个调用点）或触发一次 attach/detach。**单卷**，不需要拆卷，不需要等待（一次拉取即可）。<br>⚠ 关机末刻的日志会丢（只写内存环）⇒ **必须在引导中途拉**。 |
| **能否在同一次 UAC 内完成** | **是**（读日志是只读动作；`0x809` 需要控制设备句柄，控制设备 SDDL 是 `D:P(A;;GA;;;SY)(A;;GA;;;BA)`（`rb_common2.h:69`）⇒ 需要管理员 ⇒ 落在同一次提权的窗口里即可，无需重启）。 |
| **什么不算证据** | ① **日志条数/内容正确** —— 那是功能正确性，与锁内拷贝无关。<br>② **「日志多了不卡」** —— VRF 开着，任何性能断言不成立。<br>③ **`ramboostctl log` 里最长 48 字符** —— 测具上限所致（见上）。<br>④ **`RbLogQueryPair` 分页仍然能取到 512 条** —— 容量契约（`RB_LOGQ_MAX`）不是本项。<br>⑤ **只改 `:58` 就收工** —— `rblog.c:116`（`RbLogSnapshot`）在**同一把锁里**又做了一次 48 wchar 的截断拷贝，301 §1.8.3 的补丁只覆盖 `:47`/`:58` ⇒ **锁内仍有第三处变长拷贝**（见 §10 差异 D-4）。<br>⑥ **「文本都不长，所以无所谓」** —— 需先用 0x809 量出分布；用 48 截断后的分布自证「不长」是循环论证。 |

### 最小可执行脚本骨架

```powershell
# 【只读】日志环；需要控制设备句柄（管理员），不需要重启

# ---- 1 落码前基线：锁内拷贝点（【只读】）----
Select-String -Path src\driver\rblog.c -Pattern 'RtlStringCchCopyW|KeAcquireSpinLock|KeReleaseSpinLock'
#   期望落码前：52 加锁 / 58 变长拷贝 / 60 放锁；另有 116 在快照路径的锁内

# ---- 2 产生日志（【只读】盘面；不改任何配置）----
ramboostctl.exe bench D:\big.bin -passes 1
#   或用 attach/detach 触发出既有日志

# ---- 3 取文本长度分布（推荐 0x809；CLI 只有 48）----
# 3a 走 Web Diagnostics 页（底层 0x809，96 wchar）导出最近的日志文本
# 3b 或用 CLI 兜底（⚠ 只能看到 <=48，分布会被截断，仅作参考）
ramboostctl.exe log > "$env:TEMP\305-p26-log.txt"
# 判据（落码后）：文本里最长一条的 wchar 数（这是锁内定长搬运的长度上界）

# ---- 4 落码后复核（【只读】）----
Select-String -Path src\driver\rblog.c -Pattern 'RtlStringCchCopyW'
#   判据：锁内（:52..:60 区间）零命中；:116 若未改则如实登记为「未覆盖」
```

### 事实来源

```
src/driver/rblog.c:40     WCHAR local[RB_LOGQ_TEXT_MAX];
src/driver/rblog.c:47     RtlStringCchCopyW(local, RB_LOGQ_TEXT_MAX, Text);   ← 锁外
src/driver/rblog.c:52     KeAcquireSpinLock(&g_LogLock, &irql);
src/driver/rblog.c:58     RtlStringCchCopyW(s->Text, RB_LOGQ_TEXT_MAX, local); ← 锁内变长
src/driver/rblog.c:60     KeReleaseSpinLock(&g_LogLock, irql);
src/driver/rblog.c:116    RtlStringCchCopyW(dst->Text, RB_LOG_TEXT_MAX, src->Text);  ← 锁内，301 未覆盖
src/ctl/rb_logq.h:34-36   RB_LOGQ_MAX 512 / RB_LOGQ_TEXT_MAX 96
src/ctl/rb_proto.h:322-323 RB_LOG_MAX 64 / RB_LOG_TEXT_MAX 48
src/driver/rbctl.c:1257-1270  IOCTL_RB_LOGQ(0x809) 分页
```

---

## §9 汇总

> **本节的判定不随落码而变**：8 项的「有无通道 / 能不能一次 UAC / 触不触红线」由**代码里有没有那个量**决定，不由补丁落没落决定。core 侧落码后的行号与计数见 §11。

### 9.1 总表（8 项 × 4 个问题）

| 项 | 能否在同一次 UAC 内完成 | 有无观测通道 | 是否被 `RB2F_*` 位挡住 | 是否触红线 |
|---|---|---|---|---|
| **P0-1** 读几何 off-by-one | **是**（宿主侧甚至不需 UAC） | **有**（宿主用例，但 `suite=qa` **无 runner**）+ 在机仅「数据正确性」一侧有（需新写 ~60 行 loader）；**假 MISS 一侧在机无通道** | 否（与特性层无关） | 否 |
| **P0-5** 关停窗口 | **否** | **无**（唯一运行时量 `FlushJobs` 无用户态出口；`RemoveEvent` 全仓无等待者） | **是**：`RB2F_WBCOAL 0x08` 才让路径可达 | **是（WBCOAL 禁开）⇒ 路径不可达** |
| **P0-6** 热区裸引用 | **是** | 有**回归**通道（detach 耗时 + `refs underflow` / `zombie ext deleted` 行数）；**原缺陷（0→1 / 不唤醒）无正向通道** | 是：`RB2F_HOT 0x02`（**非红线，可开**） | 否 |
| **P1-1** 温度恒 0℃ | **是（有条件）**：盘温 ≤ 30℃ 时 J1/J3 **不可执行** | **当前无通道**：`c` 从不输出 ⇒ **须先落码补日志**（301 §1.4.4e 乙） | 是：`RB2F_THERMAL 0x40`（**三重门控**） | 否 |
| **P1-2** 每作业两次注册表 | **部分**：`rbpref` 侧是；**回写侧否** | 主量（每作业注册表调用数）**无计数器**；替代量 `pref=`/`ReadaheadBytes` 有 | 是：`RB2F_PREFETCH 0x01`（可开）；回写侧 `0x08` | **回写侧触红线 ⇒ 主收益不可验** |
| **P1-3** PID 复用 | **否**（卡在制造 PID 复用） | `admitRejects` 有；**「缓存键含 CreateTime」无任何通道** | 否（看 `ExcludeDirs`，不经特性位） | 否 |
| **P1-8** core 混入 Windows 原子 | **是**（不需 UAC） | **静态 grep 有**（core 侧已落码：剔除注释后 0 处 —— 但**回归一次没跑**，见 §11.3）；**非 MSVC 编译无通道**（本机无 gcc/clang；且 4 层失败链第 1 层就在）；**`RB_ACAS32` 自身返值语义仍未落码**（P1-8a，`cache.h:46`） | 否 | 否 |
| **P2-6** 锁内变长拷贝 | **是** | **静态有**；**锁持有时间无通道**；全文分布须走 0x809（CLI 只有 48） | 否 | 否 |

### 9.2 「当前无观测通道 / 不可执行」清单（**这是本文档最该被人看见的结论**）

> **⛔ 本节是「落码前」的清单。driver 侧落码后，第 1、2 条的判定有变化（P1-1 的通道已开、P0-5 多了一个死写计数器）⇒ 现行版本见 §12.6。** 下面保留原文，供对照「为什么当时判无通道」。

**A. 完全没有通道（写不出任何可执行判据，只能做静态复核或等落码补码）**

1. **P0-5** —— 运行时判据为零：`FlushJobs` 无出口、`RemoveEvent` 无等待者、且路径被 WBCOAL 红线封在门外。
2. **P1-1 的 `c`** —— 代码从不输出温度；不补日志就没有判据（这是 301 已经踩过的坑，此处再次确认它**仍未接线**）。
3. **P0-1 的「假 MISS」一侧（在机）** —— `STATS2.Hits` 被 worker 路径掩盖，无法从计数器分辨内联是否命中。
4. **P1-2 的「每作业注册表调用数」** —— 没有计数器；Procmon/ETW 能否采到内核态 `Zw*` 未核验，不作为判据来源。
5. **P1-3 的「缓存键是否含 CreateTime」** —— `s_ExPid` 是文件内 static，无任何对外投影。
6. **P1-8 的非 MSVC 编译** —— 本机无 gcc/clang/cc；且 gcc 分支第 1 层（`LONG` 等类型无来源）就会编停。
7. **P2-6 的锁持有时间** —— 无 spinlock 计时计数器。

**B. 通道存在但条件给不了（记为「不可执行（条件不满足）」）**

8. **P1-1 的 J1/J3**（盘温 ≤ 30℃ 时；`31 ≤ PauseC ≤ 100` 是硬下界）。
9. **P1-1 的 J4/J5/J6**（降温到 58℃ 以下 / 找到上报 `0x8000` 的盘 / 找到返回 28..39 字节描述符的设备）。
10. **P1-3 的正判据**（PID 复用时机不可控）。

**C. 通道存在且可执行（真正的「有通道」项）**

11. **P0-1 宿主三用例**（`test_readgeom_subalign`；**已接线**：`suite="regression"` 在 index 与工作树一致 ⇒ `Build-Core` 会编会跑。⚠ 但「查 index」必须做成常规动作，见 D-9）。
12. **P0-1 在机「数据正确性」**（4 KB → 5 KB 两段读，逐字节比对）。
13. **P0-6 的回归方向**（detach 耗时 + 两条日志行数的差值）。
14. **P1-2 的 C2 串档回归**（3 卷 3 档 + `pref=` 增量）。
15. **P1-8 的静态计数 + MSVC 全量回归**。
16. **P2-6 的静态判据 + 0x809 文本长度分布**。

> **一句话**：八项里**只有 P0-1（部分）、P0-6（回归向）、P1-2（部分）、P1-8、P2-6 能在落码后拿到真机或宿主的可执行证据**；**P0-5 拿不到任何运行时证据**；**P1-1 与 P1-3 拿不到「证明修好了」的证据，只能拿到「没复现」**。

### 9.3 建议的落码后验证顺序（含理由）

```
阶段 −1（**2026-11-21 第三次追加，必须在阶段 0 之前做**；只读、无 UAC）
  └─ 比对每个待验 .c 的 mtime 与 x64/Release/*.sys 的 mtime（§12.4）
     判据：所有被验源码都必须【早于】.sys，否则先重编
     理由：现存 .sys 是 22:31:14，而 rbhot/rbwback/rblog 三项都在它之后改过
           ⇒ 不先做这一步，后面所有「真机证据」都可能测的是旧二进制（D-12）

阶段 0（无 UAC、无真机、可并行，全部先做）
  ├─ 0-a  P0-1 宿主：`test_readgeom_subalign` 的 runner **已接线**（index 与工作树都是
  │        `suite="regression"`，见 D-9）⇒ 这一步从「先给个 runner」改成
  │        「**查一次 index** 再跑」：`git status --short build/sources.manifest.json`
  │        且把【落码前 = FAIL】的输出存档（服务器上若没有旧产物，就用 §1 骨架 A 的手工 `cl`）
  │        理由：没有「落码前 = FAIL」这个对照物，「落码后 = PASS」可能只是本来就没坏
  ├─ 0-b  P1-8 静态计数基线（每文件 Interlocked 数，**剔除注释**）+ build.ps1 -Target core 全绿
  └─ 0-c  P2-6 静态判据：三处拷贝都必须是定长搬运
          （`rblog.c:67` / `:133` 的 `RtlCopyMemory`，行号见 §12.5；原文的 `:52..:60` 已过期）
        理由：三项都不接触真机、零风险，可以在别的项还在写代码时就执行完；
              而且它们的失败（编译不过 / 计数没归零）会直接否掉后面所有真机计划

阶段 1（一次 UAC 内，按「数据正确性 → 行为 → 性能 → 长耗时」排序）
  1  P0-1 在机数据正确性（4 KB → 5 KB）
     理由：唯一一项验证「数据没被污染」的判据。一旦它失败，
           后面所有读数都建立在可能错的数据上 ⇒ 它是全批次的前置门，
           而且它【不写注册表】，放在最前面不给还原留负担
  2  P0-6（HOT 热刷 + 10 轮 attach/detach）
     理由：只置一个非红线位（0x02），判据是「耗时 + 日志行数差值」，
           失败方向明确（> 5 s 立刻停）；放在 P0-1 之后因为它会反复拆卷，
           而拆卷会改变后续项的缓存/预取基线
  3  P1-2 的 C2 串档回归（PREFETCH 0x01 + 3 卷 3 档）
     理由：要改 3 个卷的 Policies 键，写注册表的面比较大；放在 P0-6 之后
           是因为 P0-6 已经把「拆卷」这个动作做完，避免与本项交织
  4  P1-3（ExcludeDirs + REFRESH，预期只能得到「负判据 + 未复现」）
     理由：预期结论就是「不可执行」，所以放在后面 —— 不让一个注定拿不到
           正证据的项占住前面的观察窗；它的配置与还原各只需一条命令
  5  P1-1（THERMAL 0x40 + 阈值 + 持续读 ≥ 600 s + 收尾还原）
     ⛔ 必须放最后（除收尾外）。三条理由：
       (a) 它是唯一需要「分钟级连续读」的项，会长时间占用卷与 CPU；
       (b) 它写了两条【原本不存在】的注册表值（ThermalPauseC/ResumeC），
           还原动作最多、最容易漏（301 §1.4.6 已把「半还原」列为最常见失败）；
       (c) 它依赖盘温被读负载加热 ⇒ 必须等前面的 bench 把它读热，反过来做
           （先做 P1-1 再跑别的读负载）会让它在冷盘状态下白等
  6  收尾还原 + 两条判据 A/B（flags 逐字符等于基线 / 两条 reg query 都 NOT_FOUND）
     理由：整个阶段 1 都在改 Flags，不复位就等于**这一轮验收本身破坏了红线**；
           判据 A/B 任一不符 ⇒ 判「验收流程 FAIL」，不是「补丁 FAIL」

  ❌ P0-5 不排进来 —— 红线未解除前无法排期（§2）
```

**可以并行的**：0-a / 0-b / 0-c 三项互不依赖，可并行；阶段 1 的 1 与 4 若机器有 2 个空闲卷，理论上可交错，但**不建议**（P1-3 会改变准入路径，污染 P0-1 的读计数）。

**必须串行的**：2 → 3 → 5（P0-6 的拆卷会重置 `s_Stop`、清空 `s_PolC`/`s_Th` 槽位；P1-1 的 `s_Th` 槽位需要 `RbThermalNote` 先注册，而注册要求读负载先经过）。

---

## §10 自查

### 10.1 文件自检

- **无 BOM**、**纯 LF**、**中文**；字节数与行数见给 team-lead 的汇报（不写进正文 —— 写下的瞬间就过期）。
- 全文**不含** R7 那三个禁用语（R7 禁用语：与「修好 / 核过 / 定论」同义的三个词），全部用「无通道 / 不可执行 / 未复现 / 待执行」表达。
- 本轮**未改动** `src/` 下任何 `.c`/`.h`、`build/`、`docs/handover/OPEN-ISSUES.md`、`deliverables/301-*.md`；未 `git commit`；未执行任何写注册表 / 部署 / 重启动作。
- 本轮唯一新文件 = 本文件。

### 10.2 我抽查了哪几条（逐条 `grep`/读源码复核，不采信转述）

抽查了 **6 条**（要求的 2~3 条已超额）：

| # | 抽查对象 | 结果 |
|---|---|---|
| 1 | `cache_read.c:129` 是否仍是 `ei=sub_index(eng,cend)` | ✅ 基线 A 一致；`:130` 是 `if(ei<=si){…return 0;}` 防御分支。**基线 B 复核（2026-11-21 追加）**：`ei` 已在 **`:140`** 且为 `sub_index(eng,cend-1u)+1u`，防御分支在 **`:141`**，`:116/:120/:128` 未漂移 —— 见 §11.1 |
| 2 | `rbthermal.c` 的 `:21/:65-68/:84/:96/:99/:102/:106/:108` 八个锚点 | ✅ 全部一致 |
| 3 | `cache_flush.c` 的裸 `Interlocked*` 计数 | ✅ 基线 A `grep -c` = **19**；**基线 B 复核（2026-11-21 追加）** = **0**，全 core 剔除注释后也是 0（原始 grep 还剩 3 行注释命中）—— 见 §11.2 |
| 4 | `rblog.c` 锁内拷贝点 | ✅ `:58`（301 已订正为 :58，team-lead 原话是 :50，301 的订正成立）；**另发现 `:116` 同病未被 301 覆盖** |
| 5 | `rbfeat.c:526/:1030/:1036` 三重门控 + `:519` 1 s 拍 | ✅ 一致 |
| 6 | `rbio_flush.c:92/:97/:365` 与 `rbwback.c` 的 `s_Stop` 全链 | ✅ 一致（`rbwback.c` 有 1 行偏移，见 D-2） |

### 10.3 行号漂移 / 与 team-lead 给的事实不一致（**以我读到的为准**）

| # | 你给的 | 我读到的 | 影响 |
|---|---|---|---|
| **D-1** | `rbwback.c:52-72` 的 `RbWbSubmit` 内部 | **`:52-63`** 是 `RbWbSubmit` 函数体；`:75` 是**线程内**的 `InterlockedCompareExchange(&s_Stop,0,0)`；`:88` 是 `RbPolGetFor` | **语义影响**：`s_Stop` 的复查在线程端、不在提交端 —— 这正是缺陷本身。写 `52-72` 会让读者以为「提交端跨到 72」，从而误认为复查已在附近 |
| **D-2** | `rbwback.c:163` `if (InterlockedExchange(&s_Stop,1)) { if (!s_Thread) return; }` | `InterlockedExchange` 在 **`:162`**，`:163` 是 `if (!s_Thread) return;` | 1 行漂移，无实质影响 |
| **D-3** | （301 §1.2.4 F3）「验证必须看 `FlushJobs` 归零」 | `FlushJobs` **不在** `RB_STATS`（`rb_proto.h:155-233`）也**不在** `RB2_STATS2`（`rb_common2.h:30-43`） | **这是第二例「判据写出来却无法执行」**，与 P1-1 的 `c` 同型。请在 301 里把它改成「静态复核」或「先加计数槽」 |
| **D-4** | （301 §1.8.3）P2-6 补丁位置 `:47`/`:58` | 锁内还有第三处：**`rblog.c:116`**（`RbLogSnapshot` 内的 48 wchar 截断拷贝，同一把 `g_LogLock`） | 只改 `:47`/`:58` ⇒ 锁内仍留一处变长拷贝 |
| **D-5** | （301 §1.3.2 (b)）「不唤醒 `RemoveEvent` ⇒ `RbVolumeRemove` 的排空等待收不到信号 ⇒ 超时转僵尸」 | **全仓无 `KeWaitForSingleObject(&ext->RemoveEvent, …)`**：`RemoveEvent` 只有 2 处 `KeInitializeEvent`（`rbattach.c:1483` / `rbmsg.c:466`）+ 1 处 `KeSetEvent`（`rbdev.c:63`）。排空判据是**轮询** `Refs`（`rbattach.c:807`） | **语义影响**：P0-6 的 (b) 在当前版本里**没有可观测后果**（没有等待者）。⇒ 该子项**不能**作为「真机上怎么看见」的判据，只能作为「与 `RbDerefExt` 契约不一致」的静态问题。`rbdev.c:59-60` 的注释（「`RbVolumeRemove` 的排空循环 / `RbUnload` 的僵尸等待」）与代码不符 |
| **D-6** | （301 §A.5）`grep -rn "Interlocked" src/core/*.c` 共 29 行、剔除注释后 26 行 | **基线 B 已重算**：原始 `grep -c` 逐文件 = cache.c **1** / cache_read.c **2** / cache_flush.c **0** / cache_write.c **0** / cache_evict.c **0** / cache_stats.c **0**（合计 **3**）；**剔除注释后全部 0**。那 3 行是注释：`cache.c:166`、`cache_read.c:49`、`cache_read.c:257` | 这条正式回答了 301 §A.5 的口径问题：**「29 / 26」这类数字只能作历史，落码后直接 grep 会得到 3，且它不是残留。**判据必须写成「剔除注释后 = 0」，并在脚本里给出排除注释的具体命令（§7 骨架第 2 步） |
| **D-7** | `diagnostics-facts.ts:72-79` | `statusOf` 函数体在 **`:72-78`**（`:74` 是两个 `null` 分支） | 无实质影响（301 引的是 72-79，含闭括号） |
| **D-8** | `test_readgeom_subalign` 可作为 P0-1 的宿主判据 | **本条在本轮内已被改掉一半，我如实记录演进**：写作时它是 `suite="qa"`（**没有任何构建路径会编它**）；修订时**工作树已改为 `regression`**（`sources.manifest.json:690`）⇒ `Build-Core` 会编会跑 | **当前状态**：通道**已接线**（磁盘上）。但 `suite` 这个值在 index 里仍是 `qa` ⇒ 见 **D-9**。手工 `cl` 从「唯一途径」降级为「补充途径」（`Build-Core` 只跑 manifest 固定的那组参数） |
| **D-9** | （impl-core 报「`test_readgeom_subalign` 现在是 `regression`，统一编译会编到它」—— 这句话**当时只对工作树成立**） | **时序（三个时刻，我都留了原始输出）**：<br>**T1**（我复核重映射时）：`git status --short` = **`MM build/sources.manifest.json`**；`git show :…` 的 index 版本 = `"suite": "qa"`，工作树 = `"suite": "regression"`。<br>**T2**（我在 305 里登记 D-9 之后）：再查，`MM → M `，**index 也变成 `"suite": "regression"`** ⇒ 分叉被消解（应为期间有人补了 `git add`）。<br>**T3**（定稿复核）：index = 工作树 = `regression`，`tests/core/test_readgeom_subalign.c` 为 `A `（新增已暂存）。 | **结论分两层，都要留着**：<br>① **当前无分叉**：生效状态下 `Build-Core` 会编会跑这条用例，P0-1 的宿主判据**确实接线了**（我此前「没 runner」的说法作废，已就地改掉）。<br>② **但流程规则要留**：`MM` 这个状态在 T1 真实存在过，而它**用 grep / 读文件查不出来**（磁盘内容当时就是对的），只有 `git status --short` + `git show :<path>` 能查。⇒ 「提交/验收前查 index」固定成 §1 骨架的 **A0** 步。**这不是针对 impl-core 的失误，是一类会重复发生的偏差**（工作树被反复编辑 + 分批 add 的协作方式下必然出现） |
| **D-10** | 「`cache_flush.c` 净 −2 ⇒ **`:458` 之后整体 −2**」（**我初稿的说法**；`impl-core` 两版订正分别是「≥458 整体 −2」与「458~465 −1 / ≥466 −2」） | **真实位移有 4 段，不是我或他的两段**：该文件 20 个 hunk 里有 **2 个是「多行合并成一行」**（`-456,2 +456`、`-459,2 +458`）⇒ **≤456 → 0 / 457 无映射 / 458 → −1 / 459~460 无映射 / ≥461 → −2**。内容锚点实测：旧 `455`→新 `455`（0）、旧 `458`→新 `457`（−1）、旧 `461`→新 `459`（−2）、旧 `467`→新 `465`（−2） | **这是本文档第三次被「整段平移」直觉带偏**（前两次是 D-1、D-8）。影响是具体的：旧 `462` 的实际落点是新 **`460`**，按「−2」会算成新 `460`——**碰巧对**；但旧 `459`/`460` 按「−2」会算成新 `457`/`458`，**前者错一行、后者要靠「合并」才对**。⇒ §11.2 已改为 **4 段表 + 一条自校命令**，并把「凡在 `458`–`465` 区间引用行号必须逐条查表」写成硬约束 |
| **D-11** | （`rbwback.c:82` 落码注释自称）`[P0-5c] WbStopRejected：观测槽 6` | **槽 6 没有任何用户态出口**：`Rb2StatsFill`（`rbfeat.c:76-99`）只映射 `0,1,2,3,4,5,7,8,9,10,11,12,14,15`；`RB_STATS2`（`rb_common2.h:30-43`）无对应字段；`rbfeatctl.c:45-48` 的副本也没有；全仓只有 `RB2_IOCTL_STATS` 一条计数器出口 | **这条计数是「只写不读」的幽灵计数器，不构成观测通道** ⇒ P0-5 的「运行时判据为零」**一条都没变**。更严重的是它与 **301 r10 的裁决冲突**（`301…:876-890` 明确撤销 P0-5c，并把「槽 6/13 无 ABI 出口」写成撤销理由之二，原话是「判据写出来却无法执行，比没有判据更坏」）⇒ 详见 **§12.3**，三个处置待 team-lead 拍板 |
| **D-12** | （隐含假设）「driver 侧 6 个补丁都已落码 = 都能验」 | **时间戳实测**：`RAMBlockCache.sys` mtime 为 `22:31:14`，而 `rbhot.c`=`23:00:06`、`rbwback.c`=`23:09:26`、`rblog.c`=`23:10:16` **都晚于它** ⇒ **P0-5/P0-6/P2-6 的驱动侧改动不在任何产物里，且这三项从未编译过** | **最贵的坑**：任何人都可能拿 22:31 的 `.sys` 装上，跑完就写「P0-5/P0-6/P2-6 已验收」——这是伪证据且事后极难发现。⇒ 验收前置动作已写进 **§12.4**（比对 mtime，只读不需 UAC） |

### 10.4 我写不出观测通道的项（自报）

**完全写不出（只能静态复核 / 只能写「未复现」）**：

1. **P0-5** —— 运行时判据为零，且路径被红线封死。
2. **P0-1 的「假 MISS」在机一侧** —— `Hits` 被 worker 掩盖。
3. **P1-2 的「每作业注册表调用数」** —— 无计数器。
4. **P1-3 的「缓存键是否正确」** —— `s_ExPid` 无任何对外投影。
5. **P1-8 的「非 MSVC 编译」** —— 无工具链 + gcc 分支 4 层失败链。
6. **P2-6 的「锁持有时间」** —— 无计时计数器。

**部分写不出（有通道但只证明弱命题）**：

7. **P0-6 的原缺陷（0→1 复活 / 不唤醒）** —— 只有回归向判据。
8. **P1-1 的 J1/J3（盘温 ≤ 30℃ 时）** —— 条件不可满足。
9. **P1-1 的 J4/J5/J6** —— 取决于硬件，本机未观测到。

---

## §11 落码后行号重映射（基线 B，2026-11-21 追加）

> **来源**：`impl-core` 通报「core 侧 4 个补丁已落码（待 team-lead 统一编译）」。本节是**我对着当前工作树逐条 `grep` 复核的结果**，不是转述。
> **本节只解决「去哪一行看」，不产生任何观测结论。** 八项的通道/前置/红线判定**一条都没变**（§9 仍然有效）。

### 11.1 `src/core/cache_read.c`（文件 254 → 265 行，净 **+11**）

**插入点精确位置**：+11 行插在「基线 A 的 `:128`」与「基线 A 的 `:129`」之间。⇒ **基线 A 的 `:129` 及之后的行整体 +11**。
⚠ `impl-core` 通报写的是「第 **137** 行及之后整体 +11」，**这个边界不准**：`:137` 在基线 A 里只是 `ei` 后面的注释块中部；真正的位移边界是 `:129`。他们表格里给的两条具体映射（`:129→:140`、`:147→:158`）**是对的**。

**Hunk 证据**（`git diff --cached -U0 src/core/cache_read.c | grep '^@@'`，共 5 个）：

```
@@ -50 +50 @@ ...                    ← 1:1，位移 0
@@ -129,2 +129,13 @@ ...             ← 2 → 13，+11 就是从这里产生的
@@ -147 +158 @@ ...                  ← 1:1 但已被 +11 推走（147+11=158）
@@ -252 +263 @@ ...                  ← 1:1（252+11=263）
@@ -254 +265 @@ ...                  ← 1:1（254+11=265）
```

⇒ 与 §11.2 不同，本文件**只有一个非 1:1 的 hunk**，所以「`:129` 之后统一 +11」这句话成立；旧 `:129`/`:130` 两行被新 `:129`~`:141` 这 13 行**替换**（其中 11 行是新增），内容上旧 `:129→`新 `:140`、旧 `:130→`新 `:141`，位移同为 +11。

| 内容 | 基线 A（HEAD `73503c7`） | 基线 B（当前工作树） | 我核到的原文 |
|---|---|---|---|
| `rb_read` 里的命中计数 | `:50` | **`:50`（未漂移）** | `RB_AADD32(&c->hits, 1);` |
| `cend=cs+chunk_size` | `:116` | **`:116`（未漂移）** | 原文未变 |
| `if(cend>end)cend=end;` | `:120` | **`:120`（未漂移）** | 原文未变 |
| `si=sub_index(eng,pos);` | `:128` | **`:128`（未漂移）** | 原文未变 |
| **P0-1 的 `ei`** | `:129` `sub_index(eng,cend)` | **`:140`** | `ei=sub_index(eng,cend-1u)+1u;` |
| **P0-1 的防御分支** | `:130` | **`:141`** | `if(ei<=si){ chunk_unref(eng,c); return 0; }` + 注释改为「新式下恒不成立；留作契约断言」 |
| 快路径命中计数 | `:147` | **`:158`** | `RB_AADD32(&c->hits, 1);` |
| `view_mutating` 读 | `:252` | **`:263`** | `{ return s ? (LONG)RB_ALOAD32(&s->view_mutating) : 0; }` |
| `view_mutating` 写 | `:254` | **`:265`** | `{ if (s) RB_ASTORE32(&s->view_mutating, v ? 1 : 0); }` |

**⇒ 对 §1 的影响**：§1「事实来源」已同时列出两个基线；§1 的**判据一条都不用改**（判据看的是 `test_readgeom_subalign` 的退出码与打印、以及在机 4 KB→5 KB 的逐字节比对，与行号无关）。

### 11.2 `src/core/cache_flush.c`（文件 513 → 511 行，净 **−2**）

**这条不能用「`:458` 之后整体 −2」这种单段描述。** 原因：本文件的 20 个 hunk 里有 **2 个是「多行合并成一行」**（`-456,2 +456` 与 `-459,2 +458`），每次合并都会把位移切一段。

**正确分段（我从 hunk 头逐段推出，再用内容锚点逐条反验）**：

| 旧行号区间（基线 A） | 基线 B | 说明 |
|---|---|---|
| **≤ 456** | 原样，位移 **0** | 旧 `:456` 是「合并对」的首行，自身位置不变 |
| **457** | **无独立映射** | 旧 `456`–`457` 是一次 `InterlockedCompareExchange(` 跨两行书写，落码后合成新 `:456` 一行 |
| **458** | **`:457`（−1）** | `int rb_stream_flush_exec_seq(rb_stream *s)` |
| **459 ~ 460** | **无独立映射** | 第二次 `2 → 1` 合并，两行并成新 `:458`（`return s ? (int)RB_ALOAD32(&s->flush_exec_seq) : 0; }`） |
| **≥ 461** | **−2** | 从这里起位移稳定为 −2 |

**自校点位（一条命令同时看到 0 / −1 / −2 三种位移，任何人可复核）**：

```bash
git show HEAD:src/core/cache_flush.c | grep -n 'rb_stream_flush_fail_seq\|rb_stream_flush_exec_seq\|size_t rb_stream_flush_zoned\|(volatile long)s->flush_active'
grep -n 'rb_stream_flush_fail_seq\|rb_stream_flush_exec_seq\|size_t rb_stream_flush_zoned\|(volatile LONG)s->flush_active' src/core/cache_flush.c
# 本次实测：旧 455/458/461/467 → 新 455/457/459/465
#           ⇒ 位移依次 0 / −1 / −2 / −2，与上表三档一致
```

**具体数据点（我逐行读过原文，都已是 `RB_A*`；位移列按上表核对过）**：

| 内容 | 基线 A | 基线 B | 位移 | 我核到的原文 |
|---|---|---|---|---|
| `fail_seq` 取值 | `:456`+`:457` | **`:456`** | 合并 2→1 | `{ return s ? (int)RB_ALOAD32(&s->flush_fail_seq) : 0; }` |
| `exec_seq` 签名行 | `:458` | **`:457`** | **−1** | `int rb_stream_flush_exec_seq(rb_stream *s)` |
| `exec_seq` 取值 | `:459`+`:460` | **`:458`** | 合并 2→1 | `{ return s ? (int)RB_ALOAD32(&s->flush_exec_seq) : 0; }` |
| `zflush_cnt` 自增 | `:466` | **`:464`** | −2 | `RB_AADD32(&s->zflush_cnt, 1);` |
| `(volatile LONG)s->flush_active` 只读判断 | `:467` | **`:465`** | −2 | `if((volatile LONG)s->flush_active){`（**仍是强转非原子读**，见 §7 ⑦） |
| `zflush_cnt` 自减 | `:468` | **`:466`** | −2 | `RB_AADD32(&s->zflush_cnt, -1);` |
| `zflush_cnt` 自减（fail 路径） | `:473` | **`:471`** | −2 | `RB_AADD32(&s->zflush_cnt, -1);` |
| 排空快照抓引用 | `:504` | **`:502`** | −2 | `snap[n]=s; RB_AADD32(&s->io_users, 1); n++;` |
| 排空快照放引用 | `:509` | **`:507`** | −2 | `RB_AADD32(&snap[i]->io_users, -1);` |

**这张表订正过两次，两次都是我先前信了别人的单段描述**（记在这里是因为它正是 §0.1「行号是坐标不是事实」的实例）：

1. 我初稿写「`:458` 及之后整体 −2」—— **对旧 `:458` 是错的**，它是 −1 档（`+11/−2` 那类「整段平移」直觉在遇到「多行合并成一行」时会失效）。
2. `impl-core` 首次订正为「≥458 整体 −2」，随后自己改口成「458~465 **−1** / ≥466 **−2**」—— **方向对了，区间仍不准**：−1 档**只有旧 `:458` 一行**，−2 档**从旧 `:461` 开始**、不是 `:466`。误差来源可定位：他手上只有 `459→458`、`466→464` 两个取样点，中间漏掉了 `old 459+460 → new 458` 这第二次 `2→1` 合并，于是把 −1 档一路拉长到 `:465`。
3. 结论不变：**凡在 `458`–`465` 这个区间引用行号，必须逐条查上表，不能按「−1」或「−2」一刀切。**

**⇒ 对 §7 的影响（重要，这是本文档自己的一处可执行性缺陷，已就地修掉）**：§7 原来的判据①写「`grep -c "Interlocked" src/core/*.c` 每个文件都为 0」。**落码后这条命令会返回 3**（`cache.c:166`、`cache_read.c:49`、`cache_read.c:257` —— 三行**都是注释**）⇒ 一个正确的补丁会被这条判据判成「没改完」。§7 已改为「**剔除注释后 = 0**」并给出具体命令（`grep -vE ':[0-9]+: *(\*|/\*|//)'`），这也正式回答了 §10.3 的 D-6。

### 11.2b 另两个 core 文件：**位移 0**（可按原行号直接引用）

| 文件 | 基线 A 行数 | 基线 B 行数 | hunk 数 | 非 1:1 的 hunk | 结论 |
|---|---|---|---|---|---|
| `src/core/cache.c` | 634 | 634 | 3 | 无 | **全文件无位移** |
| `src/core/cache_internal.h` | 732 | 732 | 3 | 无 | **全文件无位移** |

⇒ 因此 §11.3 第 1 条引用的 `cache.c:139` / `:151`、第 4 条引用的 `cache_internal.h:361`–`:363` / `:372`，**在两个基线里是同一行号，不需要换算**。我已逐行复核：`cache.c:139`/`:151` 都是 `(LONG)RB_ACAS32(&c->ref,RB_REF_FREED,RB_REF_DYING)==(LONG)RB_REF_DYING`（依赖旧值语义）；`cache_internal.h:361`=`flush_active`、`:362`=`zflush_cnt`、`:363`=`reclaim_active`、`:372`=`excl_busy`，四个字段现在都是 `volatile LONG`。

### 11.3 落码后的残余（我核出来的，供 team-lead 与 impl-core 分派）

1. **P1-8a（`RB_ACAS32` 自身返值语义）没有落码**：`cache.h:46` 的 gcc 分支仍返回 `bool`，而 `:24`/`:37` 返回旧值；`cache.c:139`/`:151` 两处依赖旧值（与 `RB_REF_DYING = 0x80000000L` 比较）。**这是本批「已知且显式排除」项**（301 的 r9 C-6：`P1-8e` 的前置只含 `P1-8d`、不含 `P1-AP-1`，把两件事绑一起会无谓阻塞），**不是「顺手漏了」**。今天不可观测（本机无 gcc），但**不能因为「静态计数归零」就认为 P1-8 整项收口** —— 301 §1.7 把 `RB_ACAS32` 单列为 P1-8a，正是这个原因。✅ 该条口径已与 `impl-core` 对齐。
2. **P1-8 的回归证据当前是空集**：`impl-core` 明确「没有编译，也没有跑任何测试」。⇒ 按 §0.2 第 2 条，`build.ps1 -Target core` 全绿这条判据**一次都没执行**，状态是「不可执行（尚未跑）」，**不是「通过」**。
3. **P0-1 的宿主判据：通道已接线，接线状态在本轮内变过两次**（本条已按 `impl-core` 反馈订正，并记录我自己的观测时序）。`test_readgeom_subalign` 的**工作树**是 `suite="regression"`；**index 在 T1 时刻仍是 `qa`（`git status` = `MM`）、T2 起也已变成 `regression`** ⇒ **当前生效状态是「会编会跑」**，P0-1 的宿主判据确实进了 `Build-Core` 门禁。我此前「没 runner、要设计降级方案」的说法**作废**（已在 §1 与 §9.2 就地改掉）。但**「查 index」这个动作保留为验收流程的 A0 步**——理由见 D-9：`MM` 那种偏差用 grep/读文件查不出来。
4. **P1-8d 的 `long → LONG` 方向问题（本轮新核出来的，需 team-lead 裁决）**：`cache_internal.h:361-363`/`:372` 把 `flush_active`/`zflush_cnt`/`reclaim_active`/`excl_busy` 四个字段从 **`volatile long`** 改成了 **`volatile LONG`**。⇒ **在「core 去 Windows 专属」这个方向上，它把 4 处标准 C 类型换成了 Windows 专用类型**，而 gcc 分支（`cache_internal.h:52-54` 只 `#include <unistd.h>`，全仓无 `LONG` typedef，301 §A.7 第 1 层）**恰恰没有 `LONG`**。
   - 事实：**gcc 分支在落码前后都编不过**，所以「改成 `LONG` 会不会弄坏 gcc」这个问题**没有新后果**，但也**不能宣称「gcc 分支现在能编了」**（`grep` 结果：core 的 `.c` 里仍有 **18 行**引用 `LONG`/`ULONG*`：`cache.c` 7、`cache_evict.c` 5、`cache_flush.c` 3、`cache_read.c` 3，其中 `cache_flush.c:378/:417/:465` 是 `(volatile LONG)` 强转读）。
   - 若 P1-8d 的目的只是「让宿主 `_MSC_VER` 分支的类型对齐」，那么方向是对的（宿主分支有 `windows.h`）；**若目的是「朝 gcc 可编推进」，则方向是反的**。⇒ 请 team-lead 明确 P1-8d 的目标，否则下一轮会有人以为「P1-8d 落码 = gcc 分支前进了一步」。

### 11.4 我对 P0-1 补丁做的算术复核（**静态推导，不是运行结果**）

既然 `:140` 已经变成 `ei=sub_index(eng,cend-1u)+1u`，我把 §1 判据所依赖的几何重算了一遍（纸面，不调编译器）：

| 检查 | 推导 | 结论 |
|---|---|---|
| `cend-1` 是否可能下溢 | 循环守卫 `pos<end`，且 `cend=min(cs+chunk_size,end)` ⇒ `cend ≥ pos+1 ≥ 1` | **不下溢** |
| `ei` 的上界 | `cend ≤ cs+chunk_size` ⇒ `cend-1 ∈ [cs, cs+chunk_size)` ⇒ `(cend-1)&chunk_mask ∈ [0, chunk_size-1]` ⇒ `sub_index ∈ [0,15]` ⇒ `ei ∈ [1,16]` | **≤ 16，不越界** |
| `mask` 的移位是否安全 | `ei-si ≤ 16-si`；`si=0` 时 `(1u<<16)-1 = 0xFFFF`（`1u` 是 32 位，不溢出），`si>0` 时 `ei-si ≤ 15` | **安全** |
| `:141` 防御分支 | `ei ≥ si+1` ⇒ 恒不成立（与新注释自洽） | **与注释一致** |
| 方向 B（整 chunk 尾） | `cend` 落 chunk 边界 ⇒ `cend-1` 落在 sub15 ⇒ `ei=16` ⇒ `mask=0xFFFF` ⇒ 不再假 MISS | **几何上闭合** |
| 方向 A（静默脏数据） | `mask` 覆盖的子块集合 = `si … sub_index(cend-1)`，与 `memcpy` 实际触碰的子块集合**逐位重合** ⇒ 任一字节未加载就返回 0 | **几何上闭合** |

**⇒ 由此可以预告一件事（不是坏消息，是必须提前写进结论的代价）**：方向 A 修好后，**部分加载的尾部会从「假命中」变成「正确 MISS」** ⇒ 命中率相对基线 A **可能下降**，幅度未测（301 §4.3 已定这条口径）。⇒ 任何人拿「落码后 `hits` 变少」当回归证据，方向是反的；只有当同一负载下的**数据正确性**与**假 MISS 消失**同时成立，才是本项要的证据。

**⚠️ 但「别当回归」这句话太软，改成可证伪的归因判据**（`impl-core` 提的版本比我原来的强，我采纳）：

> **命中率下降必须能逐条归因到唯一一类请求 ——「旧式把未加载的子块 `memcpy` 出去的那一类」；归不到这一类，就一律视为回归。**

依据（按 `cend` 落点分三种，可逐条枚举）：

| `cend` 落点 | 被覆盖子块 k 的加载态 | 旧式（基线 A） | 新式（基线 B） | 命中率方向 |
|---|---|---|---|---|
| 落在子块 k 中间 | **已加载** | 命中，数据正确 | 命中（只是多校验 k 的 `loaded` 与 `seq`），数据不变 | **不变** |
| 落在子块 k 中间 | **未加载** | 「命中」但尾部字节是脏的 | **MISS** → 退 worker | **下降，但这是把「错的命中」换成「对的 MISS」** |
| 恰在 chunk 尾（`cend` 对齐） | 16 块全加载 | `ei=0≤si` ⇒ 直接 `return 0`，全假 MISS | 正常命中 | **上升** |

⇒ 于是这条判据变成可执行的：**在同一负载下对比基线 A / 基线 B 的 `hits`、`misses`、`BytesHit`，把每一个新增 MISS 归因到上表第 2 行；归不进去的，按回归处理。** 这堵住了「拿命中率下降当挡箭牌」的口子，也堵住了「命中率上升就说一切正常」（第 3 行的上升本来就应该发生，不含信息量）。

**⚠️ 这条判据当前仍不可执行**，缺的不是设计而是通道：要「逐请求」归因就必须知道每条读的内联命中与否，而这个量**没有出口**（§1「在机（方向 B）：无通道」）。⇒ 今天只能做到「总量层面看三个数」，**逐请求归因需要先加一条计数（`Rb2Count` 槽或 ETW）**。**不要在没有通道的情况下声称做了逐条归因。**

### 11.5 口径声明

- 本节所有行号均为 **2026-11-21 当前工作树**实测；**工作树会继续变**，届时以重新 `grep` 为准，不以本节为准。
- 本节**未**改动 `src/` 任何文件；**未**编译；**未**运行任何测试；**未**改 `build/`。
- 本节不改变 §9 的任何一条「无通道 / 不可执行 / 触红线」判定。
- ⚠️ **但这句只管 §11 自己**：后面的 **§12**（driver 侧落码）**确实改变了 §9.2 的第 1、2 条**。⇒ 判断「有没有通道」请以 **§12.6** 为准。

---

## §12 driver 侧也已落码：通道变更与新发现的三个坑（基线 C，2026-11-21 第三次追加）

> **触发原因**：定稿 `git add` 前我跑了一次 `git status --short`，发现 **`src/driver/` 下 6 个文件已被暂存修改**（不是我改的，我本轮没碰过 `src/`）。逐条读 diff 后确认：**§1/§2/§3/§4/§6/§8 里「当前无通道」的判定，有 4 条已经被落码改变**，另 2 条被落码**反向证实**。
> **本节是权威覆盖层**：与 §1–§9 冲突，**以本节为准**；§1–§9 的正文保留原样，用于「落码前怎么判」的历史对照。

### 12.1 落码清单与**编译时点**（这一栏比落码内容更重要）

`git diff --cached --numstat src/driver/` + `ls --time-style=+%Y-%m-%d_%H:%M:%S` 实测：

| 文件 | 增/删 | 行数 | 对应项 | 最后修改时刻 | 是否进过 22:31:14 那次链接 |
|---|---|---|---|---|---|
| `rbthermal.c` | 97 / 15 | 110 → **192** | P1-1 | `22:10:21` | **是** |
| `rbfeat.c` | 109 / 8 | 1056 → **1157** | P1-2、P1-3 | `22:12:16` | **是** |
| `rbpref.c` | 8 / 22 | 252 → **238** | P1-2 | `22:18:08` | **是** |
| `rbhot.c` | 17 / 4 | 87 → **100** | P0-6 | **`23:00:06`** | **否（晚于 22:31:14）** |
| `rbwback.c` | 25 / 1 | 201 → **225** | P0-5 | **`23:09:26`** | **否** |
| `rblog.c` | 21 / 3 | 123 → **141** | P2-6 | **`23:10:16`** | **否** |
| `rbio_flush.c` | 0 / 0 | 610 → 610 | P0-5 的等待端 | 未改 | — |

**现存产物**：`src/driver/x64/Release/RAMBlockCache.sys`，mtime **`2026-11-21 22:31:14`**（同目录 `frame.log` / `link.log` / `obj/` 同一时刻）。

> **⇒ 一句话（这是本节最该被转发的一句）**：**当前那个 `.sys` 里没有 P0-5、P0-6、P2-6 的驱动侧改动**。谁在这个 `.sys` 上做 P0-5/P0-6/P2-6 的真机验收，测的都是旧二进制。
> **且这三项驱动侧补丁至今一次都没编过** ⇒ 它们的编译状态是「未知」，不是「通过」。
> ⚠️ **口径**：mtime 只能证明「源码比产物新」，**不能**证明「产物一定不含该改动」（如果有人手工把源文件时间戳改早，或产物是从别的目录拷来的，这条推断就失效）。⇒ 正确的复核动作是**重编一次并记录新的 mtime + 校验和**，而不是相信这张表。

### 12.2 逐项：落码前的判定 → 落码后的实况

| 项 | 落码前（§1–§8 原文） | 落码后实况（我读了 diff 与现行源码） | §9 判定是否改变 |
|---|---|---|---|
| **P0-1** | 宿主用例已接线；在机方向 B 无通道 | core 侧 `:140`/`:141` 已改；用例 `tests/core/test_readgeom_subalign.c` 已暂存 | **不变**（仍待编译执行） |
| **P0-5** | **运行时判据为零** | `rbwback.c:80` 锁内复验 `s_Stop` 已落；**`:82` 的 `Rb2Count(6, 1)` 已被删掉**（我复核时还在，随后 `impl-driver-a` 按裁决删除，`:82`–`:85` 现在是一段「本分支无观测通道」的注释）；**`rbio_flush.c:365` 的无超时 `KeWaitForSingleObject` 未动** | **不变**，且**比落码前更诚实**：见 **12.3**（死写已撤，判据仍为零 —— 但至少不会再有人拿它当证据） |
| **P0-6** | 只有回归向判据 | `rbhot.c:97` 改 `RbGetExt`、`:99` 改 `RbDerefExt`；`:91` 的落码注释**自己承认**「当前版本 `RemoveEvent` 全仓无等待者 ⇒ 本项无可观测后果」 | **静态判据变强**（可 grep 三重契约）；**运行时判定不变**，且与 §10.3 的 **D-5** 互相印证 |
| **P1-1** | **无通道（`c` 从不输出）** | `c=` **已进日志**：`:177`–`:180` paused、`:186`–`:189` resumed；另加 `:137` `thermal: descriptor short ret=` 与 `:25`–`:31` 四条 `C_ASSERT` | **本批唯一实质变化**：J1/J2 从「不可执行」变为「可执行（前置条件仍在）」，见 12.2.1 |
| **P1-2** | 「每作业注册表调用数」无通道 | 代戳缓存已落：`rbfeat.c:175` `Rb2PolInvalidate`、`:194` 命中、`:254` 发布、`:600` REFRESH 失效；`rbpref.c` 删除 10 s 时间窗（原 `:52`–`:72`） | **不变**：仍然**没有**「调用次数」计数 ⇒ 不能用「注册表调用变少了」当证据；C2 串档回归判据仍有效 |
| **P1-3** | 缓存键无对外投影 | 双键 `(Pid, CreateTime)` 已落：`:292`–`:295` 结构、`:431` 取 `CreateTime`、`:436` 双键比较 | **不变**：静态判据变强，**运行时仍无投影** ⇒ 不许用「PID 复用后判定正确」当证据 |
| **P1-8** | 静态计数归零 + MSVC 回归 | core 侧 4 文件（§11） | **不变**（回归证据仍是空集） |
| **P2-6** | 锁内变长拷贝 2 处（含 D-4 的第三处） | `rblog.c` **三处全改**：`:50`–`:51` 锁外清零+拷贝、`:67` 锁内 `RtlCopyMemory`、`:133` 快照定长 + 强制终止 | **D-4 已被落码闭合**；但「锁持有时间」仍无计数器 ⇒ 本项仍只有静态判据 + `0x809` 文本长度分布 |

#### 12.2.1 P1-1 的通道现在长什么样（**这是全篇最重要的「通道开了」记录**）

落码前 §4 的唯一结论是「`c` 不进任何出口 ⇒ 判据写不出来」。现在是：

```text
thermal: prefetch paused (SSD hot) c=68C      <- rbthermal.c:177-180 (Level 1)
thermal: prefetch resumed c=57C               <- rbthermal.c:186-189 (Level 1)
thermal: descriptor short ret=32 need=40      <- rbthermal.c:137   (Level 2, 只有 28..39 才打)
```

- **`c` 是带符号十进制**（`:151` `RbThermDecSigned`）：负温盘会打成 `c=-5C`，**不会**被 `RbDec32` 当无符号打成 4 亿。
- **正文最坏长度**：`c` 取值域 `[-1000, 100]` ⇒ 最长 `-1000` 5 字符，正文 37+5+1 = **43 wchar**，含 NUL 44 ≤ `RB_LOG_TEXT_MAX`(48)（`rb_proto.h:323`）⇒ CLI 与 UI 两条读取路径都不截断。**这条我已按字符数复核过，不是转述。**
- **`0x8000` 未上报**（`:118`–`:124` 分支）走的是「保持 `c = -1000`」而不是「记 0℃」⇒ 与「真 0℃」可区分。
- ⇒ **J1 现在可执行**：读日志里那个十进制整数，与外部读数比 `|n − T_ext| ≤ 3`。
- ⇒ **J3 仍可执行**：`ThermalStops` 是**槽 14**，`Rb2StatsFill`（`rbfeat.c:95`）有映射 ⇒ 用户态可读。槽 14 与槽 6 的区别正是 12.3 的主题。

**但前置条件一条都没放松**（`rbthermal.c` 现行）：
- 采样周期仍是 5 s × 16 槽 = **80 s**（`:35` `RB_THERM_SLOTS 16` + `:162` 轮转 + `rbfeat.c:627` 的 `n % 5 == 0`），**仍大于** 60 s 新鲜度窗口（`:165`）⇒ **仍然只有「持续读 ≥ 180 s」的卷才会被采样，写负载依然完全无效**。
- 阈值仍要求 `31 ≤ PauseC ≤ 100`（`:53`）⇒ **盘温压不到 31℃ 以上就建不出 `paused` 行**。

### 12.3 ⛔ 新坑 D-11：P0-5 的计数槽 6 **没有用户态出口**，而 301 r10 早已裁决「不要加它」

`rbwback.c:82` 新增 `Rb2Count(6, 1)`，注释写 `[P0-5c] WbStopRejected：观测槽 6`。我把这条链路从头到尾走了一遍：

| 环节 | 事实（我逐处 `grep` 读的） | 结论 |
|---|---|---|
| 计数器写入 | `rbfeat.c:61-65` `Rb2Count(slot, d)`，守卫 `if (slot < 16)`，数组 `s_Cnt[16][RB2_SHARDS]`（`:60`） | 槽 6 **在界内**，写**成功** |
| 用户态映射 | `Rb2StatsFill`（`rbfeat.c:76-99`）只映射 **0,1,2,3,4,5,7,8,9,10,11,12,14,15** | **槽 6 与槽 13 不在其中** |
| 结构体字段 | `RB_STATS2`（`rb_common2.h:30-43`）末尾是 `L2State / ThermalStops(槽14) / AdmitRejects(槽15)` | **没有任何字段承载槽 6** |
| CLI 副本 | `rbfeatctl.c:45-48` 手工同步的 `RB_STATS2` 副本同样只有 `L2State, ThermalStops, AdmitRejects` | 即便驱动填了，CLI 也读不到 |
| 其他出口 | 全仓只有 `RB2_IOCTL_STATS` 一条计数器出口（`rbfeat.c:909` / `rbfeatctl.c:24`），无第二条 | **确实没有第二条路** |

**⇒ 结论**：`Rb2Count(6, 1)` 是一次**只写不读的幽灵计数**。它**不构成观测通道**，P0-5 的「运行时判据为零」**一条都没变**。

**⇒ 更要紧的是它与设计裁决冲突**：`deliverables/301-kernel-batch2-fix-design-2026-11-21.md:876-890`（r10 落码期裁决）已经**撤销 P0-5c**，并把「槽 6/13 无 ABI 出口」写成**撤销理由之二**，原文结论是：

> 「**⇒ 裁决：不加任何计数器。** 在该分支只写注释说明「本分支无观测通道」。理由：**判据写出来却无法执行，比没有判据更坏 —— 它会让下一个人以为这里有证据。**」

⇒ 本次落码**把已经撤销的东西加了回来**，而且加回了**被点名批判的那一个槽**。这不是笔误，是「没读到 r10 裁决」的流程问题。

**⇒ 三个可选处置（都要 team-lead 拍板，我不动手改 `src/`）**：

1. **删掉 `:82` 那一行，只留注释** —— 与 301 r10 一致，成本最低，观测能力不变（因为本来就没有）。
2. **补全出口**：`RB_STATS2` 加 `ULONG WbStopRejected;` + `Rb2StatsFill` 加 `Rb2CntSum(6)` + `rbfeatctl.c` 副本与打印 + `check_proto_sync.py` / TS 侧同步。**这会扩范围（301 明说违 R10）**，但它是唯一能让 P0-5 有真判据的路。
3. **改写到已导出的槽**（如复用槽 15 `AdmitRejects`）—— ⚠️ **不要**：槽 15 的语义是「准入排除」，混入关停拒绝会让 `AdmitRejects` 这个已经被 UI 消费的量失真。

> **我的建议**：本批走 **1**，把 **2** 单列成下一个批次的独立条目（因为它要动 ABI 结构 + 三个消费方）。理由：本批已经有 4 项在等编译，再扩 ABI 会让「一次 UAC 内验证」彻底做不成。

### 12.4 ⛔ 新坑 D-12：三项驱动补丁**从未编译过**，而现存 `.sys` 会被误当成它们的证据

见 12.1 的时间戳表。展开说清风险：

- `rbwback.c`（P0-5）、`rblog.c`（P2-6）、`rbhot.c`（P0-6）的 mtime **晚于**现存 `.sys` 的链接时刻 ⇒ **这三项的驱动侧改动不在任何产物里**。
- 它们**连一次编译都没过** ⇒ 语法 / `C_ASSERT` / 新增 API 可见性（`RbGetExt` 在 `rbhot.c` 里是否已声明、`rblog.c` 的 `RtlZeroMemory`/`RtlCopyMemory` 是否随 `wdm.h` 可用）**全部处于「未知」**。**这些只能靠一次真实编译回答，不能靠读代码下结论。**
- **最容易发生的错误**：有人拿 22:31 的 `.sys` 装上，跑完写「P0-5/P0-6/P2-6 已验收」。这是**伪证据**，而且事后极难发现。

**⇒ 验收前置动作（建议插到 §9.3 顺序的最前面，只读、不需要 UAC）**：

```text
Get-ChildItem src/driver/*.c, src/driver/x64/Release/*.sys |
    Sort-Object LastWriteTime | Select-Object LastWriteTime, Name
# 判据：所有被验收的 .c 的 LastWriteTime 必须早于 .sys
#      不满足 ⇒ 先重编；重编后重新记录 .sys 的 LastWriteTime 与 SHA256
```

### 12.5 driver 侧行号重映射（基线 A → 基线 C）

| 内容 | 基线 A | 基线 C | 备注 |
|---|---|---|---|
| `RB_THERM_SLOTS 16` | `:21` | **`:35`** | |
| 阈值合法性 `r >= 30 && p <= 100 && r < p` | `:37` | **`:53`** | 判断体未变 |
| `c = di->TemperatureInfo[0] / 10` | `:84` | **不存在** | 换成 `:118` `SHORT t = di->TemperatureInfo[0].Temperature;` + `c = (LONG)t`（单位改整摄氏度） |
| 槽轮转 | `:96` | **`:162`** | |
| 60 s 新鲜度窗口 | `:99` | **`:165`** | 仍是裸 `return`、无日志 |
| `c <= -100` 早退 | `:102` | **`:168`** | |
| `thermal: prefetch paused` | `:106` | **`:177`–`:180`** | **现在带 `c=`** |
| `thermal: prefetch resumed` | `:108` | **`:186`–`:189`** | **现在带 `c=`** |
| `RbWbActive` | `:46`–`:51` | **`:46`–`:50`** | 判据 `(flags & RB2F_WBCOAL) && !s_Stop` 未变 |
| `RbWbSubmit` | `:52`–`:63` | **`:52`–`:88`** | 新增锁内复验块 `:66`–`:88` |
| 线程内 `s_Stop` 复查 | `:75` | **`:99`** | |
| `InterlockedExchange(&s_Stop,1)` | `:162` | **`:163`**（线程自退）/ **`:186`**（`RbWbStop`） | 两处，别只看一处 |
| `RbHotPrewarm` 的 `RB2F_HOT` 门 | `:84` | **`:84`** | 未漂移 |
| 裸 `InterlockedIncrement/Decrement(&ext->Refs)` | `:85`/`:86` | **已删除**，改为 `:97` `RbGetExt` / `:99` `RbDerefExt` | |
| `RbLog` 持锁点 | `:52` | **`:55`**（另有 `:79` 快照、`:102` 清空） | |
| 锁内 `RtlStringCchCopyW(s->Text, …)` | `:58` | **`:67`** `RtlCopyMemory(s->Text, local, sizeof(local))` | 已定长 |
| 快照内 `RtlStringCchCopyW(dst->Text, …)` | `:116` | **`:133`** `RtlCopyMemory(...)` + `:134` 强制 `Text[47]=0` | **D-4 已闭合** |
| `o->AdmitRejects = Rb2CntSum(15)` | `:96` | **`:96`** | 未漂移 |
| `RbPolGetFor` | `:148`–`:179` | **`:187`** 起（命中 `:194`、两次注册表读 `:212`/`:225`、发布 `:254`） | 新增代戳缓存 |
| `s_ExPid[64]` | `:208` | **`:296`**（类型改 `RB2_EXPID_ENT`，元素 16 B） | |
| `Rb2PidInExcludeDirs` 双键 | `:329`–`:370` | **`:419`** 起（`:431` 取 `CreateTime`、`:436` 双键比较） | |
| `Rb2Tick` 里的 `n % 5` 温度采样 | `:526` | **`:627`** | |
| `RbThermalNote` 调用 | `:1030` | **`:1131`** | |
| `RbThermalPrefBlocked` 消费 | `:1036` | **`:1137`** | |

**⇒ 凡在 §4/§2/§3/§8 里引用 driver 行号的地方，一律以上表为准。** 这也是为什么 §0.1 说「行号是坐标不是事实」—— 本次落码里 **`rbthermal.c` 一个文件就整体漂移了 +82 行**。

### 12.6 §9.2 的覆盖版清单（**只列变化，其余照旧**）

| §9.2 原编号 | 原结论 | 现在 | 理由 |
|---|---|---|---|
| 1（P0-5） | 完全没有通道 | **仍然没有** | 12.3：槽 6 无出口；`FlushJobs` 仍无出口；`rbio_flush.c:365` 仍无超时 |
| 2（P1-1 的 `c`） | 不补日志就没有判据 | **已改为「有通道」** | 12.2.1：`c=` 已进日志且长度合规 |
| 3（P0-1 假 MISS） | 在机无通道 | **不变** | `rbio_worker.c:493` 的 `RbFeatOnHit` 仍在 |
| 4（P1-2 每作业注册表调用数） | 无计数器 | **不变** | 代戳缓存降低调用数，但没有「数」的出口 |
| 5（P1-3 缓存键） | 无投影 | **不变**（静态判据变强） | 双键是代码事实，不是可观测量 |
| 6（P1-8 非 MSVC 编译） | 无通道 | **不变** | 本机仍无 gcc/clang |
| 7（P2-6 锁持有时间） | 无计时计数器 | **不变** | 三处拷贝已定长，但「锁持有时间」仍无度量 |

**⇒ 覆盖后的一句话**：八项里，**P1-1 从「写不出判据」变成了「判据可执行（条件仍苛刻）」**；**P0-5 反而更糟 —— 多了一个看起来像证据的幽灵计数（12.3）**；其余六项结论不变。

### 12.7 口径声明（**只管 §12.1–§12.6**；§12.8–§12.11 是后续追加，其口径见 12.11）

- 本节**只读**：我**没有**修改 `src/` 下任何文件，**没有**编译，**没有**运行测试，**没有**执行任何写注册表 / 部署 / 重启动作；唯一写入是**本文件**。
- 12.1 的时间戳是 `ls` 实测值，**不是编译证明**；12.3 的槽位映射是逐处 `grep` 读出来的，**不是推断**。
- 本节**不产生任何「已修好」的结论**：六项驱动补丁中三项**从未编译**，三项虽进过 22:31 那次链接，但**没有任何测试证据**。

### 12.8 P1-8 的收口口径（team-lead 裁决 + 两轮订正后的最终版）

#### 12.8.1 P1-8d 的定性：**类型声明归一**，不是修缺陷、不是 gcc 前进

team-lead 的裁决要点（我逐条核过 `cache.h:15-46` 的宏三分支与 `cache_internal.h:14-57` 的平台分支，与他的表一致）：

| 平台 | 字段改前 `volatile long` | 宏怎么取宽 | 改前是否自洽 | 改后 |
|---|---|---|---|---|
| kernel（`RB_KERNEL_BUILD`） | `long` = 4 | `(volatile LONG *)` = 4 | 同宽 | 同宽 |
| `_MSC_VER` 宿主 | `long` = 4 | `(volatile LONG *)` = 4 | 同宽 | 同宽 |
| gcc / LP64 | `long` = **8** | `__atomic_*` / `__sync_*`，**无强转，宽度由字段类型决定** ⇒ 8 | **内部自洽** | `LONG` **未定义** |

**⇒ 关键结论：改前「字段与宏」在每个平台内部都是同宽的。所谓「宽度分裂」不在进程内，在跨平台。**

`impl-core` 补的基数（我据 `grep` 结果采信）：`rb_stream` 里 `volatile LONG` **改前 5 → 改后 9**（`wb_active`、`flush_fail_seq`、`flush_exec_seq`、`io_users`、`view_mutating` 原本就是 `LONG`），`volatile long` **4 → 0**。⇒ 准确表述是「**把 4 个游离的 `long` 归一到同结构体里已占 5 席的 `LONG` 约定**」。

**⇒ 交付口径（三句，照此写，别改）：**

> **P1-8d 定性**：`flush_active` / `zflush_cnt` / `reclaim_active` / `excl_busy` 四个字段的声明由 `volatile long` 归一为 `volatile LONG`，与 `cache.h` 的 `RB_A*32` / `RB_FL_TRY` 在 kernel 与 `_MSC_VER` 分支的 `(volatile LONG *)` 强转同宽。
> - **Windows 交付侧：等价改名，`long ≡ LONG ≡ 4 字节`，行为零变化。**
> - **gcc/LP64 侧：`LONG` 未定义；core 另有 18 处 Windows 类型引用，本项不改变「gcc 分支编不过」的现状，也不构成任何前进。**
> - ⛔ **不许写「修复了宽度分裂」**（改前各平台内部自洽，不存在进程内分裂），**不许写「朝 gcc 可编推进」**（方向相反），**也不许写成「从 0 到 4 地引入 Windows 类型」**（基数本就 5/9，那样写暗示的事实是假的）。

**⇒ 唯一真正的正收益是条件性的**：一旦 P1-AP-1 补上 `LONG = int32_t`，`flush_active` 的**五种访问形态**（宏 CAS / `RB_ASTORE32` / `RB_AADD32` / 字段声明 / 读取强转）会同宽 4 字节。**这个收益今天不存在**，只是「不给将来添一个新的分裂」。

#### 12.8.2 「跨平台不可移植」≠「运行期宽度分裂」（这条要按订正后的说法读）

`301:2916` 与我在 §7 ⑥ 里的相关表述都写过「同一宏三路宽度不一」。**这个描述本身是事实，但它暗示的后果不存在**：宏三分支是**编译期三选一**，同一个二进制里永远只有一路；gcc 产物跑 Linux、Windows 产物走 `(volatile LONG*)`，**两者不会在同一进程里共存**。

⇒ 这条缺陷的真实性质是「**跨平台不可移植**」，不是「运行期宽度分裂」。任何把它写成后者的人，都会让读者以为存在一个可观测的运行期 bug。

#### 12.8.3 三处 `(volatile LONG)` 非原子读：**本批不改**，但要单列台账

位置：`cache_flush.c:378` / `:417` / `:465`（现行行号，见 §12.5）。team-lead 裁决不改，理由我核了代码，成立：

- **`:378` / `:417`**（`flush_acquire` / `flush_stream`）：形态是「`RB_FL_TRY` 已持 `flush_active` 后，`while ((volatile LONG)s->zflush_cnt != 0)` 等 zoned flusher 退出」。这是一个**有界轮询等待一个只减不增的值**（此时新的 zoned 会被 `:465` 拒绝）⇒ 读到陈旧值最多多等一轮（`RB_BACKOFF` 有上界）。**合法的乐观轮询，不需要 barrier。**
- **`:465`**（`rb_stream_flush_zoned`）：先 `RB_AADD32(&s->zflush_cnt, 1)` 报名、再读 `flush_active`。这里**确实有 store-load 重排的理论窗口**，但后果被 `zflush_cnt` 兜住 —— zoned 已 `+1`，serial 的 `:378` 轮询必然等到 `zflush_cnt == 0` 才继续 ⇒ **两者永远不会同时进 `flush_pass`**。⇒ 这个读是**避免抖动**的优化（少一次 `+1/-1`），**不是互斥依据**。
- ⇒ 改成 `RB_ALOAD32` 等于在 flush 热路径上加 `lock cmpxchg` 级别的 full barrier，**换零正确性收益**，还会拖慢 `:378`/`:417` 那两个显式自旋循环。

**⇒ 台账口径（照此写）：**

> **未闭合项（既有，不属 P1-8 迁移范围）**：`flush_active` / `zflush_cnt` 存在「原子写 + 非原子 volatile 读」的混合访问形态（`cache_flush.c:378/:417/:465`）。三处均为有界轮询或乐观检查，正确性由 `RB_FL_TRY` 与 `zflush_cnt` 的原子增减保证，**不构成已知缺陷**；但形态不统一，属可读性 / 可审计性债，登记待评估。**不计入 P1-8 的迁移结论。**

**⇒ 我补一句必须留着的理由**：这三行**不含 `Interlocked` 字样** ⇒ 既不出现在「裸 `Interlocked` 计数」里，也**不该**被算进「已迁移」。这正是「拿 grep 计数当收口证据」会漏掉的那一类。

#### 12.8.4 「迁移了多少处」必须分开计数（我实测的分解，纠一个流传中的写法）

流传的说法是「24 处原语 + 3 处纯类型名替换 + 2 处 `RB_FL_TRY`」——**三个数不在同一层**。我按 `git diff --cached -U0` 逐行统计（core 四个文件）：

| 量 | 实测 | 说明 |
|---|---|---|
| 删除行中含 `Interlocked` | **26** | cache.c 3 / cache_flush.c 19 / cache_read.c 4 |
| 新增行中含 `RB_A*` | **24** | cache.c 3 / cache_flush.c 17 / cache_read.c 4 |
| 新增行中含 `RB_FL_TRY` | **2** | 均在 cache_flush.c |
| ⇒ 原语迁移总数 | **26** = 24 `RB_A*` + 2 `RB_FL_TRY` | **与删除数逐一对上，闭合** |
| `cache_flush.c` 的**纯类型名替换**行 | **3** | `:378`/`:417`/`:467`（旧号）的 `(volatile long)` → `(volatile LONG)`，**原子性零变化**，不是原语迁移 |
| `cache_flush.c` 的**续行合并** | **2** | `InterlockedCompareExchange(` 跨两行书写，合并后各占 1 行，无独立语义 |

**⇒ 交付写「迁移 26 处原语（24 `RB_A*` + 2 `RB_FL_TRY`）+ 3 处纯类型名替换」，不要写成「24 + 3 + 2」并列** —— 那样 24 与 2 会被读成互斥项，与 26 冲突。

### 12.9 P2-6 的覆盖范围：`RbLogQueryPair` 属**另一类问题**，不是 P2-6 的漏项

team-lead 要求「P2-6 判据必须覆盖两个函数」。我核了 `rblog.c` 三个锁内拷贝点，结论要分层说清，否则「已修」这个词会同时指两件事：

| 位置 | 锁内搬运形态 | 长度是否编译期已知 | 是否属 **P2-6 的缺陷面**（「遇 NUL 停的变长扫描」） |
|---|---|---|---|
| `RbLog:67` | `RtlCopyMemory(s->Text, local, sizeof(local))` | 是，192 B | **已消除**（原 `:58` 是 `RtlStringCchCopyW` 变长扫描） |
| `RbLogSnapshot:133` | `RtlCopyMemory(dst->Text, src->Text, 96 B)` × 最多 64 条 | 是 | **已消除**（原 `:116` 是变长扫描，即我的 **D-4**） |
| `RbLogQueryPair:87` | `out->Items[n] = *e;` —— **结构体整体赋值** | 是，`RB_LOGQ_REC` = **224 B**（8+8+4+4+4+4+192），`maxCount ≤ RB_LOGQ_BATCH = 32` ⇒ 最坏 **7,168 B** | **本来就不在**（它从没用过 `RtlStringCchCopyW`） |

**⇒ 三点必须说清**：

1. 按 P2-6 的原判据（「锁内不再出现 `RtlStringCchCopyW`」），`RbLogQueryPair` **早就成立**，因为它从来没用过那个函数 ⇒ **不能说「按现有判据会误判 P2-6 已修」**；在 P2-6 的缺陷定义下，它确实不需要改。
2. 但 `RbLogQueryPair` 确实是「在自旋锁里搬 7 KB」，量级与 `RbLogSnapshot` 相当 ⇒ 这是**另一个问题：锁内定长搬运量**（我按你的说法记为 **P2-6'**）。它的处置手段**不是「改定长」（已经是定长）**，而是**把拷贝移到锁外**：锁内只取「序号区间 + 索引快照」，解锁后再逐条拷进 `out`。
3. ⇒ **若目标是 P2-6'，两个函数应同批处理**（`RbLogSnapshot` 的 96 B × 64 也是同一剂量）；**若目标是 P2-6，两个函数都已收口**。把两者合成一条判据，会让「已修」同时指「变长扫描消除」与「锁内搬运量下降」两件事 —— 而后者今天**没有任何度量通道**（§9.2 第 7 条）。

**⇒ 判据写法（我给的版本，覆盖两种目标且不混淆）**：

```text
A 段（P2-6，静态，可执行）
  grep -n 'RtlStringCchCopyW' src/driver/rblog.c     # 期望：只在锁外（:51 那处，锁在 :55）
  # 锁内（:55-:67 / :102-:136）不得出现该调用
B 段（P2-6'，静态，可执行）
  grep -n 'KeAcquireSpinLock\|RtlCopyMemory\|out->Items\[n\] = \*e' src/driver/rblog.c
  # 期望：一旦决定做 P2-6'，两个循环体都不再位于锁内
C 段（P2-6'，时序）：仍无通道 —— 没有 spinlock 计时计数器（§9.2 第 7 条）
```

### 12.10 P0-1 命中率：总量层能证伪什么（采纳 `impl-core` 的边界）

§11.4 那条「命中率下降必须能逐条归因」要求「逐请求」粒度，而通道没有。`impl-core` 补的边界我采纳并写死：

> **总量层（`hits` / `misses` / `BytesHit` 三个数）只能证伪「大幅下降」，不能证伪「结构性抵消」** —— 因为「子块中间未加载 ⇒ 降命中」与「chunk 尾假 MISS ⇒ 升命中」两种反向效应会在总量上互相抵消，总量持平完全可能是「两项都发生了」。

⇒ **结论：总量通过 ≠ 归因通过。** 任何用「hit 率没掉」来宣称方向 A 修好的说法，**不成立**；逐条归因必须先加「每条读内联命中与否」的出口。

### 12.11 本节时序与口径（含 §12.1 的复核更新）

- §12.1 的时间戳表**只代表我读取那一刻**。此后 `rbwback.c` 又被改过（删掉槽 6 计数、注释扩写成「本分支无观测通道」，**225 → 227 行**），`rblog.c` 也在 `23:11:00` 又动过一次（仅注释改写，仍 141 行，锚点 `:50/:51/:55/:67/:133` 我复核过没漂）。而 `.sys` **仍是 22:31:14** ⇒ **§12.1 的结论不变，而且更强**：被验源码依然全部晚于现存产物。
- 本节所有行号均为**当前工作树**实测；本节**没有**修改 `src/`、**没有**编译、**没有**运行测试。
