#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Gate14 · 定长缓冲自增下标写入点契约（防「漏网之鱼」）

130 号找到的 RbLogSnapshot 越界，本质是「固定容量数组 + 无钳位自增下标写入」。
本门禁把全库所有 `\bARR[VAR++] =` 写入点列成守恒清单，并对每一组要求
对应的上界钳位证据仍存在：

  R1 写入点分组集合守恒：新增/消失任何一组都 FAIL（新增必须先人工审计并登记）
  R2 每组钳位正则必须在对应文件中存在（删钳位即 FAIL）
  R3 已修的 RbLogSnapshot 显式钳位（其写法是 Items[n] 而非 Items[n++]，
     不在扫描集合内，故单独断言）
  R4 CI 自检

[C-PLAN 2026-11-12 审计记录] baseline 有 1 行变更，已逐条人工审计：
  - 删除 `if (L2Idx()[i].Use && L2Idx()[i].Lba == (b << 16)) L2Idx()[i].Use = 0;`
    原因：C 方案把 RbL2DropRange 从「按块号遍历 b0..b1 并钳到槽数」
    改为「遍历槽表 + lo/hi 字节偏移反查」(203 §1 P0-4 / 204 §4.5)。
    旧的块号钳位 `if (b1 > slots) b1 = slots` 在哈希槽寻址下会让高 LBA
    失效遍历不到 = 静默给错数据；新实现 O(s_Slots)、与哈希无关。
    写入点本身未消失，只是改为 `if (recOff >= lo && recOff < hi) L2Idx()[s].Use = 0;`
    （该行不含自增下标，不在本门禁扫描集合内，属预期）。

[C-SLICE 2026-11-13 审计记录] baseline 新增 1 行，已人工审计：
  - 新增 `if (rec->Lba != (blk << 16))                    return FALSE;   /* 索引错/撕裂 -> MISS */`
    （rbL2.c 的 RbL2FillPiece，切片填充的单块校验）
    性质：**不是写入点**，是记录头比对 + 早退。被扫进集合是因为启发式
    `HEAD_RE(^if\\s*\\()` + `CAP_RE(<\\s*\\d+)` 把 `blk << 16` 的左移当成了
    `< 16` 比较——与本文件既有第 103 行
    `if (cur->Use && cur->Lba != (blk << 16)) {` 完全同源的误报。
    审计结论：语义为「记录 Lba 与请求块号不符即判 MISS」，不写任何缓冲，
    不涉及下标自增，**不构成本门禁要守的越界写风险**；写入基线以保持行文本
    守恒（若将来该比对被删改，R2 会照常报 removed）。
    另：`RTL_COPYMEMORY` 的两处新增（`RbL2FillPiece` 的 dst 拷贝）不含
    `<` 与自增下标，不在扫描集合内；其容量约束由切片算术
    `off + take <= RB2_L2BLK` 与 `RbL2FillPiece` 入口显式断言共同保证。
  + 新增 `if (cur->Use && cur->Lba != (blk << 16)) {`
    原因：RbL2Store 的哈希冲突观测 (203 §1 P1-2)。这是**只读比较**，
    不写任何数组；后面仅做节流计数与 RbLog，不新增写入点组。
    正确性仍由 rec->Lba/VolId/Crc 三重校验保证（冲突时旧 blk 的 Probe 必 MISS）。
  R1 分组集合复算：13 组不变、无 extra/missing ⇒ 未引入未经审计的自增写入点。
  依据：deliverables/203-l2-c-plan-detailed-design-2026-11-12.md。

