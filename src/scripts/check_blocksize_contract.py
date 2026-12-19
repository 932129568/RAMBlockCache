#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Gate10 static contract: Web BlockSize dropdown <-> driver geometry whitelist.

Read-only, no subprocess, no build artifacts required. Runs on GitHub's
windows-latest hosted runner and locally.

Background (2026-11-07 BugFix):
  The Web console hard-coded `const BLOCK_SIZES = [4096];` because switching
  block size used to require a full machine reboot (11-06 F1 note). Deliverables
  79/83 landed volume-level geometry rebuild in the driver (rbrebuild.c): the
  engine is rebuilt in place per volume, no reboot needed; S2 full-chain replay
  passed on real hardware with FAIL=0 / WARN=0. The WPF view already offered
  {4096, 8192, 16384, 32768}; only the Web UI lagged behind.

Guarded drift:
  - SettingsPage.tsx BLOCK_SIZES literal must be exactly [4096, 8192, 16384, 32768, 65536];
  - rbctl.c rb_legal_bs[] and rbrebuild.c rebuild-target condition must carry the
    same five values in the same order;
  - none of the three may contain 131072 (76 NO-GO: 11-03/11-04 BSOD unattributed
    for the 128K tier; 65536 was un-banned 2026-11-08 after the 59-64k-audit §5
    preconditions were met and the 64K test package went green);
  - src/ui/web/src/protocol/v11-rpc.ts configSchema must not clamp BlockSize with
    z.enum / z.literal / .refine (which would silently re-lock the UI to 4K);
  - .github/workflows/ci.yml must keep calling this script as Gate10, placed
    after Gate9 and before the Web typecheck + build step.

Exit 0 = contract holds; exit 1 = the UI/driver whitelist drifted.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
LEGAL = (4096, 8192, 16384, 32768, 65536)
LEGAL_STR = "{4096,8192,16384,32768,65536}"
BANNED_STR = ("131072",)   # [64K-UNBAN] 65536 restored 2026-11-08 (59-64k-audit §5 preconditions met); 128K still banned

SETTINGS_TS = ROOT / "src/ui/web" / "src" / "features" / "settings" / "SettingsPage.tsx"
# [2026-11-21] UI 重构把 BLOCK_SIZES 从 SettingsPage.tsx 提到独立 schema 模块
# （settings-sections.tsx 也要用同一份白名单，留在页面里会变成跨文件相对导入）。
# 这是**重构而非漂移**：值仍是 4096/8192/16384/32768/65536，只是定义换了文件。
# 门禁改为「在候选文件里找，但必须恰好命中一处」，值等与禁用值判据一条不减：
#   - 命中 0 处 ⇒ FAIL（定义丢了，或被改名成门禁看不见的形式）
#   - 命中 2 处 ⇒ FAIL（出现两份真相，改一处漏一处就等于漂移）
#   - 命中 1 处但值不符 / 含 131072 ⇒ 仍然 FAIL
SETTINGS_SCHEMA_TS = ROOT / "src/ui/web" / "src" / "features" / "settings" / "settings-schema.ts"
BLOCK_SIZES_SOURCES = (SETTINGS_TS, SETTINGS_SCHEMA_TS)
RBCTL_C = ROOT / "src" / "driver" / "rbctl.c"
REBUILD_C = ROOT / "src" / "driver" / "rbrebuild.c"
HTTP_TS = ROOT / "src/ui/web" / "src" / "bridge" / "http-transport.ts"
RPC_SCHEMA_TS = ROOT / "src/ui/web" / "src" / "protocol" / "v11-rpc.ts"
CI_YML = ROOT / ".github" / "workflows" / "ci.yml"

# A restriction on BlockSize that would silently re-lock the UI to a subset.
FORBIDDEN_RESTRICTIONS = ("z.enum(", "z.literal(", ".refine(", ".superRefine(")


def _ints(snippet: str) -> tuple:
    """Return the decimal integer literals inside a whitelist snippet."""
    return tuple(int(x) for x in re.findall(r"\d+", snippet))


