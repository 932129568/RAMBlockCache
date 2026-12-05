#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""overwrite_pkg_diff.py — 覆盖包比对与回退检测（只读，绝不写仓库）

背景（2026-12-05 事故）：
    用户连续投喂 "Complete_Overwrite" 覆盖包。第 4 个包
    （RAMBlockCache_V11_0_302_Complete_Overwrite (1).zip）是在我们修完
    安装器 PS7 崩溃 / build_setup 委托链 / 锚点同步之后打的，
    于是它把 9 个文件**回退**成旧版：
        - deploy.ps1 / verify_deploy_signature.ps1 锚点 06e54eb1 -> 覆盖后与
          已部署的 ed55cbd5 不符 => check_signature 红 + 部署 fail-closed
        - setup/Install-RAMBlockCache.ps1 丢失 Get-FileHash 修复 => PS7 下必崩
        - AGENTS.md 编号 313/314 -> 312/313 => Gate22 红
        - HANDOVER-CURRENT.md 变小 => 交接段落被删
    如果无脑 unzip -o，上述全部发生。事后靠 git 才发现，代价是一整轮返工。

用途：
    在**任何** unzip -o 之前跑一次，拿到三类信息：
        1) 哪些文件真的变了（MODIFIED / NEW）
        2) 哪些变更是「包领先」（新功能，应当采纳）
        3) 哪些变更是「仓库领先」（回退，绝不能采纳）
    第 3 类由 --guard 内置哨兵自动识别，不靠人记。

用法：
    # 包还没解压（推荐：一步到位，解压到临时目录）
    python tools/overwrite_pkg_diff.py --zip "C:\\...\\RAMBlockCache_....zip"

    # 已经解压好了
    python tools/overwrite_pkg_diff.py --stage "C:\\...\\_stage"

    # 仓库根默认取本文件的上上级；也可显式指定
    python tools/overwrite_pkg_diff.py --zip X.zip --repo "C:\\...\\源码包"

退出码：
    0 = 未检测到回退信号（可以按 MODIFIED 列表决定采哪些）
    1 = 检测到至少一条回退信号（该文件不要覆盖）
    2 = 环境问题（包/暂存目录不存在等）

设计纪律：
    - 只读：只读包与仓库，只写 --tmp 下的解压副本。
    - 跳过 .git / node_modules / bin / obj / out / .nuget / x64 / Release 等。
    - 二进制不比对内容（避免误报），但登记在案。
    - 中文路径全程用 pathlib，不经 shell。
