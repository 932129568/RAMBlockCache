#!/usr/bin/env python3
"""Gate: V12 FltMgr Minifilter safety, manifest parity, and consistency invariants."""
import json
import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MF = ROOT / "src" / "minifilter"


def c_source(path: Path) -> str:
    text = path.read_text(encoding="utf-8-sig")
    return re.sub(r'/\*.*?\*/|//[^\n]*', '', text, flags=re.S)


def c_function_body(source: str, function: str) -> str:
    match = re.search(rf'\b{function}\s*\([^;]*?\)\s*\{{(.*?)^\}}', source, re.S | re.M)
    return match.group(1) if match else ""


def has_paging_guard(source: str, function: str) -> bool:
    # The paging predicate must occur in the callback itself, before any buffer/cache work.
    body = c_function_body(source, function)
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


def has_cleanup_fast_path(source: str) -> bool:
    unbuffered = r'!FlagOn\s*\(\s*fileObject->Flags\s*,\s*FO_NO_INTERMEDIATE_BUFFERING\s*\)'
    admission = c_function_body(source, "RbFltPostCreate")
    if not re.search(
        unbuffered
        + r'[^{}]*\{\s*RbFltCountAdmission\s*\(\s*RbFltDiagOpenOptions\s*\)\s*;\s*'
        r'return\s+FLT_POSTOP_FINISHED_PROCESSING\s*;\s*\}.*?RbFltAdmitReadOnlyOpen\s*\(',
        admission,
        re.S,
    ):
        return False

    cleanup = c_function_body(source, "RbFltPreCleanup")
    lookup = re.search(r'\bFltGetStreamContext\s*\(', cleanup)
    if not lookup or not re.search(
        r'\bPFILE_OBJECT\s+fileObject\s*=\s*FltObjects->FileObject\s*;.*?'
        r'if\s*\(\s*!fileObject\s*\|\|\s*' + unbuffered
        + r'\s*\)\s*\{\s*return\s+FLT_PREOP_SUCCESS_NO_CALLBACK\s*;\s*\}',
        cleanup[:lookup.start()],
        re.S,
    ):
        return False

    return bool(re.search(
        r'FltGetStreamContext\s*\(\s*FltObjects->Instance\s*,\s*fileObject\s*,'
        r'\s*\(PFLT_CONTEXT\s*\*\)\s*&sctx\s*\)\s*\)\s*\)\s*\{\s*'
        r'if\s*\(\s*sctx->BackingFileObj\s*==\s*fileObject\s*\)\s*\{\s*'
        r'RbFltSetBypass\s*\(\s*sctx\s*,\s*RB_FLT_STREAM_BYPASS_CONCURRENT\s*\)\s*;\s*'
        r'FltDeleteContext\s*\(\s*sctx\s*\)\s*;\s*'
        r'RbFltReleaseBackingFile\s*\(\s*sctx\s*\)\s*;\s*\}\s*'
        r'FltReleaseContext\s*\(\s*sctx\s*\)\s*;\s*\}\s*'
        r'return\s+FLT_PREOP_SUCCESS_NO_CALLBACK\s*;\s*$',
        cleanup[lookup.start():],
    ))


def has_read_state_guard(source: str) -> bool:
    active = re.sub(r'\s+', '', c_function_body(source, "RbFltStreamActive"))
    eligible = re.sub(r'\s+', '', c_function_body(source, "RbFltReadEligible"))
    read = re.sub(r'\s+', '', c_function_body(source, "RbFltPreRead"))
    return (
        'returnReadAcquire(&g_RbFlt.Unloading)==0&&ReadAcquire(&g_RbFlt.LowMemActive)==0&&'
        'g_RbFlt.ReadEnabledDefault&&ReadAcquire(&sctx->State)==RB_FLT_STREAM_ACTIVE_CACHED;'
        in active
        and 'returnRbFltStreamActive(sctx)&&sctx->BackingFileObj==fileObject&&'
        '!FlagOn(fileObject->Flags,FO_CLEANUP_COMPLETE)&&sections&&'
        '!sections->DataSectionObject&&!sections->ImageSectionObject;' in eligible
        and 'if(!RbFltReadEligible(sctx,fileObject)||' in read
        and 'if(stage&&RbFltReadEligible(sctx,fileObject)&&'
        'rb_read_try_cache(sctx->Stream,(rb_u64)off,stage,(size_t)len)&&'
        'RbFltReadEligible(sctx,fileObject)){RtlCopyMemory(buffer,stage,len);' in read
        and 'if(stage&&RbFltReadEligible(sctx,fileObject)){fillLength=' in read
    )


