# 315 — 事故分析：开启分页 IO 缓存导致 0xA 蓝屏（只分析，未修复）

- **日期**：2026-12-05 15:24–15:28（GMT+8）
- **机器**：Hasee 笔记本 / Windows 11 专业版 Build 26300 / x64 / 20 逻辑核心 / 65,239 MB
- **驱动**：`ed55cbd5fd7be3dff043d67beb75fd359f8e20a5bfa265d27f9d507fe60724ac`（207,072 B，签名 Valid）
- **dump**：`C:\Windows\Minidump\120526-32906-01.dmp` 6,464,220 B
  sha256 `3D0FF4F5F5D75FA284E82A3C874711F79EA6D12DA18B80DB01583E5DCD400038`
  （另有 `C:\Windows\MEMORY.DMP` 3,084,477,619 B，完整内核转储，未分析）
- **性质**：人为触发 —— 测试者为验证读缓存，把 `CachePagingIo` 从 0 改为 1 后读取 200 MB

---

## §1 摘要

`CachePagingIo=1` 后立即蓝屏 `IRQL_NOT_LESS_OR_EQUAL (0xA)`。
dump 解析：**IRQL=2（DISPATCH_LEVEL）执行读操作，目标地址 `0xFFFFAB0D00000000`（内核 paged 区域，低 32 位全为 0）**，
崩溃指令位于 `ntoskrnl`（基址 `0xFFFFF80571700000`，偏移 `0x24567D`）。

⇒ 与 `rbio.c:446` 注释所述「最敏感的分页流」完全吻合：**`CachePagingIo=1` 是一条会崩系统的路径**。
**本次仅分析，未做任何代码修复。**

---

## §2 事故时间线（可复核）

| 时刻 | 动作 | 结果 |
|---|---|---|
| 15:24 | `SET_CONFIG` 23 字段全量重设，仅 `CachePagingIo` 0→1 | 回读确认**只有该字段变化**（其余 22 项零差异） |
| 15:24 | `SET_CONFIG` 成功，`EngineBlockSize=4096 / EffectiveCacheMB=8192` | 正常 |
| 15:26 | 读取 `RealVisXL_V4.0.safetensors` 偏移 4000 MB 处 200 MB | **命令无输出 → 死机** |
| 15:28:12 | 系统重启完成 | — |
| 15:28:29 / 15:28:44 | 生成 `MEMORY.DMP` / `120526-32906-01.dmp` | — |
| 15:31 | 用户手动将 `CachePagingIo` 改回 0 | 系统恢复，`driverConnected=True` |

---

## §3 dump 解析结果（可复核方法）

dump 是**内核转储**（`DUMP_HEADER64`，签名 `PAGE`/`DU64`，版本 15.26100），
不是 minidump（`MDMP`）。按 `DUMP_HEADER64` 布局解析：

```
offset 0x38  BugCheckCode      = 0x0000000A  (IRQL_NOT_LESS_OR_EQUAL)
offset 0x40  P1 (被访问地址)   = 0xFFFFAB0D00000000
offset 0x48  P2 (IRQL)         = 0x0000000000000002   -> DISPATCH_LEVEL
offset 0x50  P3 (访问类型)     = 0x0000000000000000   -> 读
offset 0x58  P4 (指令地址)     = 0xFFFFF8057194567D
offset 0x10  DirectoryTableBase    = 0x0000000DA763A000
offset 0x20  PsLoadedModuleList    = 0xFFFFF805725F5710
offset 0x30  MachineImageType      = 0x8664 (x64)
offset 0x34  NumberProcessors      = 20
```

kd（`Windows Kits\10\Debuggers\x64\kd.exe`，`-y` 指向本地 `src\driver\x64\Release`）复核：

```
BUGCHECK_CODE:  a
BUGCHECK_P1: ffffab0d00000000
BUGCHECK_P2: 2
BUGCHECK_P3: 0
BUGCHECK_P4: fffff8057194567d
FAULTING_MODULE: fffff80571700000 nt
STACK_TEXT:            <- 空
IMAGE_NAME:  ntoskrnl.wrong.symbols.exe
MODULE_NAME: nt_wrong_symbols
```

