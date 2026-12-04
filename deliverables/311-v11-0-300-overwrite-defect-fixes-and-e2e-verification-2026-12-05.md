# 311 · v11.0.300 覆盖、包内 4 处缺陷修复与端到端验证

- 日期：2026-12-05
- 对象：`RAMBlockCache_V11_0_300_Complete_Overwrite.zip`（484 条目）
- 状态：**已覆盖、已修复、已编译、已签名部署、已重启验证、界面数据可读**
- 结论：**端到端走通**；两项遗留（4K 快路径未验证、`/api/health` 版本号显示旧值）

---

## 0. 摘要

本包共 **26 个文件**与工作树不同。覆盖后发现 **包内 4 处源码无法通过 TypeScript 编译**，属编辑事故（漏 import / 变量名不匹配 / 代码块错位 / 属性重复），已逐处修复并标注依据。修复后编译、回归、门禁全绿，签名部署成功，重启后新内核映像加载正常，界面数据可读。

---

## 1. 覆盖清单（26 个）

### 1.1 版本号同长度替换（6 个，字节数 +0，哈希不同）

| 文件 | 变化 |
|---|---|
| `src/bridge-daemon/Cargo.toml` | `version = "11.0.100"` → `"11.0.300"` |
| `src/common/version.h` | `RB_VERSION_BUILD 100` → `300`；`RB_RELEASE_PATCH 100` → `300` |
| `src/ui/web/package.json` | `"version": "11.0.100"` → `"11.0.300"` |
| `README.md` | 版本行 `V11.0.100 Build 100` → `V11.0.300 Build 300` |
| `src/driver/RAMBlockCache.inf` | `DriverVer ... 10.4.1.100` → `10.4.1.300` |
| `src/host-native/CMakeLists.txt` | `project(... VERSION 11.0.100 ...)` → `11.0.300` |

### 1.2 内核（4 个）

| 文件 | 变化 | 性质 |
|---|---|---|
| `src/core/cache_read.c` | **+34 行 / 0 删除** | **新增「4K 单子块随机读」快路径** |
| `src/core/cache_internal.h` | +208 B | 配套声明 |
| `src/core/cache.c` | +35 B | 配套 |
| `src/driver/rbpref.c` | −1 B | 微调 |

### 1.3 前端（9 个，改动最大）

| 文件 | 变化 |
|---|---|
| `src/ui/web/src/app/App.tsx` | **+5,678 B** |
| `src/ui/web/src/styles/liquid-glass-v11.css` | **+2,643 B** |
| `src/ui/web/src/features/benefit/BenefitPage.tsx` | +1,738 B |
| `src/ui/web/src/features/settings/SettingsPage.tsx` | +1,079 B |
| `src/ui/web/src/features/status/StatusPage.tsx` | +1,034 B |
| `src/ui/web/src/features/diagnostics/DiagnosticsPage.tsx` | +830 B |
| `src/ui/web/src/features/settings/settings-features.tsx` | +581 B |
| `src/ui/web/src/features/benefit/benefit-charts.tsx` | +395 B |
| `src/ui/web/src/components/ui/icons.tsx` | +25 B |

### 1.4 宿主 / 脚本（7 个）

`src/host-native/src/main.cpp` +462 / `dcomp_compositor.cpp` −2 /
`check_signature.ps1` +30 / `qa_geom_gate.ps1` +62 / `qa_teeth.ps1` +23 /
`sync_setup_hash.ps1` +15 / `README.payload.template.txt`（同长度）

---

## 2. 包内 4 处编译缺陷与修复（**本节是最重要的部分**）

首次 `npm run build` 直接失败，报 8 个 TS 错误。逐处定位后确认**均为包内编辑事故**，非本次覆盖操作引入。

### 2.1 `BenefitPage.tsx:5` — import 漏两个符号

**现象**

```
src/features/benefit/BenefitPage.tsx(97,22): error TS2304: Cannot find name 'Icons'.
src/features/benefit/BenefitPage.tsx(114,15): error TS2304: Cannot find name 'Button'.
```

**原因**：`:5` 只 import 了 `{ AnimatedValue, Badge, PageHeader }`，但 `:95` 用了 `<Button icon={<Icons.download .../>}>`。

**依据**：`src/ui/web/src/components/ui/index.ts` 有 `export * from './icons'`（`:15`）与 `'./controls'`（`:19`），两个符号确实由该入口导出。

**修复**

```diff
- import { AnimatedValue, Badge, PageHeader } from '@components/ui';
+ import { AnimatedValue, Badge, Button, Icons, PageHeader } from '@components/ui';
```

### 2.2 `SettingsPage.tsx:297/303/309` — `form.reset` 漏前缀

**现象**

```
error TS2552: Cannot find name 'reset'. Did you mean 'onreset'?
```

**原因**：三处 `onClick={() => reset({ ...values, ... })}` 少了 `form.` 前缀。同文件 `:105` 与 `:150` 用的都是 `form.reset(...)`。