def has_read_clock(source: str) -> bool:
    read = re.sub(r'\s+', '', c_function_body(source, 'RbFltPreRead'))
    observe = 'rb_engine_observe_time(g_RbFlt.Engine,KeQueryInterruptTime()/10000ULL);'
    return (read.count(observe) == 1
            and 0 <= read.find('RbFltMapReadBuffer(') < read.find(observe) < read.find('rb_read_try_cache('))


def has_atomic_revocation(io_source: str, ctx_source: str) -> bool:
    write = re.sub(r'\s+', '', c_function_body(io_source, "RbFltPreWrite"))
    section = re.sub(r'\s+', '', c_function_body(ctx_source, "RbFltPreAcquireSectionSync"))
    revoke = re.sub(r'\s+', '', c_function_body(ctx_source, "RbFltRevokeStreamCache"))
    bypass = re.sub(r'\s+', '', c_function_body(ctx_source, "RbFltSetBypass"))
    return (
        'RbFltRevokeStreamCache(FltObjects,RB_FLT_STREAM_BYPASS_CONCURRENT);'
        'returnFLT_PREOP_SUCCESS_NO_CALLBACK;' in write
        and 'if(Data->Iopb->Parameters.AcquireForSectionSynchronization.SyncType==SyncTypeCreateSection){'
        'RbFltRevokeStreamCache(FltObjects,RB_FLT_STREAM_BYPASS_MMAP);}' in section
        and 'NT_SUCCESS(FltGetStreamContext(FltObjects->Instance,FltObjects->FileObject,'
        '(PFLT_CONTEXT*)&sctx))){RbFltSetBypass(sctx,state);FltReleaseContext(sctx);' in revoke
        and 'if(InterlockedCompareExchange(&sctx->State,state,RB_FLT_STREAM_ACTIVE_CACHED)=='
        'RB_FLT_STREAM_ACTIVE_CACHED&&sctx->Stream){rb_stream_view_gen_bump(sctx->Stream);}' in bypass
    )


def check_sources(target: dict, vcx: str, fails: list) -> int:
    if target.get("workDir") != "src/minifilter" or target.get("vcxproj") != "src/minifilter/RAMBlockCacheFlt.vcxproj":
        fails.append("minifilter target must use the audited workDir and vcxproj")
    sources = target.get("sources")
    if not isinstance(sources, list) or not sources or not all(isinstance(s, str) for s in sources):
        fails.append("build/sources.manifest.json: targets.minifilter.sources missing or invalid")
        return 0
    sources = [s.replace("\\", "/") for s in sources]
    items = ET.fromstring(vcx).findall(".//{*}ClCompile[@Include]")
    project = [item.attrib["Include"].replace("\\", "/") for item in items]
    if sources != project:
        fails.append(f"minifilter source mismatch: manifest={sources} vs vcxproj={project}")
    # The kernel also compiles read_plan.c, outside core.engineSources.
    # Independent enumeration catches identical omissions in both build files.
    disk = set()
    for directory, prefix in ((MF, ""), (ROOT / "src" / "core", "../core/")):
        for path in directory.iterdir():
            if path.suffix.lower() != ".c":
                continue
            if not path.is_file() or path.resolve(strict=True) != path:
                fails.append(f"expected a regular in-tree source: {path}")
            disk.add(prefix + path.name)
    for source in sorted(disk - set(sources)):
        fails.append(f"minifilter source omitted from manifest: {source}")
    for source in sorted(set(sources) - disk):
        fails.append(f"unexpected minifilter source path: {source}")
    # Build-Minifilter uses a flat /Fo directory on Windows.
    objects = {}
    for source in sources:
        obj = Path(source).stem.casefold() + ".obj"
        if obj in objects:
            fails.append(f"minifilter object collision: {objects[obj]} and {source} -> {obj}")
        objects[obj] = source
    return len(sources)