def _fmt(vals: tuple) -> str:
    """Render a value tuple as a compact comma-separated list."""
    return ", ".join(map(str, vals))


def main() -> int:
    fails = []
    paths = (*BLOCK_SIZES_SOURCES, RBCTL_C, REBUILD_C, HTTP_TS, RPC_SCHEMA_TS, CI_YML)
    sources = {}
    for p in paths:
        try:
            sources[p] = p.read_text(encoding="utf-8-sig")
        except (OSError, UnicodeError) as error:
            fails.append(f"cannot read {p.relative_to(ROOT).as_posix()}: {error}")
    if fails:
        print("== check_blocksize_contract (Gate10) ==")
        for f in fails:
            print("[FAIL] " + f)
        print("result: FAIL (%d fail, 0 warn)" % len(fails))
        return 1

    rbctl = sources[RBCTL_C]
    rebuild = sources[REBUILD_C]
    http = sources[HTTP_TS]
    rpc_schema = sources[RPC_SCHEMA_TS]
    ci = sources[CI_YML]

    # --- 1) Web dropdown literal: exactly the five legal values, in order ---
    # [2026-11-21] 定义位置从页面文件可迁到 schema 模块；但**必须恰好命中一处**。
    _hits = []
    for _src in BLOCK_SIZES_SOURCES:
        _txt = re.sub(r"/\*.*?\*/|//[^\n]*", lambda m: " " * len(m[0]), sources[_src], flags=re.S)
        for _m in re.finditer(r"^\s*(?:export\s+)?const\s+BLOCK_SIZES\s*(?::[^=]+)?=\s*\[([^\]]*)\]\s*;", _txt, re.M):
            _hits.append((_src, _m))
    if not _hits:
        fails.append(
            "BLOCK_SIZES array literal not found in any of: %s "
            "(说明: 定义被删或改名成门禁看不见的形式)"
            % ", ".join(p.name for p in BLOCK_SIZES_SOURCES)
        )
        ui_vals = ()
    elif len(_hits) > 1:
        # 两份真相 = 改一处漏一处 = 漂移。这里 fail-closed，不接受「都一样」。
        fails.append(
            "BLOCK_SIZES 定义出现 %d 处（%s）—— 必须恰好一处，否则改一处漏一处即漂移"
            % (len(_hits), ", ".join("%s:%d" % (p.name, sources[p][:m.start(1)].count("\n") + 1) for p, m in _hits))
        )
        ui_vals = _ints(_hits[0][1].group(1))
    else:
        _src, m_ui = _hits[0]
        ui_snippet = m_ui.group(1)
        ui_vals = _ints(ui_snippet)
        if ui_vals != LEGAL:
            fails.append("%s: BLOCK_SIZES = [%s], expected [%s]"
                         % (_src.name, _fmt(ui_vals), _fmt(LEGAL)))
        for b in BANNED_STR:
            if b in ui_snippet:
                fails.append("%s: BLOCK_SIZES contains banned %s (76 NO-GO)" % (_src.name, b))

    # --- 2) driver clamp whitelist: rbctl.c rb_legal_bs[] ---
    m_ctl = re.search(r"rb_legal_bs\[\]\s*=\s*\{([^}]*)\}", rbctl)
    if not m_ctl:
        fails.append("rbctl.c: rb_legal_bs[] whitelist not found")
    else:
        ctl_snippet = m_ctl.group(1)
        ctl_vals = _ints(ctl_snippet)
        if ctl_vals != ui_vals:
            fails.append("rbctl.c: rb_legal_bs[] = {%s}, UI = [%s] (whitelist drift)"
                         % (_fmt(ctl_vals), _fmt(ui_vals)))
        if ctl_vals != LEGAL:
            fails.append("rbctl.c: rb_legal_bs[] = {%s}, expected %s"
                         % (_fmt(ctl_vals), LEGAL_STR))
        for b in BANNED_STR:
            if b in ctl_snippet:
                fails.append("rbctl.c: rb_legal_bs[] contains banned %s (F1 / 76 NO-GO)" % b)

    # --- 3) rbrebuild.c rebuild-target guard (five `newBlockSize != Nu` terms) ---
    m_rb = re.search(r"if\s*\(([^)]*newBlockSize\s*!=[^)]*)\)", rebuild, re.S)
    if not m_rb:
        fails.append("rbrebuild.c: newBlockSize whitelist guard not found")
    else:
        rb_snippet = m_rb.group(1)
        rb_vals = _ints(rb_snippet)
        if rb_vals != ui_vals:
            fails.append("rbrebuild.c: rebuild whitelist = {%s}, UI = [%s] (whitelist drift)"
                         % (_fmt(rb_vals), _fmt(ui_vals)))
        if len(rb_vals) != 5:
            fails.append("rbrebuild.c: rebuild whitelist has %d values, expected 5" % len(rb_vals))
        for b in BANNED_STR:
            if b in rb_snippet:
                fails.append("rbrebuild.c: rebuild whitelist contains banned %s (76 NO-GO)" % b)

    # --- 4) bridge configSchema must not re-restrict BlockSize ---
    m_schema = re.search(r"const\s+configSchema\s*=\s*z\.looseObject\(\{(.*?)\}\);",
                         rpc_schema, re.S)
    if not re.search(r"this\.call\(RB_MSG\.GET_CONFIG,\s*configSchema\b", http):
        fails.append("http-transport.ts: GET_CONFIG does not use configSchema")
    if not m_schema:
        fails.append("v11-rpc.ts: configSchema not found")
    else:
        sbody = m_schema.group(1)
        m_bs = re.search(r"^\s*BlockSize\s*:\s*([^,]*)", sbody, re.M)
        if not m_bs:
            fails.append("v11-rpc.ts: configSchema.BlockSize missing")
        else:
            bs_expr = m_bs.group(1)
            if bs_expr.strip() != "z.number()":
                fails.append("v11-rpc.ts: configSchema.BlockSize is no longer z.number()")
            for tok in FORBIDDEN_RESTRICTIONS:
                if tok in bs_expr:
                    fails.append("v11-rpc.ts: configSchema.BlockSize restricted by %s "
                                 "(would re-lock the UI)" % tok)
    # whole-file guard: a multi-line enum/literal/refine attached to BlockSize
    for tok in FORBIDDEN_RESTRICTIONS:
        if re.search(r"BlockSize[^\n]*" + re.escape(tok), rpc_schema + '\n' + http):
            fails.append("V11 config decoding: BlockSize carries %s restriction" % tok)

    # --- 5) CI keeps calling Gate10, between Gate9 and Web typecheck ---
    if "check_blocksize_contract.py" not in ci:
        fails.append("ci.yml: Gate10 check_blocksize_contract.py not registered")
    if "Gate10 check_blocksize_contract" not in ci:
        fails.append("ci.yml: step name 'Gate10 check_blocksize_contract' missing")
    i9 = ci.find("Gate9 check_ctl_freshness")
    i10 = ci.find("Gate10 check_blocksize_contract")
    iw = ci.find("Web typecheck + build")
    if i9 < 0 or i10 < 0 or iw < 0 or not (i9 < i10 < iw):
        fails.append("ci.yml: Gate10 must sit after Gate9 and before Web typecheck + build")

    print("== check_blocksize_contract (Gate10) ==")
    print("  legal whitelist   : %s" % LEGAL_STR)
    print("  UI BLOCK_SIZES    : [%s]" % _fmt(ui_vals))
    print("  banned (76 NO-GO) : 131072 (65536 restored 2026-11-08)")
    print("  guarded copies    : SettingsPage.tsx + settings-schema.ts / rbctl.c rb_legal_bs[] / "
          "rbrebuild.c / configSchema / ci.yml")
    if fails:
        for f in fails:
            print("[FAIL] " + f)
        print("result: FAIL (%d fail, 0 warn)" % len(fails))
        return 1
    print("result: PASS (0 fail, 0 warn)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