**`FAULTING_MODULE` 基址 `0xFFFFF80571700000` ⇒ `P4` 偏移 = `0x24567D`，落在 `ntoskrnl` 内。**
蓝屏屏显「失败的操作: ntoskrnl.exe」与此一致。

---

## §4 语义解读（三条独立结论）

### 4.1 IRQL = DISPATCH_LEVEL，不是 PASSIVE

0xA 的定义就是「IRQL 过高时访问了不可访问的内存」。`P2=2` 说明当时处于 `DISPATCH_LEVEL`。

**关键含义**：这条路径**不可能通过"加个 PASSIVE 检查"绕过**——问题不是调用时机错，而是
**分页 IO 的写回路径本身就在 DISPATCH/APC 级运行**，而缓存路径里有不可在 DISPATCH 访问的数据。

### 4.2 P1 低 32 位全为 0 —— 强烈提示 64 位指针被 32 位截断

`0xFFFFAB0D00000000` 的高 32 位 `0xFFFFAB0D` 是**内核 paged pool 区域的合法前缀**，
而低 32 位恰好全 0。真实池分配不会 4 GB 对齐。

⇒ 两个并列假设：

- **H1（paged pool 访问）**：地址本身合法，但在 `DISPATCH_LEVEL` 读 `paged pool` → 分页故障不可服务 → 0xA。
- **H2（指针截断）**：某个 64 位指针曾被 `ULONG` 承载或被 `(ULONG)` 强转，高位保留、低位清零，
  再解引用 → 访问到畸形地址 → 0xA。

两者可同时成立，且能解释同一个 P1。

### 4.3 崩溃指令在 ntoskrnl，说明是"系统函数读坏指针"

`P4` 落在 ntoskrnl 内，意味着**最后一跳是系统例程**（`memcpy` / `RtlCopyMemory` / 链表遍历 / 池管理）。
我们的驱动只提供了"坏参数"，真正的访问发生在系统代码里。

⇒ **不要因为 `FAULTING_MODULE=nt` 就断定与本驱动无关**；恰恰相反，这是"调用方传错"的典型形态。

---

## §5 与源码的对应关系

### 5.1 为什么 `CachePagingIo=0` 是默认值

`rbio.c:446-453`：

```c
/* [FIX 2026-11-06] CachePagingIo=0 的兑现：分页 IO（映射节读写——加载器读 DLL、
 * MM 改页回写）不进缓存，直接透传。事故（微信"无法定位程序输入点"×2，重启自愈）
 * 实锤驱动装配层存在间歇错服务，根因未定位前先把最敏感的分页流移出缓存爆炸半径。 */
if (!g_Rb.Config.CachePagingIo && (irp->Flags & IRP_PAGING_IO)) {
    RbNoteBypass(ext, RB_BYPASS_PAGING);
    return RbDispatchPassthrough(ext, dev, irp);
}
```

**注释已明确写「根因未定位」**。本次蓝屏即为该未定位根因的一次可复现暴露，
且**不是偶发**（设为 1 后 2 分钟内必现）。

### 5.2 驱动内的 paged pool 使用（H1 的物证）

全驱动仅两处 `POOL_FLAG_PAGED`：

| 位置 | 用途 |
|---|---|
| `rbattach.c:65` | `RbReadRegValue` 为注册表字符串值（如 `ResumeLetters`）分配 PAGED 副本 |
| `rbdriver.c:126,140` | 注册表读取缓冲 |

其余全部为 `POOL_FLAG_NON_PAGED`（`rbattach.c:296/305/310/975/1031`、`rbdev.c:21/208`、
`rbdriver.c:867`、`rbfeat.c:135`、`rbio_flush.c:93/118`、`rbio_worker.c:673`）。

⇒ **若分页 IO 路径在 DISPATCH 级触及 `rbattach.c:65` 产出的字符串**
（例如卷名/盘符在日志或匹配中被引用），即构成 H1。
`RbResolveAllLetters`（`rbattach.c:698/924` 调用）正是它的消费者。

### 5.3 IRQL 守卫的分布（说明作者知道这个风险，但覆盖不全）

