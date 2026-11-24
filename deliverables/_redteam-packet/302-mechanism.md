# 302 红队评审材料包（team-lead 摘录）

> 来源：`deliverables/301-kernel-batch2-fix-design-2026-11-21.md`（r4，201426 B / 2713 行）
> 下面是评审所需的原文段落，**行号即原文行号**。不要整篇读 301，按需回查即可。

---

## A. P0-1 补丁文本（原文 §1.1.3，行 179-242）

#### 1.1.3 补丁文本

**文件**：`src/core/cache_read.c`
**位置**：`:128-132`（`while(pos<end)` 循环体内，`:127` 放锁之后）

改动前（原文，逐字）：

```c
        if(!c){ RB_B_RUNLOCK(&s->bspin[b]); return 0; }
        RB_AADD32(&c->ref,1);
        RB_B_RUNLOCK(&s->bspin[b]);
        /* --- ② 已安全持 ref：unlink/释放均不再可能（见 chunk_free 协议） --- */
        si=sub_index(eng,pos);
        ei=sub_index(eng,cend);                    /* exclusive */
        if(ei<=si){ chunk_unref(eng,c); return 0; }/* 防御分支（cend>pos 恒真） */
        mask=(uint16_t)(((1u<<(ei-si))-1u)<<si);
        if((*(volatile uint16_t *)&c->loaded & mask)!=mask){ chunk_unref(eng,c); return 0; }
```

改动后：

```c
        if(!c){ RB_B_RUNLOCK(&s->bspin[b]); return 0; }
        RB_AADD32(&c->ref,1);
        RB_B_RUNLOCK(&s->bspin[b]);
        /* --- ② 已安全持 ref：unlink/释放均不再可能（见 chunk_free 协议） --- */
        si=sub_index(eng,pos);
        /* [FIX B2-P0-1] ei 是「排他上界」，必须由「最后一个字节 cend-1」反推。
         * 原式 sub_index(eng,cend) 把排他上界当包含上界用，两类后果：
         *  (a) cend 未按子块对齐 → 少算末尾子块，mask 少一位 → 未加载子块
         *      被 :135 的 memcpy 原样拷出（数据块默认不填充）= 静默脏数据；
         *  (b) cend 恰为块尾 → (cend & chunk_mask)==0 → ei 回绕成 0 ≤ si →
         *      走下面防御分支 return 0 = 100% 假 MISS（快路径整体失效）。
         * 新式在两处都对；且在「cend 已按子块对齐且非块尾」时与旧式逐位等价
         * （此时 sub_index(cend-1)+1 == sub_index(cend)），故不引入其它回归。
         * 证明与全表见 deliverables/301 §2。 */
        ei=sub_index(eng,cend-1u)+1u;
        if(ei<=si){ chunk_unref(eng,c); return 0; }/* 新式下 cend>pos ⇒ 恒不成立；留作契约断言 */
        mask=(uint16_t)(((1u<<(ei-si))-1u)<<si);
        if((*(volatile uint16_t *)&c->loaded & mask)!=mask){ chunk_unref(eng,c); return 0; }
```

**只要改一行**（`ei=sub_index(eng,cend);` → `ei=sub_index(eng,cend-1u)+1u;`），注释是必须的——否则下一轮又会有人「化简」回原式。

#### 1.1.4 失败模式（改错了会怎样）