def check_package_version(header: str, inf: str, port: str, fails: list) -> None:
    packed = re.findall(r"^[ \t]*#[ \t]*define[ \t]+RB_FLT_PACKAGE_VERSION[ \t]+"
                        r"0[xX]([0-9a-fA-F]{8})[uU]?[lL]?[ \t]*$", header, re.M)
    version = re.search(r"^\s*\[Version\]\s*$(.*?)(?=^\s*\[|\Z)", inf, re.I | re.M | re.S)
    drivers = re.findall(r"^\s*DriverVer\s*=\s*[^,\n]+,\s*(\d+\.\d+\.\d+\.\d+)\s*(?:;.*)?$",
                         version.group(1) if version else "", re.I | re.M)
    if len(packed) != 1 or drivers != [".".join(map(str, bytes.fromhex(packed[0])))]:
        fails.append(f"RB_FLT_PACKAGE_VERSION {packed} must match INF DriverVer {drivers}")
    config = re.search(r"case\s+RB_FLT_CMD_GET_CONFIG\s*:(.*?)\bbreak\s*;", port, re.S)
    values = re.findall(r"\breply\.u\.Config\.Version\s*=\s*([^;]+);", config.group(1) if config else "")
    if [v.strip() for v in values] != ["RB_FLT_PACKAGE_VERSION"]:
        fails.append("rb_flt_port.c: GET_CONFIG must report RB_FLT_PACKAGE_VERSION")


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
    if not has_read_state_guard(io_txt):
        fails.append("rb_flt_io.c: cache reads must acquire active state and recheck owner and section eligibility")
    if not has_read_clock(io_txt):
        fails.append("rb_flt_io.c: admitted reads must supply monotonic milliseconds before cache lookup")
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
    if not re.search(r'\{\s*IRP_MJ_CREATE\s*,\s*0\s*,\s*NULL\s*,\s*RbFltPostCreate\s*\}', main_txt):
        fails.append("rb_flt_main.c: open admission must only use the post-create callback")
    if not re.search(r'\{\s*IRP_MJ_READ\s*,\s*FLTFL_OPERATION_REGISTRATION_SKIP_PAGING_IO\s*,'
                     r'\s*RbFltPreRead\s*,\s*RbFltPostRead\s*\}', main_txt):
        fails.append("rb_flt_main.c: paging reads must bypass the Filter Manager read callbacks")
    if not re.search(r'\{\s*IRP_MJ_WRITE\s*,\s*FLTFL_OPERATION_REGISTRATION_SKIP_PAGING_IO\s*,'
                     r'\s*RbFltPreWrite\s*,\s*NULL\s*\}', main_txt):
        fails.append("rb_flt_main.c: paging writes must bypass callbacks and nonpaging writes must still revoke")
    if not re.search(r'\{\s*IRP_MJ_ACQUIRE_FOR_SECTION_SYNCHRONIZATION\s*,\s*0\s*,'
                     r'\s*RbFltPreAcquireSectionSync\s*,\s*NULL\s*\}', main_txt):
        fails.append("rb_flt_main.c: section creation must register its revocation callback")
    cached_flag = re.search(
        r'if\s*\(!enableTelemetry\)\s*\{\s*for\s*\([^}]*?MajorFunction\s*==\s*IRP_MJ_READ\)\s*\{'
        r'\s*callback->Flags\s*\|=\s*FLTFL_OPERATION_REGISTRATION_SKIP_CACHED_IO\s*;'
        r'\s*\}\s*\}\s*\}\s*st\s*=\s*FltRegisterFilter', main_txt, re.S)
    if not cached_flag or main_txt.count("FLTFL_OPERATION_REGISTRATION_SKIP_CACHED_IO") != 1:
        fails.append("rb_flt_main.c: only ordinary read registrations may skip cached reads")
    for op in (
        "IRP_MJ_CREATE",
        "IRP_MJ_READ",
        "IRP_MJ_WRITE",
        "IRP_MJ_FLUSH_BUFFERS",
        "IRP_MJ_SET_INFORMATION",
        "IRP_MJ_LOCK_CONTROL",
        "IRP_MJ_FILE_SYSTEM_CONTROL",
        "IRP_MJ_CLEANUP",
    ):
        if not re.search(rf'\{{\s*{op}\s*,', main_txt):
            fails.append(f"rb_flt_main.c: missing callback registration for {op}")

    ctx_txt = c_source(MF / "rb_flt_ctx.c")
    if not has_atomic_revocation(io_txt, ctx_txt):
        fails.append("V12 nonpaging writes and section creation must revoke active state atomically and bump its generation")
    if not has_cleanup_fast_path(ctx_txt):
        fails.append("rb_flt_ctx.c: buffered cleanup must bypass lookup and preserve unbuffered owner teardown")

    # 5. Manifest targets.minifilter.sources must match RAMBlockCacheFlt.vcxproj ClCompile
    manifest = json.loads((ROOT / "build" / "sources.manifest.json").read_text(encoding="utf-8"))
    vcx = (MF / "RAMBlockCacheFlt.vcxproj").read_text(encoding="utf-8")
    count = check_sources(manifest.get("targets", {}).get("minifilter", {}), vcx, fails)
    check_package_version(c_source(MF / "rb_flt_common.h"),
                          (MF / "RAMBlockCacheFlt.inf").read_text(encoding="utf-8-sig"),
                          c_source(MF / "rb_flt_port.c"), fails)

    if fails:
        for f in fails:
            print(f"[FAIL] {f}")
        return 1

    print(f"[PASS] check_v12_minifilter_contract: {count} sources, all invariants verified")
    return 0


if __name__ == "__main__":
    sys.exit(main())