[B2 2026-11-21 审计记录] baseline 净 −1 行（−2 删 +1 增），逐条人工审计：
  − 删除 `for (i = 0; i < 16; i++)` × 2（原 baseline 第 95、96 行）
    原因：P1-2 形态丙-2 把 `src/driver/rbpref.c` 的 `[POL-1]` 10 s 外层缓存整体废弃
    —— `static s_PolC[16]`、`static VOID RbPolCached()`（原 `:52-70`）全删。
    这两行是 `RbPolCached` **函数体内**的循环（原 `:58` 查缓存 / `:64` 回填槽），
    随函数一起消失，**不是独立钳位被删**。
    验证方式：`git show HEAD:src/driver/rbpref.c | sed -n '52,70p'` 可见两行都在
    被删段内；且 `s_PolC[]` 的**唯一**使用者就是 `RbPolCached`，数组无残留引用。
    替代路径：`RbPrefIssueJob` 改为直调 `RbPolGetFor(ext->Letter, &pol)`，
    策略缓存下沉进 `rbfeat.c` 的 `s_PolC2[32]`（代戳 + 同 Letter 优先）。
    ⇒ 写入点本身未消失，只是随被废弃的函数整体移除。

  + 新增 `if (v < 0) { *d++ = L'-'; v = -v; }          /* v 取值域 [-1000,100]，取反安全 */`
    位置：`src/driver/rbthermal.c` 的 `RbThermDecSigned`（P1-1 观测通道的带符号十进制转换）。
    性质：**不是写入点**，被扫进集合是因为启发式 `HEAD_RE`（`for`/`while`/`if` 开头的行）
    + `CAP_RE`（`<` 后跟标识符或数字）把 `v < 0` 的数值比较当成了缓冲上界钳位 —— 与本文件既有的
    `cur->Lba != (blk << 16)`（`< 16` 来自左移）**完全同源的误报**。
    审计结论：`*d++` 写入**单个** `L'-'`（1 个 wchar），不匹配 `WRITE_RE`
    （`ARR[VAR++] =` 形态），因此它**不属于本门禁要守的「定长缓冲 + 自增下标」风险面**。
    容量约束：温度取值域 `[-1000, 100]` ⇒ 最长输出 5 字符（`-1000`），
    由调用方日志缓冲 `RB_LOG_TEXT_MAX`(48) 承载，301 §1.4.4e 已按字符数复核最坏 43 + NUL。
    另：为什么手写而不用 `RtlStringCbPrintfW` —— 后者会拉 UCRT stdio，
    内核 /NODEFAULTLIB 下 LNK2019（`rbdev.c:74` / `rbdriver.c:1248` 两处实证）。

  R1 分组集合复算：13 组不变、无 extra/missing ⇒ 未引入未经审计的自增写入点。
  依据：deliverables/301-kernel-batch2-fix-design-2026-11-21.md（§1.4 P1-1 / §1.5 P1-2）、
        deliverables/305-batch2-observation-matrix-2026-11-21.md。

用法：python check_buffer_write_contract.py [--root <repo_root>]
      --root 供变异测试在最小骨架上运行。