| # | 可能的错误改法 | 后果 | 方向 |
|---|---|---|---|
| F1 | `ei = sub_index(eng,cend) + 1u` | `cend` 对齐时**多算**一块 ⇒ 要求一个未加载子块 ⇒ 恒假 MISS | 性能倒退，**无数据风险** |
| F2 | 只改 `ei` 的公式、忘了 `mask` 用的是 `(ei-si)` —— 等价，安全 | — | — |
| F3 | 误把 `mask` 改成 `(uint16_t)((1u<<ei)-1u)`（丢掉 `<<si`） | `si≠0` 时 mask 覆盖错误的子块集合 | **危险**：`si=0,ei=2` 恰好对，`si=1,ei=2` 得到 `0x0003`（应为 `0x0002`）⇒ 多校验 sub0（假 MISS）+ 少校验 sub1（脏数据） |
| F4 | 只改 `cache_read.c` 的 `rb_read_try_cache`，却以为 `rb_read` 同病 | `rb_read` 无此 bug（`:34-42` 逐子块）——多改反而引入风险 | 无谓风险 |
| F5 | 把 `ei` 类型从 `rb_u32` 改成 `int` 并保留 `1u<<(ei-si)` | `ei-si=16` 时符号/移位未定义；16 位比特面是硬契约 | UB |
| F6 | 顺手把 `c->loaded` 比特面扩到 32 位（`RB_SUBS_FIXED` 改 32） | `:275` 是 `16u`，`seq[]`/`dseq[]` 都是 16 项，`c->data` 尺寸按 16 算 —— 牵一发动全身 | **灾难性**，禁止 |
| F7 | **改了 P0-1 就宣布「数据损坏已修复」** | 未复现、未验证。§2 只证明**公式正确**，不证明现场不脏 | **纪律风险**（我自己的） |

**最关键的一条**：F1 与 F3 都表现为「修完以后仍然恒 MISS」。若不先做 §2 的算术表就直接上机看指标，**很容易把 F3 误判为「原 bug 没修好」而回退正确补丁**。

#### 1.1.5 可达性与验证

- **唯一驱动调用点**：`src/driver/rbio.c:532`，门控 `sp->MajorFunction == IRP_MJ_READ && KeGetCurrentIrql() <= APC_LEVEL && len <= (1u << 20)`。
- **无特性位门控** ⇒ 红线姿态下**恒生效**。
- **可免重启验证**：`tests/core/test_spinfast.c:110` 用 `len = g_sub_bytes × (1..16)` 子块读（`:110` 注释 `1-16 子块读`），**能覆盖类别（b）与类别（a）**；现有 `tests/core/` 还有 `test_cache` 系列。⇒ **这是本批唯一一条可以用宿主单测闭环证明的缺陷**，详见 §4 批次 V0。


---

## B. P1-2 形态丙-2 补丁（原文 §1.5.5，行 1130-1247）

#### 1.5.5 补丁文本（**形态丙-2 版**，r4 替换甲）

**改动清单（3 个改动点，2 个 `.c`，0 个 `.h`，0 个新增跨 TU 符号）**

| # | 文件 | 位置 | 动作 |
|---|---|---|---|
| **A** | `src/driver/rbfeat.c` | `RbPolGetFor` 之前（现 `:147` 上方）新增 32 槽代戳缓存；`RbPolGetFor` 内部加「命中检查」+「回填」两段；`Rb2ReloadFlags` 的 `:502 g_Rb2Flags = v;` 之后加 1 行失效调用 | **新增 ~36 行 + 改 3 行** |
| **B** | `src/driver/rbpref.c` | `:52-69` 全删（`/* [POL-1] ... */` 注释 1 行 + `s_PolC[16]` 1 行 + `RbPolCached` 函数 16 行） | **删 18 行** |
| **C** | `src/driver/rbpref.c` | `:198` 一行 | 改名 |
| — | `src/driver/rbwback.c` | `:88` | **不动**（本来就直接调 `RbPolGetFor`，这是丙-2 相对甲的第一个好处） |
| — | `src/driver/rb_common2.h` | — | **不动**（`RbPolGetFor` 声明已存在；**不新增导出** —— `Rb2PolInvalidate` 是 `static`，只被同 TU 的 `Rb2ReloadFlags` 调用） |

---

**文件 A-1**：`src/driver/rbfeat.c` —— 插在 `RbPolGetFor` 定义之前（现 `:147` 的注释块上方）

