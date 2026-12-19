#!/usr/bin/env python3
"""Compare Windows Git prefetch strategies using a verified Git pack."""

import argparse
from contextlib import contextmanager
import ctypes
from ctypes import wintypes
import hashlib
import json
import math
import mmap
import os
from pathlib import Path
import statistics
import subprocess
import sys
import time
import uuid


ORDERS = (
    ("none", "exact", "placebo"),
    ("exact", "placebo", "none"),
    ("placebo", "none", "exact"),
    ("placebo", "exact", "none"),
    ("none", "placebo", "exact"),
    ("exact", "none", "placebo"),
)
ORDERS_WITH_DIRECT = (
    ("direct", "none", "placebo", "exact"),
    ("none", "exact", "direct", "placebo"),
    ("exact", "placebo", "none", "direct"),
    ("placebo", "direct", "exact", "none"),
)
LAUNCHER_MODES = {
    "direct": "direct",
    "none": "native_none",
    "placebo": "native_exact",
    "exact": "python_exact",
}
ORDERS_WITH_NATIVE = tuple(tuple(LAUNCHER_MODES[mode] for mode in order)
                           for order in ORDERS_WITH_DIRECT)
MIB = 1024 * 1024
SECTOR_ALIGNMENT = 65536


@contextmanager
def record_io(output, enabled):
    if not enabled:
        yield
        return

    executable = Path(os.environ["SystemRoot"]) / "System32" / "wpr.exe"
    instance = "RBCGit" + uuid.uuid4().hex[:12]

    def wpr(*arguments):
        with (output / "wpr.log").open("ab") as log:
            result = subprocess.run([executable, *arguments, "-instancename", instance],
                                    stdout=log, stderr=subprocess.STDOUT, timeout=45, check=False)
        return result.returncode

    if wpr("-start", "FileIO", "-start", "DiskIO"):
        raise OSError(f"WPR failed to start. See {output / 'wpr.log'}")
    stopped = False
    try:
        yield
        stopped = wpr("-stop", str(output / "first-open.etl"), "-skipPdbGen") == 0
        if not stopped:
            raise OSError(f"WPR failed to save the disk and file trace. See {output / 'wpr.log'}")
    finally:
        if not stopped:
            wpr("-cancel")


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def write_json(path, value):
    with path.open("x", encoding="utf-8") as target:
        json.dump(value, target, indent=2)
        target.write("\n")


def digest_file(path):
    with path.open("rb") as source:
        return hashlib.file_digest(source, "sha256").hexdigest()


def copy_first_open_fixture(pack, index, commit, orders, root, fingerprints):
    """Write separate copies using unbuffered, write-through Windows handles."""
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    create_file, write = kernel.CreateFileW, kernel.WriteFile
    create_file.argtypes = (wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
                            wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE)
    create_file.restype = wintypes.HANDLE
    write.argtypes = (wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD,
                      ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p)
    write.restype = wintypes.BOOL
    flush, close = kernel.FlushFileBuffers, kernel.CloseHandle
    flush.argtypes = close.argtypes = (wintypes.HANDLE,)
    flush.restype = close.restype = wintypes.BOOL

    copies = {}
    for number, order in enumerate(orders, 1):
        for mode in order:
            repo = root / f"round-{number:02d}-{mode}.git"
            (repo / "objects" / "pack").mkdir(parents=True)
            (repo / "refs").mkdir()
            (repo / "HEAD").write_text(commit + "\n", encoding="ascii")
            (repo / "config").write_text("[core]\n\tbare = true\n\trepositoryformatversion = 0\n",
                                         encoding="ascii")
            copies[number, mode] = repo

    for source in (pack, index):
        if source.stat().st_size > 32 * MIB:
            raise ValueError(f"first-open fixture exceeds 32 MiB for {source.name}")
        data = source.read_bytes()
        if hashlib.sha256(data).hexdigest() != fingerprints[source.name]:
            raise ValueError(f"pack fixture changed during preparation: {source.name}")
        padded_size = (len(data) + SECTOR_ALIGNMENT - 1) // SECTOR_ALIGNMENT * SECTOR_ALIGNMENT
        buffer = ctypes.create_string_buffer(padded_size + SECTOR_ALIGNMENT - 1)
        address = (ctypes.addressof(buffer) + SECTOR_ALIGNMENT - 1) & -SECTOR_ALIGNMENT
        ctypes.memmove(address, data, len(data))
        for repo in copies.values():
            dest = repo / "objects" / "pack" / source.name
            # GENERIC_WRITE, CREATE_NEW, FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH.
            handle = create_file(str(dest), 0x40000000, 0, None, 1, 0xA0000000, None)
            if handle == ctypes.c_void_p(-1).value:
                raise ctypes.WinError(ctypes.get_last_error())
            try:
                length = wintypes.DWORD()
                if not write(handle, address, padded_size, ctypes.byref(length), None):
                    raise ctypes.WinError(ctypes.get_last_error())
                if length.value != padded_size:
                    raise OSError(f"short write preparing {dest}")
                if not flush(handle):
                    raise ctypes.WinError(ctypes.get_last_error())
            finally:
                close(handle)
            os.truncate(dest, len(data))
    return copies