"""
from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import sys
import tempfile
import zipfile
from pathlib import Path

# 不参与比对的目录名（任一路径段命中即跳过）
SKIP_DIRS = {
    ".git", ".nuget", "node_modules", "bin", "obj", "out", "redist",
    "__pycache__", ".vs", "x64", "Debug", "Release", "archive", "dist",
}
SKIP_EXT = {
    ".zip", ".sys", ".exe", ".dll", ".pdb", ".obj", ".lib", ".7z", ".rar",
    ".png", ".jpg", ".jpeg", ".gif", ".ico", ".ttf", ".woff", ".woff2",
    ".wasm", ".cer", ".pfx", ".pyc", ".log",
}

# 打包工具已知缺陷：隐藏文件前导点被剥离，会产生这些伪新增
DOTLESS_ARTIFACTS = {"gitattributes", "gitignore", "github"}


def sha256_file(p: Path) -> str:
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def collect(root: Path) -> dict[str, Path]:
    out: dict[str, Path] = {}
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
        for fn in filenames:
            ext = Path(fn).suffix.lower()
            if ext in SKIP_EXT:
                continue
            full = Path(dirpath) / fn
            rel = full.relative_to(root).as_posix()
            out[rel] = full
    return out


def read_text(p: Path) -> str:
    try:
        return p.read_bytes().decode("utf-8", "replace")
    except Exception:
        return ""


def find_sha_anchor(text: str) -> str | None:
    """在脚本里找 DefaultExpectedSha256 = '<64 hex>'"""
    import re
    m = re.search(r"DefaultExpectedSha256\s*=\s*'([0-9a-fA-F]{64})'", text)
    return m.group(1).lower() if m else None


def max_deliverable_number(repo: Path) -> int:
    d = repo / "deliverables"
    best = 0
    if not d.is_dir():
        return 0
    for p in d.iterdir():
        if not p.is_file() or p.suffix.lower() != ".md":
            continue
        head = p.name.split("-", 1)[0]
        if head.isdigit():
            best = max(best, int(head))
    return best


def current_dist_sha(repo: Path) -> str | None:
    """仓库里 dist sidecar 或已编译件所代表的“真实部署哈希”"""
    sidecar = repo / "dist" / "RAMBlockCache.sys.sha256"
    if sidecar.is_file():
        t = read_text(sidecar)
        for tok in t.replace(":", " ").split():
            tok = tok.strip().lower()
            if len(tok) == 64 and all(c in "0123456789abcdef" for c in tok):
                return tok
    return None


def guard_regressions(repo: Path, stage: Path, modified: list[str]) -> list[str]:
    """检测「包把仓库改回旧版」的硬信号。只对 MODIFIED 里的文件生效。"""
    warns: list[str] = []
    mset = set(modified)

    # 1) 部署锚点：包里的锚点若与 dist 实际哈希不符 => 覆盖后门禁红 + 部署失败
    dist_sha = current_dist_sha(repo)
    for rel in ("src/scripts/deploy.ps1", "src/scripts/verify_deploy_signature.ps1"):
        if rel not in mset:
            continue
        pkg_sha = find_sha_anchor(read_text(stage / rel))
        repo_sha = find_sha_anchor(read_text(repo / rel))
        if pkg_sha and repo_sha and pkg_sha != repo_sha:
            tag = "REGRESSION" if (dist_sha and pkg_sha != dist_sha) else "CHANGE"
            warns.append(
                f"[{tag}] {rel}: 包内锚点 {pkg_sha[:12]} != 仓库锚点 {repo_sha[:12]}"
                + (f"（dist 实际 {dist_sha[:12]}）" if dist_sha else "")
            )

    # 2) 编号契约：包里声明的数字若小于仓库实际 max => Gate22 红
    if "AGENTS.md" in mset:
        actual = max_deliverable_number(repo)
        pkg_text = read_text(stage / "AGENTS.md")
        import re
        nums = [int(x) for x in re.findall(r"当前(?:最大)?\s*=?\s*\**(\d{2,4})\**", pkg_text)]
        if nums and actual and max(nums) < actual:
            warns.append(
                f"[REGRESSION] AGENTS.md: 包内声明编号 {max(nums)} < 仓库实际 max {actual}"
                "（Gate22 会红；只有包是旧的才会这样）"
            )

    # 3) 交接文档缩水：HANDOVER 只增不减，变小几乎必然是丢了段落
    if "deliverables/HANDOVER-CURRENT.md" in mset:
        a = (repo / "deliverables/HANDOVER-CURRENT.md").stat().st_size
        b = (stage / "deliverables/HANDOVER-CURRENT.md").stat().st_size
        if b < a:
            warns.append(
                f"[REGRESSION] HANDOVER-CURRENT.md: 包内 {b} B < 仓库 {a} B"
                f"（少 {a - b} B，几乎必然是 §0.x 段落被删）"
            )

    # 4) 安装器修复标记：仓库里有这条标记，包内没有 => 修复被回退
    marker = "[FIX 2026-12-05]"
    for rel in (
        "setup/Install-RAMBlockCache.ps1",
        "setup/OneClick_Install.cmd",
        "setup/Build-OfflineInstallerBundle.ps1",
        "src/scripts/build_setup.ps1",
    ):
        if rel not in mset:
            continue
        has_repo = marker in read_text(repo / rel)
        has_pkg = marker in read_text(stage / rel)
        if has_repo and not has_pkg:
            warns.append(
                f"[REGRESSION] {rel}: 仓库含 {marker} 修复标记，包内没有 —— 修复被回退"
            )

    return warns


def main() -> int:
    ap = argparse.ArgumentParser(description="覆盖包比对与回退检测（只读）")
    ap.add_argument("--zip", help="覆盖包 zip 路径")
    ap.add_argument("--stage", help="已解压的包目录")
    ap.add_argument("--repo", help="仓库根（默认本文件上上级）")
    ap.add_argument("--quiet", action="store_true", help="只输出统计与回退信号")
    args = ap.parse_args()

    repo = Path(args.repo) if args.repo else Path(__file__).resolve().parents[1]
    if not repo.is_dir():
        print(f"ERROR: repo not found: {repo}")
        return 2

    tmpdir = None
    if args.stage:
        stage = Path(args.stage)
        if not stage.is_dir():
            print(f"ERROR: stage not found: {stage}")
            return 2
    elif args.zip:
        zpath = Path(args.zip)
        if not zpath.is_file():
            print(f"ERROR: zip not found: {zpath}")
            return 2
        tmpdir = tempfile.mkdtemp(prefix="rbpkg_")
        stage = Path(tmpdir)
        print(f"[unzip] {zpath.name} -> {stage}")
        with zipfile.ZipFile(zpath) as z:
            z.extractall(stage)
    else:
        print("ERROR: need --zip or --stage")
        return 2

    try:
        pkg = collect(stage)
        rep = collect(repo)

        same, modified, new = 0, [], []
        for rel, pp in sorted(pkg.items()):
            rp = rep.get(rel)
            if rp is None:
                new.append(rel)
            elif sha256_file(pp) == sha256_file(rp):
                same += 1
            else:
                modified.append(rel)

        repo_only = sorted(set(rep) - set(pkg))

        print(f"\nREPO = {repo}")
        print(f"PKG  = {stage}")
        print(f"SAME={same}  MODIFIED={len(modified)}  NEW={len(new)}  "
              f"REPO_ONLY={len(repo_only)}\n")

        if not args.quiet:
            print("=== MODIFIED（包里与仓库不同，逐个判断是「包领先」还是「仓库领先」）===")
            for rel in modified:
                a = rep[rel].stat().st_size
                b = pkg[rel].stat().st_size
                flag = "+" if b > a else ("-" if b < a else "=")
                print(f"  M {rel:<64} {a:>8} {flag} {b:>8}")

            artifacts = [r for r in new
                         if r.split("/")[0] in DOTLESS_ARTIFACTS
                         or r.split("/")[0].lstrip(".") in DOTLESS_ARTIFACTS]
            real_new = [r for r in new if r not in artifacts]
            if artifacts:
                print("\n=== NEW 中的打包伪影（前导点被剥离，禁止落地）===")
                for r in artifacts:
                    print(f"  ! {r}")
            if real_new:
                print("\n=== NEW（真正新增）===")
                for r in real_new:
                    print(f"  A {r}")

        warns = guard_regressions(repo, stage, modified)
        if warns:
            print("\n=== 回退信号（这些文件不要覆盖）===")
            for w in warns:
                print(f"  {w}")
            print(f"\nVERDICT: {len(warns)} 条回退信号 —— 不要整体 unzip -o，"
                  "按上面的名单逐文件挑着采。")
            rc = 1
        else:
            print("\nVERDICT: 未检测到回退信号。仍应按 MODIFIED 列表确认每项是有意变更。")
            rc = 0

        print(f"\n[提示] 包内文件数={len(pkg)}；仓库可比对文件数={len(rep)}"
              f"；仓库独有={len(repo_only)}（多为构建产物/依赖缓存，正常）")
        return rc
    finally:
        if tmpdir:
            shutil.rmtree(tmpdir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