```c
/* ---- [FIX B2-P1-2 / POL-2] 每卷策略缓存：代戳驱动，只在 Rb2ReloadFlags 时整体失效 ----
 *
 * 为什么不用「时间窗缓存」（原 rbpref.c 的 [POL-1] 做法）：
 *   ① 时间窗 ⇒ 策略改动最多要等一个窗口才生效；而现状本来就是
 *      「回写路径立即生效（rbwback.c:88 裸调）/ 预取路径 <=10s 生效」，
 *      时间窗只会把这条既有不一致原样保留下来，不会消除它；
 *   ② 代戳 ⇒ REFRESH 后立即生效，两条路径语义唯一；
 *   ③ 缓存下沉进 RbPolGetFor ⇒ 三个调用点共享同一份缓存，
 *      不需要新导出函数、不需要改 rbwback.c、不需要碰 rb_common2.h。
 *
 * 摊销（每作业）：未命中 = 2xZwOpenKey + 4 次池操作（见 1.5.2）；
 *                命中   = 1 次 32 槽线性扫描（<=32 次比较 + 1 次 volatile 读）。
 */
#define RB2_POLC_SLOTS   32u

typedef struct {
    WCHAR Letter;   /* 盘符 'A'..'Z'；0 = 空槽。写序：Letter 先 -> RA/WI -> Gen 最后 */
    ULONG RA;       /* ReadAheadMB 快照 */
    ULONG WI;       /* MaxWriteIops 快照 */
    LONG  Gen;      /* 代戳快照；必须等于 s_PolGen 才允许命中 = 这条记录的发布标记 */
} RB2_POLC;

static RB2_POLC      s_PolC2[RB2_POLC_SLOTS];  /* 32 x 16 B = 512 B .data（甲是 384 B） */
static volatile LONG s_PolGen;                 /* 代戳。初值 0；空槽 Letter==0 ⇒ 首次必 miss */

/* 只在 Rb2ReloadFlags 里调用（PASSIVE）。自增 ⇒ 全表逻辑失效 ⇒ 下次查询重读注册表。 */
static VOID Rb2PolInvalidate(VOID) { InterlockedIncrement(&s_PolGen); }
```

**文件 A-2**：`RbPolGetFor` 内部 —— 命中检查（插在 `if (Letter < L'A' || Letter > L'Z') return;` 之后、拼 `sub[]` 之前）

```c
    /* ---- [FIX B2-P1-2] 命中检查（无锁，只读；Gen 相等才算命中） ---- */
    g = s_PolGen;
    for (i = 0; i < RB2_POLC_SLOTS; i++) {
        if (s_PolC2[i].Letter == Letter && s_PolC2[i].Gen == g) {
            Pol->ReadAheadMB  = s_PolC2[i].RA;
            Pol->MaxWriteIops = s_PolC2[i].WI;
            return;
        }
    }
```

**文件 A-3**：`RbPolGetFor` 内部 —— 回填（插在原函数体末尾，即 `[FIX W13]` 的 `MaxWriteIops` clamp 之后、函数右括号之前）

```c
    /* ---- [FIX B2-P1-2] 回填：优先「空槽 / 过期槽」，其次「同盘符槽」 ----
     * 写序必须是 Letter -> RA/WI -> Gen。Gen 是「这条记录可用」的发布标记：
     * 若先写 Gen 再写载荷，另一个核可能看到 Gen 相等而载荷还是上一个占用者的
     * ⇒ 拿到别的卷的策略（失败模式 C2，见 1.5.5b）。
     * InterlockedExchange 收尾同时提供全屏障，故不需要额外 KeMemoryBarrier。
     */
    {
        ULONG slot = RB2_POLC_SLOTS;
        for (i = 0; i < RB2_POLC_SLOTS; i++) {
            if (!s_PolC2[i].Letter || s_PolC2[i].Gen != g) { slot = i; break; }
        }
        if (slot == RB2_POLC_SLOTS)                 /* 满且全新鲜：覆盖本卷那条 */
            for (i = 0; i < RB2_POLC_SLOTS; i++)
                if (s_PolC2[i].Letter == Letter) { slot = i; break; }
        if (slot != RB2_POLC_SLOTS) {
            s_PolC2[slot].Letter = Letter;
            s_PolC2[slot].RA     = Pol->ReadAheadMB;
            s_PolC2[slot].WI     = Pol->MaxWriteIops;
            InterlockedExchange(&s_PolC2[slot].Gen, g);      /* 发布：最后一步 */
        }
    }
```

**文件 A-4**：`Rb2ReloadFlags` —— `:502 g_Rb2Flags = v;` 之后插入一行