**修复**：3 处 `onClick={() => reset({` → `onClick={() => form.reset({`

### 2.3 `settings-features.tsx:167-179` — 代码块错位（**风险最高的一处**）

**现象**

```
error TS2304: Cannot find name 'entries'.
error TS7006: Parameter 'e' implicitly has an 'any' type.
error TS2554: Expected 1 arguments, but got 3.
```

**结构分析**

```
:50   export function FeatureFlags(...)        // :58-113
:115  export function L2Manager(...) {         // :115-219
        :126  const call = (op: string) => {...}        ← 1 参数
        :167  <div>快捷添加：...</div>                   ← 错放，用 entries 和 3 参数 call
      }
:221  export function ExclManager(...) {       // :221-285
        :224  const call = (op: string, extra?, targetName?) => {...}   ← 3 参数
        :243  const entries = (rbfeat?.excl ?? '')...
      }
```

「快捷添加进程」那段用 `entries.some(...)` + `call('add', undefined, proc)`，两个符号都只存在于 `ExclManager`。**它被错放进了 `L2Manager`。**

**判定是「错位」而非「重复」**：`ExclManager`（`:221-285`）里**只有** `entries` 定义和 `当前自定义排除：` 那一行提示，**没有**这段快捷添加按钮组。

**修复**：整块从 `L2Manager` 移到 `ExclManager` 的「加入」按钮容器之后、「当前自定义排除」提示之前。

**验证**

| 项 | 结果 |
|---|---|
| 相对包内 diff | 仅 2 个 hunk：删 13 行 + 插 13 行 |
| 文件行数 | 包内 312 = 当前 312（纯移动，无增删） |
| `L2Manager` 区间「快捷添加」 | 0 处 |
| `ExclManager` 区间「快捷添加」 | 1 处（`:268`） |
| `npm run build` | rc=0 |

**遗留风险（须注意）**：此处的“语义归属”是**按推理判断**（`entries`/3 参数 `call` 是硬证据），但「这段 UI 该放在排除列表还是 L2 管理」属于产品意图，包内无明示。若后续包作者把它放回 `L2Manager`，说明原意是 L2（届时需给 L2Manager 补 `entries` 语义）。

### 2.4 `icons.tsx:18` — 同一 JSX 元素重复属性

**现象**

```
src/components/ui/icons.tsx(18,7): error TS17001: JSX elements cannot have multiple attributes with the same name.
```

**原因**：本包在 `:9` 新增 `aria-hidden="true"`，但 `:18` 原有的 `aria-hidden`（无值形式）未删除。

**修复**：删 `:18`，保留作者新增的显式写法 `aria-hidden="true"`（语义等价，且更符合可访问性惯例）。

---

## 3. `cache_read.c` 新路径分析

新增的 34 行（`/* [V11.0.300 OPT-4K] 单子块（4K/随机读）零循环超快路径 */`）：

```c
if(len <= eng->block_size && ((offset & (rb_u64)(eng->block_size - 1u)) + len) <= eng->block_size){
    rb_u64 cs = (offset & ~eng->chunk_mask);
    rb_u32 b  = bucket_of(cs);
    rb_u32 si = sub_index(eng, offset);
    RB_B_RLOCK(&s->bspin[b]);
    c = chunk_lookup(s, cs);
    if(!c){ RB_B_RUNLOCK(&s->bspin[b]); return 0; }
    RB_AADD32(&c->ref, 1);
    RB_B_RUNLOCK(&s->bspin[b]);
    if((*(volatile uint16_t *)&c->loaded & (uint16_t)(1u<<si)) == 0){ chunk_unref(eng,c); return 0; }
    sq = c->seq; s1_0 = sq[si];
    if(s1_0 & 1u){ chunk_unref(eng,c); return 0; }
    RB_SEQ_FENCE();
    memcpy(out, c->data + (size_t)(offset - cs), len);
    RB_SEQ_FENCE();
    if(sq[si] != s1_0){ chunk_unref(eng,c); return 0; }
    RB_AADD32(&c->hits, 1);
    { ... last_access 更新 ... }
    RB_AADD64(&eng->stripe_rb[stripe_of(cs)].v, (rb_i64)len);
    chunk_unref(eng,c);
    { ... stat_rd_req / stat_rd_bytes / stat_rd_hit / stat_rd_hitb 累加 ... }
    return 1;
}
```

**结构观察**：加锁 → lookup → ref+1 → 解锁 → 检查 loaded 位 → seq 偶数检查 → `FENCE` → `memcpy` → `FENCE` → **复核 seq** → 统计 → `chunk_unref`。每个失败出口都配了 `chunk_unref`。

**局限（必须明确）**：`tests/core/` 下**没有「4K 单子块随机读」的断言用例**（`bench_5g.c:163` 的 `i += 4096` 只是 benchmark 循环，不是断言）。

⇒ `RUN_FAIL=0` 只能证明**未破坏既有行为**，**不能证明该新路径正确**。这是本次唯一未闭合的验证缺口。