"""
import argparse
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

DEFAULT_ROOT = Path(__file__).resolve().parents[2]
WRITE_RE = re.compile(r"(\w+)\s*\[\s*(\w+)\s*\+\+\s*\]\s*=")
CAP_RE = re.compile(r"<\s*(?:cap|Capacity|q\.MaxCount|RB_[A-Z0-9_]+|\d+)\b")
HEAD_RE = re.compile(r"^(for|while|if)\s*\(")

# 全库自增下标写入点（按 文件/数组/下标变量 去重后的守恒清单）
EXPECTED_GROUPS = {
    ("src/driver/rbL2.c", "path", "k"),
    ("src/driver/rbattach.c", "letters", "count"),
    ("src/driver/rbattach.c", "snap", "n"),
    ("src/driver/rbattach.c", "out", "j"),
    ("src/driver/rbctl.c", "Items", "n"),
    ("src/driver/rbdriver.c", "Out", "count"),
    ("src/driver/rbdriver.c", "snap", "n"),
    ("src/driver/rbdriver.c", "sd", "i"),
    ("src/driver/rbfeat.c", "path", "n"),
    ("src/driver/rbfeat.c", "sub", "n"),
    ("src/driver/rbfeat.c", "snap", "nsnap"),
    ("src/driver/rbhot.c", "top", "n"),
    ("src/driver/rbpools.c", "s_Obj", "s_N"),
}

# 每组写入点必须具备的上界钳位证据（正则，搜索对应文件全文）
GUARDS = [
    ("src/driver/rbL2.c", r"k \+ 1 < cap", "RbL2Path name/prefix copy clamp"),
    ("src/driver/rbL2.c", r"k \+ 3 < cap", "RbL2Path drive-letter clamp"),
    ("src/driver/rbL2.c", r"RbL2Path\(path, RTL_NUMBER_OF\(path\)", "L2 caller passes capacity"),
    ("src/driver/rbattach.c", r"count < RB_MAX_CRITICAL", "critical letters clamp"),
    ("src/driver/rbattach.c", r"n < RB_MAX_VOLUMES", "DevList snapshot clamp"),
    ("src/driver/rbattach.c", r"j < 30", "resume rebuild clamp"),
    ("src/driver/rbattach.c", r"j < 31", "resume append clamp"),
    ("src/driver/rbctl.c", r"n < q\.MaxCount", "event list clamp"),
    ("src/driver/rbctl.c", r"q\.MaxCount > RB_EVENT_MAX", "event MaxCount cap"),
    ("src/driver/rbdriver.c", r"count < Capacity", "diag ring clamp"),
    ("src/driver/rblog.c", r"n < RB_LOG_MAX", "RbLogSnapshot clamp (130)"),
    ("src/driver/rblog.c", r"n < RB_LOG_MAX", "RbLogSnapshot 64 clamp (130)"),
    ("src/driver/rbdriver.c", r"n < RB_MAX_VOLUMES", "reaper snapshot clamp"),
    ("src/driver/rbdriver.c", r"i < 8", "sysdrv label clamp"),
    ("src/driver/rbfeat.c", r"n < cap", "Rb2Query path clamp (131)"),
    ("src/driver/rbfeat.c", r"RTL_NUMBER_OF\(path\)", "Rb2Query capacity source"),
    ("src/driver/rbfeat.c", r"nsnap < RB_MAX_VOLUMES", "volstatus snapshot clamp"),
    ("src/driver/rbfeat.c", r"WCHAR sub\[24\]", "Policies\\<letter> fixed 24 wchar"),
    ("src/driver/rbhot.c", r"n < 64", "hot-zone top clamp"),
    ("src/driver/rbpools.c", r"s_N < 64", "worker pool array clamp"),
    ("src/driver/rbpools.c", r"s_Obj\[64\]", "worker object array capacity"),
]


def scan(root):
    groups = set()
    hits = defaultdict(int)
    lines = []
    d = root / "src/driver"
    for f in sorted(d.glob("*.c")):
        rel = "src/driver/" + f.name
        for line in f.read_text(encoding="utf-8-sig", errors="replace").splitlines():
            s = line.strip()
            ms = list(WRITE_RE.finditer(s))
            guarded = (not ms) and bool(HEAD_RE.match(s)) and bool(CAP_RE.search(s))
            if not ms and not guarded:
                continue
            lines.append(s)
            for m in ms:
                groups.add((rel, m.group(1), m.group(2)))
                hits[(rel, m.group(1), m.group(2))] += 1
    return groups, hits, lines


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", default=None)
    args = ap.parse_args()
    root = Path(args.root) if args.root else DEFAULT_ROOT
    fails = []

    groups, hits, lines = scan(root)
    missing = sorted(EXPECTED_GROUPS - groups)
    extra = sorted(groups - EXPECTED_GROUPS)
    if missing:
        fails.append("R1 write groups disappeared: %s" % missing)
    if extra:
        fails.append("R1 UNAUDITED new write groups: %s "
                     "(audit before adding)" % extra)

    # R2 行文本守恒：任何一处钳位被删改都会改变该行文本。
    # 全文正则会被「同文件其它位置仍有同名钳位」骗过，故按行精确比对。
    baseline_path = root / "src/scripts/buffer_write_baseline.txt"
    if not baseline_path.is_file():
        fails.append("R2 missing baseline file src/scripts/buffer_write_baseline.txt")
    else:
        base = [l.strip() for l in baseline_path.read_text(
            encoding="utf-8").splitlines() if l.strip()]
        cb, ca = Counter(base), Counter(lines)
        removed = list((cb - ca).elements())
        added = list((ca - cb).elements())
        if removed:
            fails.append("R2 write lines changed/removed (clamp deleted?): %s" % removed)
        if added:
            fails.append("R2 UNAUDITED new write lines: %s" % added)

    cache = {}
    for rel, pattern, why in GUARDS:
        p = root / rel
        if not p.is_file():
            fails.append("R2 missing file %s" % rel)
            continue
        if rel not in cache:
            cache[rel] = p.read_text(encoding="utf-8-sig", errors="replace")
        if not re.search(pattern, cache[rel]):
            fails.append("R2 %s: guard missing [%s] (%s)" % (rel, pattern, why))

    ci = root / ".github/workflows/ci.yml"
    if not ci.is_file() or "check_buffer_write_contract.py" not in ci.read_text(
            encoding="utf-8"):
        fails.append("R4 CI: Gate14 not registered in ci.yml")

    if fails:
        for f in fails:
            print("[FAIL] %s" % f)
        print("result: FAIL (%d fail, 0 warn)" % len(fails))
        return 1
    print("Gate14 buffer-write contract: PASS "
          "(%d audited write groups, %d writes, %d guards)" %
          (len(groups), sum(hits.values()), len(GUARDS)))
    print("result: PASS (0 fail, 0 warn)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