```c
    g_Rb2Flags = v;
    Rb2PolInvalidate();     /* [FIX B2-P1-2] 每卷策略缓存整体失效（REFRESH ⇒ 立即重读） */
```

> **为什么放在 `g_Rb2Flags = v;` 紧后面而不是函数末尾**：`Rb2LoadExcludeDirs()`（`:504`）会做注册表读取；若它之后有代码调 `RbPolGetFor`，代戳必须已自增，否则会回填出「旧代戳 + 新策略」的条目 —— 那条目**能命中**，但 `Gen` 是旧值，要等下一次 `REFRESH` 才失效。放到 `g_Rb2Flags = v;` 紧后是**最早安全点**，也最不容易被人挪走。

**文件 B**：`src/driver/rbpref.c` —— 整段删除 `:52-69`

```text
删除以下全部（18 行）：
  :52  /* [POL-1] 每卷策略 10s 缓存（无锁，良性竞态） */
  :53  static struct { WCHAR Letter; ULONG RA; ULONG WI; LARGE_INTEGER At; } s_PolC[16];
  :55  static VOID RbPolCached(WCHAR Letter, RB2_POL *pol) { ... }   ← 到 :69
```

**文件 C**：`src/driver/rbpref.c:198`

```c
/* 改前 */
    RbPolCached(ext->Letter, &pol);          /* [POL-1] 注册表读取移出锁外且有缓存 */
/* 改后 */
    RbPolGetFor(ext->Letter, &pol);          /* [FIX B2-P1-2] 缓存已下沉进 RbPolGetFor；
                                              * 不再有 10s 时间窗，REFRESH 后立即生效 */
```

**⚠️ 删 `RbPolCached` 时必须同时确认的两件事**（否则编译或行为出错）：
1. `rbpref.c` 里**没有第二个** `RbPolCached` 调用点（实测只有 `:198` 一处）；
2. `KeQuerySystemTimePrecise(&now)` 在 `rbpref.c:209` 另有独立用途（预取节拍），**不要**因为删缓存顺手把它删掉。


---

## C. P1-2「REFRESH 立即生效」（原文 §1.5.5c，行 1270-1300）

#### 1.5.5c 「REFRESH 立即生效」必须验 —— 这是丙-2 **唯一**的实质收益

**不验这一条，丙-2 相对甲就只剩「少一个 TU」这点形式收益。**

**五步验法（可免重启，全程 PASSIVE，不动 WBCOAL）**

1. **准备**：记下 `Policies\C` 当前 `ReadAheadMB` 为 `A₀`（缺省 16）。加临时日志（C1 那两条探针即可）。
2. **先跑一次未雨绸缪的访问**：对 C 卷做一次顺序读，确保 `RbPolGetFor(C)` 已执行过、缓存里有 `A₀` 条目（日志出现 FILL）。
3. **改值**：`Set-ItemProperty ...\Policies\C -Name ReadAheadMB -Value 64`（取与 `A₀` 不同的合法档）。
4. **发 REFRESH**：`RB2_IOCTL_REFRESH`（`rbfeatctl.exe refresh` / 控制台刷新按钮）。
5. **不等待**，立刻对 C 卷再做一次顺序读，在 `rbpref.c` 的 `mb = pol.ReadAheadMB;` 处看值（或读日志）。
   - ✅ **通过**：`mb == 64`，且日志出现一条新 FILL。
   - ❌ **不通过**：`mb` 仍为 `A₀` ⇒ 按 C1/C4/C5 判别式定位。

**三条对照实验（缺一条，结论就不可信）**

| 对照 | 做法 | 期望 | 它排除了什么 |
|---|---|---|---|
| **反向对照** | 步骤 2–5 **但不发 REFRESH** | `mb` 仍等于 `A₀` | 排除「其实根本没缓存、每次都在重读」—— 那种情况下不发 `REFRESH` 也会变 64 |
| **窗口对照** | 步骤 5 改为「等 10 s 后再读」 | 若此时**才**变 64，则五步法里的「立刻」是假的 | 排除 C5（时间窗残留）与 C4（`RbPolCached` 没删干净） |
| **跨卷对照** | A/B/C 三卷设三个不同档，`REFRESH` 后分别读 | 三卷各自正确且**互不串档** | 排除 C2（发布顺序反 ⇒ 拿到别卷策略）—— 单卷测不出这一条 |