def helper_metadata(path):
    path = path.resolve(strict=True)
    kinds = {".py": "python", ".exe": "native"}
    kind = kinds.get(path.suffix.lower())
    if kind is None or not path.is_file():
        raise ValueError(f"expected an existing .py or .exe helper: {path}")
    return {"path": str(path), "sha256": digest_file(path), "kind": kind}


def unplanned_ranges(ranges, size):
    free = []
    end = 0
    for offset, length in ranges:
        if offset < end or length <= 0 or offset + length > size:
            raise ValueError("exact ranges must be positive, disjoint and in the pack")
        free.append((end, offset))
        end = offset + length
    free.append((end, size))
    return free


def make_placebo(ranges, size, alignment):
    """Preserve every extent's length and alignment without using planned bytes."""
    free = unplanned_ranges(ranges, size)
    matched = []
    for offset, length in sorted(ranges, key=lambda item: -item[1]):
        for index, (start, end) in enumerate(free):
            aligned_start = start + (offset - start) % alignment
            if aligned_start + length <= end:
                matched.append((aligned_start, length))
                free[index:index + 1] = [(start, aligned_start),
                                         (aligned_start + length, end)]
                break
        else:
            raise ValueError("no matching disjoint placebo found for every extent")
    return sorted(matched)


def measure_command(command, expected_output, label):
    start = time.perf_counter()
    process = subprocess.run(command, capture_output=True, timeout=30, check=False)
    wall_ms = (time.perf_counter() - start) * 1000
    if process.returncode:
        message = process.stderr.decode(errors="replace").strip()
        raise ValueError(f"{label}: command returned {process.returncode}: {message}")
    if hashlib.sha256(process.stdout).hexdigest() != expected_output:
        raise ValueError(f"{label}: Git stdout digest did not match the fixture")
    return {
        "wall_ms": wall_ms,
        "stdout_sha256": expected_output,
        "stdout_lines": len(process.stdout.splitlines()),
        "stderr_bytes": len(process.stderr),
    }


def measure(args, round_number, mode, pack, index, git_command, plan_path, budget,
            expected_bytes, helper):
    row = {"round": round_number, "mode": mode}
    label = f"round-{round_number:02d}-{mode}"
    if mode == "direct":
        row.update(measure_command(git_command, args.expected_output, label))
        return row

    report_path = args.output / f"{label}.json"
    options = ["--range-plan", str(plan_path)] if plan_path else ["--no-prefetch"]
    launcher = [sys.executable, helper["path"]] if helper["kind"] == "python" else [helper["path"]]
    command = [*launcher, str(pack), str(index),
               "--budget-mib", str(budget), "--report-json", str(report_path),
               *options, "--run", *git_command]
    row.update(measure_command(command, args.expected_output, label))

    report = read_json(report_path)
    if "prefetch_error" in report or report["application"]["exit_code"] != 0:
        raise ValueError(f"{report_path.name}: prefetch or Git failed")
    if report["prefetch_enabled"] is not bool(plan_path) or report["budget_bytes"] != budget * MIB:
        raise ValueError(f"{report_path.name}: unexpected prefetch setting")
    actual_bytes = [entry["requested_bytes"] for entry in report["files"]]
    if report.get("buffered_bytes", 0) or any(entry.get("buffered_bytes", 0) for entry in report["files"]):
        raise ValueError(f"{report_path.name}: the regular-file comparison used buffered fallback")
    if actual_bytes != expected_bytes or report["requested_bytes"] != sum(expected_bytes):
        raise ValueError(f"{report_path.name}: unexpected file requests or byte budget")
    if expected_bytes and [Path(entry["path"]).resolve() for entry in report["files"]] != [pack, index]:
        raise ValueError(f"{report_path.name}: unexpected pack or index")
    mapped_views = [entry["mapped_views"] for entry in report["files"]]
    if any(type(count) is not int or count <= 0 for count in mapped_views):
        raise ValueError(f"{report_path.name}: unexpected mapped view count")
    values = (row["wall_ms"], report["application"]["total_ms"], report["application"]["elapsed_ms"],
              report["elapsed_ms"])
    if any(not math.isfinite(value) or value < 0 for value in values):
        raise ValueError(f"{report_path.name}: invalid timing")
    return {
        **row,
        "helper_total_ms": report["application"]["total_ms"],
        "git_ms": report["application"]["elapsed_ms"],
        "prefetch_ms": report["elapsed_ms"],
        "bytes_requested": report["requested_bytes"],
        "mapped_views": mapped_views,
        "helper_report": report_path.name,
        "helper": helper,
    }