`rbio.c` 已有多处 `KeGetCurrentIrql() == PASSIVE_LEVEL` / `<= APC_LEVEL` 判断
（`:223`、`:304`、`:329`、`:375`、`:384`、`:491`、`:524`），
`rbio_worker.c:60/76` 有 `raised = (KeGetCurrentIrql() < DISPATCH_LEVEL)` 的抬升逻辑。

⇒ **分页 IO 的准入点（`:451`）不在这些守卫之内**，它是"整类放行"或"整类透传"的开关，
放行后才会一路走到需要 PASSIVE 的逻辑。

---

## §6 为什么这次分析拿不到调用栈（证据缺口，非结论缺口）

| 缺什么 | 后果 |
|---|---|
| `STACK_TEXT` 为空 | small-kernel dump 未包含可 unwind 的栈内存，或 unwind 所需的 ntoskrnl 符号缺失 |
| ntoskrnl 符号 | `IMAGE_NAME: ntoskrnl.wrong.symbols.exe` —— 本地无 ntoskrnl PDB，`.symfix` 需联网且已禁用 |
| 我们的 PDB | `src\driver\x64\Release\RAMBlockCache.pdb`（1,167,360 B）可用，但栈里没有可解析帧，等于没用上 |

**因此本报告不宣称「已定位到具体函数/行」**，只给出 3 条有物证的候选（§4、§5）。

**可补齐的方向（按代价）**：

1. **分析 `MEMORY.DMP`（3 GB，完整内核转储）** —— 它通常含完整栈与模块表，可直接 unwind；
   但同样需要 ntoskrnl 符号才能出函数名（可用微软公共符号服务器，需联网）。
2. **在 `:451` 之后加一次性 IRQL 记录**（`ext->LastPagingIrql = KeGetCurrentIrql()`），
   部署后复现一次，即可确定分页 IO 进入缓存时的真实 IRQL。
3. **在 `RbDispatchRead` 入口对 `IRP_PAGING_IO` 加 `PAGED_CODE_LOCKED` 风格的断言**（仅在 Debug 构建），
   让违规在 `DbgBreakPoint` 处停下而不是蓝屏。

---

## §7 影响与结论

| 维度 | 结论 |
|---|---|
| 当前配置 | `CachePagingIo=0`（用户已改回），**读缓存完全无效**（普通文件读全是分页 IO，全被透传） |
| 若开 1 | **2 分钟内必崩**（IRQL 2 读 paged 地址），数据完整性无风险但系统不可用 |
| 产品能力 | **当前版本不具备读加速能力**，且不能通过配置开启 |
| 数据安全 | 崩前写姿态为 `WriteBack=0` 直写，无脏数据滞留；dump 显示 P3=0（读）而非写 |
| 是否可交付 | **不可作为加速器交付**（见 `deliverables/314-read-cache-bypass-2026-12-05.md`） |

---

## §8 未验证 / 限制（R7）

- **未定位到具体函数与行号**。栈不可 unwind，仅有 bugcheck 参数与源码物证。
- H1（paged pool at DISPATCH）与 H2（指针 32 位截断）为**并列假设**，本报告不排他、不宣称其一为真。
- 未分析 `MEMORY.DMP`（3 GB）。
- 未在 Debug 构建下复现（无 `DbgBreakPoint` 断言级证据）。
- 本次**未做任何代码修改**，也未重新部署 —— 按用户要求「只分析」。
- 触发手段本身是**高风险操作**（在主力机上直接开启未验证的内核路径），
  后续任何复现必须在可回滚、可丢数据的环境中进行。

---

## §9 教训（写给下一个接手的人）

1. **配置项的注释里出现「根因未定位」「移出爆炸半径」「事故」这类词，就是"禁止开启"的同义词。**
   把它当"历史保守"是判断错误。
2. **0xA 的 P1 低 32 位全 0 是截断的指纹**，不要只看 `FAULTING_MODULE=nt` 就归因给系统。
3. **测速/验证前先问：这个开关失败时的代价是什么？** 本次代价是一次内核崩溃 + 3 GB dump，
   换来的信息是"这条路确实不能走"。
4. **`CachePagingIo` 与读缓存是同一个开关的两面**：关着 → 读缓存不存在；开着 → 系统崩。
   **在修掉 paged-at-DISPATCH 之前，读缓存这条路在架构上就是断的。**