**⚠️ 「立即」的量化口径**：本文件的「立即」= **`REFRESH` 返回后的下一次 `RbPolGetFor` 即用新值**，不是「毫秒级」。可观测的最小粒度是「两次相邻的 `RbPolGetFor` 之间夹一次 `REFRESH`」。**不要用「1 s 内变」这种含糊判据** —— 那 1 s 里可能已跨过一次 `Rb2ReloadFlags`，与 10 s 时间窗的差别就被掩盖了。

**⚠️ 回写路径这一半在红线姿态下验不了（前置必须写清）**：`rbwback.c:88` 只在 `RbWbActive()` 为真（`RB2F_WBCOAL` 已置位 **且** `!s_Stop`）时被走到；**`Features\Flags` 现为 0 ⇒ 该路径当前无流量 ⇒ 「回写路径也立即生效」这一半现在无法验证**，只能验预取路径（`rbpref.c:198`）。**这不是缺陷，是红线姿态的必然结果**（§0.3b）；要验另一半必须先解禁 WBCOAL，属 §5 明确不做的范围。

---

### §1.6 P1-3 —— PID 复用投毒（`s_ExPid` 单键）

#### 1.6.1 真实行号（HEAD `73503c7`）

---

## D. F-2-b 复核全文（原文 §1.9，行 1891-2035）

### §1.9 F-2-b 复核 —— `RbWbStop` 在每个卷拆除路径上无条件调用

> ### ⛔ 红线限定（必须先读这一句，否则本节会被误读成「此刻正在丢回写」）
>
> **`Features\Flags` 现为 0，`RB2F_WBCOAL (0x08)` 未置位 ⇒ 本条在当前部署姿态下不可达。**
>
> 它是「**开放 WBCOAL 之后**的阻断级缺陷」，**不是「此刻正在丢回写」**。
>
> 具体到代码：`RbWbActive()`（`rbwback.c:50`）= `(g_Rb2Flags & RB2F_WBCOAL) && !s_Stop` —— `g_Rb2Flags` 为 0 时**第一个条件就假**，`RbFlushSubmit`（`rbio_flush.c:89`）恒走直投，`RbWbStop` 即使被调用也**不影响任何回写行为**。
>
> ⇒ 任何把本节写成「当前正在发生数据/性能损失」的表述都是错的。**这一条也适用于 P0-5（同一门控）与 §A.8.3（形态甲的收益为 0 —— 甲已否决，见 §1.5.4b / 附录 A.8）。**

**结论：成立。而且比我上一版写的更绝对——它是「首次拆除任一卷即永久关闭 WBCOAL」，不是「可能关闭」。**（前提是 WBCOAL 已置位，见上方红线限定。）下面每一步都可复现。

#### 1.9.1 证据 1 —— `RbWbStop` 的调用点（共 2 个，其中一个在卷拆除路径）

```
$ grep -rn "RbWbStop" src/driver/*.c | grep -v "^\S*:[0-9]*: \*"
src/driver/rbattach.c:784:    { extern VOID RbWbStop(VOID); RbWbStop(); }
src/driver/rbfeat.c:639:    RbWbStop();   /* [101] 最先停 WBCOAL（PASSIVE；排空/直投残留队列，60s 兜底） */
$ sed -n '773,785p' src/driver/rbattach.c | cat -n
 1  773:     if (InterlockedExchange(&ext->RemoveDone, 1)) {
 2  774:         /* [已知残余竞态] 重复进入：设备可能已被首轮 IoDeleteDevice 删除？... */
 ...
 9  781:         while (SelfRefs-- > 0) RbDerefExt(ext);
10  782:         return;
11  783:     }
12  784:
13  785:     /* [Commit7] 停机路径消费点：WBCOAL 合写线程随卷拆除停。宏=0 时被剔除。 */
```