---

## 4. 编译 / 回归 / 门禁

| 目标 | 结果 |
|---|---|
| `driver` | OK — `8cd4b55e…` / **204,800 B**（未签名） |
| `core` | OK — **68 编译 / `RUN_FAIL=0`**（281.7 s） |
| `host-native-v11` | OK — 373,760 B / `3102500c…` |
| `bridge-daemon` | OK — 342,528 B（4.35 s） |
| `ctl` | OK — ramboostctl 212,992 B / rbfeatctl 160,768 B |
| `web` | OK — **rc=0 / 14 文件 / 1.51 MB**；CSS 59,589 → **61,778 B** |
| **18 门禁** | **18/18 全绿** |
| Gate22 | rc=0 |

中途 `check_repo.py` 曾红一次（`tests/core/build/cache.obj` 早于 `src/core/cache_testhook.inc`），重编 `core` 后消除。

---

## 5. 签名部署

| 项 | 值 |
|---|---|
| 签名前 | `8cd4b55e…` / 204,800 B / NotSigned |
| **签名后 `dist` = `System32`** | **`06e54eb1…` / 207,072 B**（+2,272 B 证书） |
| Authenticode | 两处均 **Valid**，`CN=RAMBoostFS Root, O=RAMBoostFS, C=CN` |
| 三锚点 | `deploy.ps1` / `verify_deploy_signature.ps1` / sidecar **全部 MATCH** |
| `DeploySeq` | 66 → **67** |
| `FilterArmed` | 0 → **1**（重新武装） |
| `Features\Flags` | **0** |
| `UpperFilters` | `volsnap,RAMBlockCache` |

---

## 6. 重启验证（5 项全过）

| # | 判据 | 实测 |
|---|---|---|
| 1 | 正常进桌面（非 WinRE） | 启动 `03:19:47`，命令可执行 |
| 2 | 服务 Running | `Status=Running` / `Start=0`(BOOT_START) / `Driver State=Running Started=True` |
| 3 | `FilterArmed` 清 0 | `0`；`DeploySeq=67` = `DeployAck=67`；`BootFailCount=0`；`LastBootHealthy=1` |
| 4 | `System32` = `06e54eb1` | **`06e54eb1…` / 207,072 B / Valid** |
| 5 | `BootReachedUser` = 1 | **1** |

**关键证据**：

```
驱动文件时间 : 03:16:49
系统启动     : 03:19:47     ← 文件早于启动 2.5 分钟 ⇒ 新映像确实被加载
```

`DeployAck=DeploySeq=67` 证明 `logon_disarm` 执行；`BootReachedUser=1` 证明 `boot_guard` 跑过并判定健康。

无 `BugCheck(1001)` / `Kernel-Power(41)`。

---

## 7. 界面与 API 验证

| 项 | 值 |
|---|---|
| daemon / host | pid 20108 / 20712（hwnd 132808） |
| 5199 | LISTENING |
| WebView2 子进程 | 23 |
| `/api/health` | 200 / **`driverConnected: true`** |
| `/api/config` | 200 / 110 B |
| `/api/stats` | 200 / 1,432 B / **`mode: kernel-active`** |
| `/api/volumes` | 200 / `ok:true` / **5 卷** |

`driverStats` 实测：

```
ReadReq=1  ReadHit=0  ReadBytes=8,192  ReadHitBytes=0
WriteReq=236  WriteBytes=1,455,104  DirtyBytes=0  WriteBackMode=0
```

`driverStats` 字段存在本身即证明驱动连通（降级模式 `user-mode-standby` 下该字段为空）。

---

## 8. 遗留项

| # | 项 | 说明 |
|---|---|---|
| L-1 | **4K 快路径未验证** | 回归无该路径断言；需「先读到缓存、再读一次」才能触发。当前 `ReadReq=1`，无足够 IO |
| L-2 | `/api/health` 版本号显示 `11.0.0` | 包内 `Cargo.toml` 已改 `11.0.300`，daemon 返回仍是 `11.0.0`。疑似版本号硬编码在 `main.rs`，未随 Cargo 元数据走。**未查证根因** |
| L-3 | 2.3 的语义归属 | 见 §2.3 末尾“遗留风险” |

---

## 9. 附：本次改动的 4 个文件（相对包内）

| 文件 | 修复 |
|---|---|
| `src/ui/web/src/features/benefit/BenefitPage.tsx` | import 补 `Button, Icons` |
| `src/ui/web/src/features/settings/SettingsPage.tsx` | 3 处 `reset` → `form.reset` |
| `src/ui/web/src/features/settings/settings-features.tsx` | 「快捷添加」块从 `L2Manager` 移到 `ExclManager` |
| `src/ui/web/src/components/ui/icons.tsx` | 删重复 `aria-hidden` |

**这 4 处不是包原样**，是本次为让包能编译所做的修复，须在后续包对比时注意（若新包已含等价修复，不应视为回退）。
