#!/usr/bin/env python3
"""Gate: V12 FltMgr Minifilter safety, manifest parity, and consistency invariants."""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MF = ROOT / "src" / "minifilter"


def c_source(path: Path) -> str:
    text = path.read_text(encoding="utf-8-sig")
    return re.sub(r'/\*.*?\*/|//[^\n]*', '', text, flags=re.S)


def has_paging_guard(source: str, function: str) -> bool:
    start = re.search(rf'\b{function}\s*\([^;]*?\)\s*\{{', source, re.S)
    if not start:
        return False
    # The paging predicate must occur in the callback itself, before any buffer/cache work.
    end = re.search(r'^}', source[start.end():], re.M)
    if not end:
        return False
    body = source[start.end():start.end() + end.start()]
    paging_flags = r'IRP_PAGING_IO'
    if function == "RbFltPreRead":
        paging_flags += r'\s*\|\s*IRP_SYNCHRONOUS_PAGING_IO'
    guard = re.search(
        r'if\s*\(\s*FlagOn\s*\(\s*Data->Iopb->IrpFlags\s*,\s*'
        + paging_flags + r'\s*\)\s*\)\s*'
        r'\{\s*return\s+FLT_PREOP_SUCCESS_NO_CALLBACK\s*;\s*\}',
        body,
    )
    return bool(guard) and not re.search(
        r'FltGetStreamContext|FltLockUserBuffer|RbFltMapBuffer|rb_read_|rb_write_',
        body[:guard.start()],
    )


def main() -> int:
    fails = []
    if not MF.is_dir():
        print("[FAIL] src/minifilter directory missing")
        return 1

    # 1. Zero POOL_FLAG_PAGED in src/minifilter/
    for p in sorted(MF.glob("*.[ch]")):
        txt = c_source(p)
        if "POOL_FLAG_PAGED" in txt:
            fails.append(f"{p.name}: forbidden POOL_FLAG_PAGED")

    # 2. PAGING_IO must be unconditionally passed through in RbFltPreRead and RbFltPreWrite
    io_txt = c_source(MF / "rb_flt_io.c")
    for function in ("RbFltPreRead", "RbFltPreWrite"):
        if not has_paging_guard(io_txt, function):
            fails.append(f"rb_flt_io.c: paging passthrough missing in {function}")
    if "FltReadFile" not in io_txt or "FltWriteFile" not in io_txt:
        fails.append("rb_flt_io.c: must use FltReadFile/FltWriteFile to prevent reentrancy")
    if "ZwReadFile" in io_txt or "ZwWriteFile" in io_txt:
        fails.append("rb_flt_io.c: forbidden ZwReadFile/ZwWriteFile in data path")

    # 3. Prefetcher must use FltReadFile and respect LowMemActive
    pref_txt = c_source(MF / "rb_flt_pref.c")
    if "FltReadFile" not in pref_txt or "LowMemActive" not in pref_txt:
        fails.append("rb_flt_pref.c: missing FltReadFile or LowMemActive guard")

    # 4. Consistency callbacks must be registered in rb_flt_main.c
    main_txt = c_source(MF / "rb_flt_main.c")
    for op in (
        "IRP_MJ_CREATE",
        "IRP_MJ_READ",
        "IRP_MJ_WRITE",
        "IRP_MJ_FLUSH_BUFFERS",
        "IRP_MJ_SET_INFORMATION",
        "IRP_MJ_LOCK_CONTROL",
        "IRP_MJ_FILE_SYSTEM_CONTROL",
        "IRP_MJ_ACQUIRE_FOR_SECTION_SYNCHRONIZATION",
        "IRP_MJ_CLEANUP",
    ):
        if not re.search(rf'\{{\s*{op}\s*,', main_txt):
            fails.append(f"rb_flt_main.c: missing callback registration for {op}")

    # 5. Manifest targets.minifilter.sources must match RAMBlockCacheFlt.vcxproj ClCompile
    manifest = json.loads((ROOT / "build" / "sources.manifest.json").read_text(encoding="utf-8"))
    mf_srcs = manifest.get("targets", {}).get("minifilter", {}).get("sources", [])
    if not mf_srcs:
        fails.append("build/sources.manifest.json: targets.minifilter.sources missing")
    vcx = (MF / "RAMBlockCacheFlt.vcxproj").read_text(encoding="utf-8")
    vcx_srcs = [s.replace("\\", "/") for s in re.findall(r'<ClCompile\s+Include="([^"]+)"', vcx)]
    if mf_srcs != vcx_srcs:
        fails.append(f"minifilter source mismatch: manifest={mf_srcs} vs vcxproj={vcx_srcs}")

    if fails:
        for f in fails:
            print(f"[FAIL] {f}")
        return 1

    print(f"[PASS] check_v12_minifilter_contract: {len(mf_srcs)} sources, all invariants verified")
    return 0


if __name__ == "__main__":
    sys.exit(main())