它在 `RemoveDone` 早退（`:773-783`，只对**重复进入**生效）**之后**、没有任何 `if`、只有 `#if RB_WIRED_WBCOAL` 一个编译期条件。而：

```
$ grep -n "RB_WIRED_WBCOAL" src/common/rb_wiring.h
7:#define RB_WIRED_WBCOAL        1
```

⇒ **首次拆除时无条件调用，编译期恒成立。**

#### 1.9.2 证据 2 —— `RbVolumeRemove` 是每个卷拆除的统一入口，6 个调用点

```
$ grep -rn "RbVolumeRemove(" src/driver/*.c
src/driver/rbattach.c:554:            RbVolumeRemove(e, 1);         /* 巡检 */
src/driver/rbattach.c:1010:    RbVolumeRemove(ext, 1);
src/driver/rbattach.c:1274:        RbVolumeRemove(ext, 1);
src/driver/rbattach.c:1563:            RbVolumeRemove(ext, 0);      /* [FIX U0-1] */
src/driver/rbattach.c:1599:    RbVolumeRemove(ext, 0);
src/driver/rbdriver.c:1097:            RbVolumeRemove(snap[k], 1);
$ sed -n '760p' src/driver/rbattach.c
VOID RbVolumeRemove(PRB_DEV_EXT ext, LONG SelfRefs)
```

触发源覆盖：**卷消失 / detach（`:1010`、`:1563`、`:1599`）、周期巡检（`:554`）、卸载（`rbdriver.c:1097`）**。⇒ **任一卷、任一拆除路径，都会执行 `:784 RbWbStop()`。**

#### 1.9.3 证据 3 —— `s_Stop` 的复位语句存在，但一次引导内**不可达**

```
$ grep -n "s_Stop" src/driver/rbwback.c
 26:static LONG s_Stop, s_Run; static ULONG64 s_Last;
 50:    return ((g_Rb2Flags & RB2F_WBCOAL) && !s_Stop);      ← 读（唯一消费点）
 75:        if (InterlockedCompareExchange(&s_Stop, 0, 0)) {  ← 读（线程退出判据）
116:    if (s_Thread) return s_Stop ? STATUS_DEVICE_BUSY : STATUS_SUCCESS;
117:    s_Stop = 0; s_Run = 0; s_Last = 0; s_WbDead = 0;      ← 唯一的写 0
139:            InterlockedExchange(&s_Stop, 1);               ← 写 1（RbWbInit 失败回滚）
162:    if (InterlockedExchange(&s_Stop, 1)) {                 ← 写 1（RbWbStop）
```

三个事实拼起来：

1. 唯一的写 0 在 `:117`，**在 `RbWbInit` 内部**，被 `:116 if (s_Thread) return ...` 前置守卫；
2. `RbWbStop:200-201` 把 `s_Thread = NULL`，所以**理论上**下一次 `RbWbInit` 会走到 `:117`；
3. **但 `RbWbInit` 在一次引导内只有一次成功调用**：

```
$ grep -rn "RbWbInit" src/driver/*.c | grep -v "^\S*:[0-9]*: \*"
src/driver/rbfeat.c:594:    if (!NT_SUCCESS(RbWbInit())) RbWbMarkDead();
$ sed -n '541p' src/driver/rbfeat.c
    if (InterlockedCompareExchange(&s_Init, 1, 0)) return STATUS_SUCCESS;   ← s_Init 单次闩
```

⇒ **精确表述（比「没有重置路径」更准）：`s_Stop = 0` 这条语句存在（`rbwback.c:117`），但被「`:116` 早退 + `RbWbInit` 唯一调用点 `rbfeat.c:594` + `RbFeatInit` 的 `s_Init` 单次闩（`:541`）」三重锁死，一次引导内不可达。**

（唯一的例外是 `RbFeatInit` 失败回滚 `s_Init`——那时还没有任何卷挂载，无卷可拆。）

#### 1.9.4 后果链（"功能级缺陷"而非"注脚"的依据）

