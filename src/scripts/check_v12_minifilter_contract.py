#!/usr/bin/env python3
"""Gate: V12 FltMgr Minifilter safety, manifest parity, and consistency invariants."""
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MF = ROOT / "src" / "minifilter"


def main() -> int:
    fails = []
    if not MF.is_dir():
        print("[FAIL] src/minifilter directory missing")
        return 1

    # 1. Zero POOL_FLAG_PAGED in src/minifilter/
    for p in sorted(MF.glob("*.[ch]")):
        txt = p.read_text(encoding="utf-8")
        if "POOL_FLAG_PAGED" in txt:
            fails.append(f"{p.name}: forbidden POOL_FLAG_PAGED")

    # 2. PAGING_IO must be unconditionally passed through in RbFltPreRead and RbFltPreWrite
    io_txt = (MF / "rb_flt_io.c").read_text(encoding="utf-8")
    if io_txt.count("FLTFL_CALLBACK_DATA_PAGING_IO") < 2:
        fails.append("rb_flt_io.c: PAGING_IO guard missing in PreRead or PreWrite")
    if "FltReadFile" not in io_txt or "FltWriteFile" not in io_txt:
        fails.append("rb_flt_io.c: must use FltReadFile/FltWriteFile to prevent reentrancy")
    if "ZwReadFile" in io_txt or "ZwWriteFile" in io_txt:
        fails.append("rb_flt_io.c: forbidden ZwReadFile/ZwWriteFile in data path")

    # 3. Prefetcher must use FltReadFile and respect LowMemActive
    pref_txt = (MF / "rb_flt_pref.c").read_text(encoding="utf-8")
    if "FltReadFile" not in pref_txt or "LowMemActive" not in pref_txt:
        fails.append("rb_flt_pref.c: missing FltReadFile or LowMemActive guard")

    # 4. Consistency callbacks must be registered in rb_flt_main.c
    main_txt = (MF / "rb_flt_main.c").read_text(encoding="utf-8")
    for op in (
        "IRP_MJ_CREATE",
        "IRP_MJ_READ",
        "IRP_MJ_WRITE",
        "IRP_MJ_FLUSH_BUFFERS",
        "IRP_MJ_SET_INFORMATION",
        "IRP_MJ_FILE_SYSTEM_CONTROL",
        "IRP_MJ_ACQUIRE_FOR_SECTION_SYNCHRONIZATION",
        "IRP_MJ_CLEANUP",
    ):
        if op not in main_txt:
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