def run(args):
    args.output = args.output.resolve()
    helper = helper_metadata(args.helper)
    native = helper_metadata(args.compare_native) if args.compare_native else None
    if native and (helper["kind"] != "python" or native["kind"] != "native"):
        raise ValueError("--compare-native requires a Python --helper and a native .exe")
    fixture = read_json(args.fixture)
    plan = read_json(args.plan)
    name = plan["pack"]
    if not name.startswith("pack-") or not name.endswith(".pack") or Path(name).name != name:
        raise ValueError("expected a single Git pack filename in the plan")
    pack = (args.git_dir / "objects" / "pack" / name).resolve(strict=True)
    index = pack.with_suffix(".idx").resolve(strict=True)
    size = pack.stat().st_size
    if plan["pack_length"] != size or plan["pack_sha256"] != fixture["object_hashes"][pack.name]:
        raise ValueError("range plan identity differs from the supplied Git fixture")
    verified = {path.name: digest_file(path) for path in (pack, index)}
    if any(fixture["object_hashes"][filename] != value for filename, value in verified.items()):
        raise ValueError("an actual pack or index digest differs from the supplied Git fixture")

    exact = sorted(tuple(entry) for entry in plan["ranges"])
    if not exact or any(len(entry) != 2 or any(type(n) is not int for n in entry)
                        for entry in exact):
        raise ValueError("expected positive integer offsets and lengths in the range plan")
    if native:
        unplanned_ranges(exact, size)
        planned_ranges = {"exact": exact}
        plans_for_mode = {"python_exact": "exact", "native_exact": "exact"}
        helpers = {"python_exact": helper, "native_exact": native, "native_none": native}
    else:
        planned_ranges = {"exact": exact, "placebo": make_placebo(exact, size, mmap.ALLOCATIONGRANULARITY)}
        plans_for_mode = {"exact": "exact", "placebo": "placebo"}
        helpers = {mode: helper for mode in ("none", "exact", "placebo")}
    pack_bytes = sum(length for _, length in exact)
    if "candidate_bytes" in plan and pack_bytes != plan["candidate_bytes"]:
        raise ValueError("planned pack byte total does not match its ranges")
    index_bytes = index.stat().st_size
    budget = (pack_bytes + index_bytes + MIB - 1) // MIB
    git_command = [args.git, f"--git-dir={args.git_dir.resolve()}", "--no-optional-locks",
                   "-c", "color.grep=false", "grep", "-n", "-I", "-e", args.query,
                   fixture["commit"], "--", "src", "tests", "build"]
    args.expected_output = args.expected_output or fixture["git_output_sha256"]
    if len(args.expected_output) != 64 or any(ch not in "0123456789abcdef"
                                              for ch in args.expected_output):
        raise ValueError("expected a lowercase SHA-256 digest of the Git stdout")
    args.output.mkdir()
    plans = {name: args.output / f"{name}-plan.json" for name in planned_ranges}
    for name, ranges in planned_ranges.items():
        write_json(plans[name], {**plan, "ranges": ranges})

    trials = []
    pairs = []
    orders = ORDERS_WITH_NATIVE if native else (
        ORDERS_WITH_DIRECT if args.include_direct else ORDERS[:args.rounds])
    first_open = (copy_first_open_fixture(pack, index, fixture["commit"], orders, args.output, verified)
                  if args.first_open else {})
    left, right = ("python_exact", "native_exact") if native else ("exact", "placebo")
    if native:
        contrasts = (("native_exact", "python_exact"), ("native_exact", "native_none"),
                     ("python_exact", "direct"), ("native_exact", "direct"), ("native_none", "direct"))
    else:
        contrasts = (("exact", "none"), ("exact", "placebo"))
        if args.include_direct:
            contrasts += (("none", "direct"), ("exact", "direct"))
    with record_io(args.output, args.record_io):
        for round_number, order in enumerate(orders, 1):
            rows = {}
            for mode in order:
                repo = first_open.get((round_number, mode))
                case_pack, case_index, case_command = pack, index, git_command
                if repo is not None:
                    objects = repo / "objects" / "pack"
                    case_pack, case_index = objects / pack.name, objects / index.name
                    case_command = [git_command[0], f"--git-dir={repo}", *git_command[2:]]
                row = measure(args, round_number, mode, case_pack, case_index, case_command,
                              plans.get(plans_for_mode.get(mode)), budget,
                              [pack_bytes, index_bytes] if mode in plans_for_mode else [],
                              helpers.get(mode))
                rows[mode] = {**row, "git_dir": str(repo or args.git_dir.resolve())}
            if rows[left]["mapped_views"] != rows[right]["mapped_views"]:
                raise ValueError(f"round {round_number}: {left} and {right} mapped different view counts")
            trials.extend(rows.values())
            pair = {"round": round_number, "order": order}
            for first, second in contrasts:
                pair[f"{first}_minus_{second}_wall_ms"] = rows[first]["wall_ms"] - rows[second]["wall_ms"]
            pairs.append(pair)

    for launcher in (helper, native):
        if launcher and digest_file(Path(launcher["path"])) != launcher["sha256"]:
            raise ValueError(f"launcher changed during the comparison: {launcher['path']}")

    timing_keys = ("wall_ms", "helper_total_ms", "git_ms", "prefetch_ms")
    summary = {
        mode: {key: statistics.median(row[key] for row in trials if row["mode"] == mode)
               for key in (("wall_ms",) if mode == "direct" else timing_keys)}
        for mode in orders[0]
    }
    report = {
        "sample": ("separate copies written without buffered I/O; cache residency requires I/O evidence"
                   if first_open else "already warm or pre-read for verification; no disk-cold claim"),
        "disk_trace": "first-open.etl" if args.record_io else None,
        "attribution": "Windows PrefetchVirtualMemory only; driver state not varied or measured",
        "git_command": git_command,
        "helper": helper["path"],
        "helper_sha256": helper["sha256"],
        "helpers_by_mode": helpers,
        "verified_files": verified,
        "input_plan_sha256": digest_file(args.plan),
        "pack_prefetch_bytes_per_treatment": pack_bytes,
        "index_prefetch_bytes_per_treatment": index_bytes,
        "expected_stdout_sha256": args.expected_output,
        "rounds": args.rounds,
        "direct_git_control": args.include_direct or bool(native),
        "median_ms": summary,
        "paired_deltas": pairs,
        "trials": trials,
    }
    path = args.output / "summary.json"
    write_json(path, report)
    print(path.resolve())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--git", default="git")
    parser.add_argument("--git-dir", required=True, type=Path)
    parser.add_argument("--fixture", required=True, type=Path)
    parser.add_argument("--plan", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path, help="new directory for reports")
    parser.add_argument("--first-open", action="store_true",
                        help="write one independent object store per trial for first-open measurement")
    parser.add_argument("--record-io", action="store_true",
                        help="record FileIO and DiskIO with WPR during the first-open trials")
    parser.add_argument("--rounds", type=int, choices=(3, 4, 6),
                        help="default: 3, or 4 with --include-direct or --compare-native")
    comparison = parser.add_mutually_exclusive_group()
    comparison.add_argument("--include-direct", action="store_true",
                        help="add a direct Git launch in four balanced rounds")
    comparison.add_argument("--compare-native", type=Path, metavar="EXE",
                            help="compare Python exact prefetch with native exact, native none and direct Git")
    parser.add_argument("--query", default="RAMBlockCache")
    parser.add_argument("--expected-output", help="Git stdout SHA-256, for an alternate query")
    parser.add_argument("--helper", type=Path,
                        default=Path(__file__).resolve().parents[2] / "src/scripts/v12_app_prewarm.py")
    args = parser.parse_args()
    if os.name != "nt":
        parser.error("the prefetch comparison requires Windows")
    if args.record_io and not args.first_open:
        parser.error("--record-io requires --first-open")
    if args.record_io and not ctypes.windll.shell32.IsUserAnAdmin():
        parser.error("--record-io requires an elevated Windows session")
    four_conditions = args.include_direct or args.compare_native is not None
    if args.rounds is None:
        args.rounds = 4 if four_conditions else 3
    if (args.rounds == 4) != four_conditions:
        parser.error("use four rounds with --include-direct or --compare-native, otherwise use three or six")
    try:
        run(args)
    except (OSError, ValueError, KeyError, TypeError, subprocess.TimeoutExpired) as error:
        parser.exit(1, f"comparison failed: {error}\n")


if __name__ == "__main__":
    main()