```
拆任一卷
  → rbattach.c:784  RbWbStop()
  → rbwback.c:162   InterlockedExchange(&s_Stop, 1)          // 永久
  → rbwback.c:50    RbWbActive() = (g_Rb2Flags & RB2F_WBCOAL) && !s_Stop   // 恒 FALSE
  → rbio_flush.c:89 if (RbWbActive(NULL))                    // 恒为假
  → rbio_flush.c:100 RbFlushSubmitCore(s, zone, nzones, sidx) // 全部直投
```

**⇒ 用户拆掉 A 盘之后，B/C/D 盘的写合并永久失效，直到重启。**

| 维度 | 影响 |
|---|---|
| **数据正确性** | ✅ **不受影响**——直投路径 `RbFlushSubmitCore` 是完整实现，`RbFlushJobDone` 记账也正确（`rbio_flush.c:119` / `:141`） |
| **用户可感知功能** | ❌ 写合并的节流/排序语义**永久消失**。`Features\MaxWriteIops` 从「节流目标」退化为「完全无效参数」 |
| **可观测性** | ❌ 正常「已停」路径**一条日志都不打**（`:180` 的 `RbLog` 只在 join 超时打）⇒ 现场无法发现 |
| **恢复条件** | ❌ 只能重启（`RbFeatInit` 不会再跑） |

⇒ 这是「**静默、永久、不可恢复的功能退化**」——比崩溃更难查，因为**没有任何异常信号**。

#### 1.9.5 第三处「注释与代码不符」

```
$ sed -n '4,6p' src/driver/rbwback.c
 * 【已接线：[101] 2026-11-08】RbWbInit 于 RbFeatInit 成功路径尾部调用、
 * RbWbStop 于 RbFeatShutdown 最前调用（RB_WIRED_WBCOAL=1，check_repo 守卫）。
```

文件头只提 `RbFeatShutdown`，**没提「卷拆除时也调」**；`rbattach.c:785` 的注释又把它称作「**停机路径**消费点」。

⇒ 两处注释都把「拆卷」等同于「停机」。**这个假设在单卷时代成立，多卷不成立** ⇒ 设计假设与多卷现实不符，是本缺陷的根因，不是实现偏离设计。

#### 1.9.6 为什么本批不修它（三条候选方案的各自代价）

| 选项 | 代价 |
|---|---|
| A：把 `RbWbStop` 从 `RbVolumeRemove` 移走，只在真正的 `RbFeatShutdown`/卸载时停 | 改变「拆卷即停 WBCOAL」这一既有语义，而该语义在 `[101]` 的授权范围内（`rb_wiring.h:7`「用户授权接线开放」）⇒ **需要重新拿授权，不是纯技术决策** |
| B：只在「最后一个卷」拆除时才 `RbWbStop` | 需新增活跃卷计数并处理竞态；且 `s_Stop` 一旦置位仍不可逆 ⇒ **只收窄触发条件，不解决不可逆** |
| C：拆卷后允许重新 `RbWbInit` | 重开 `[FIX I52]`（`rbwback.c:111-118` 幂等契约）与 `[FIX O9-OBREF2]`（线程句柄/对象引用）两条已修缺陷 ⇒ **风险高于收益** |

**⇒ 前置条件（已写入 §5.1）**：① 明确「拆卷是否应当停 WBCOAL」的产品语义并获授权；② 先完成 P0-5（同一函数、同一 `s_Stop`，一起改才一致）；③ 需要「多卷 + 拆一个」的验证窗口。

#### 1.9.7 与 P0-5 的关系（两条结论必须分开记）

| | P0-5 | F-2-b |
|---|---|---|
| 是什么 | 关停窗口的**引用/计数泄漏** | `s_Stop` **不可逆**导致的功能永久失效 |
| 触发时间 | 第一次 `RbWbStop` **期间**的并发提交 | 第一次 `RbWbStop` **之后**的一切时间 |
| 后果 | `FlushJobs` 不归零 ⇒ **无限等待（挂死）** | 写合并永久失效（**不挂死，静默退化**） |
| 交互 | F-2-b 把 P0-5 的窗口**收窄**成「仅第一次 `RbWbStop`」 | P0-5 修好后 F-2-b **仍然存在** |

⇒ **P0-5 的补丁不会修好 F-2-b；反之亦然。必须各自立项。**

---

---
