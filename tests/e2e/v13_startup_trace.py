"""Audit xperf DiskRead events by path, independent of the PDH whole-guest counter."""
from collections import Counter
import argparse
import json
import math
from pathlib import Path, PureWindowsPath
import re

PROFILE = "io.github.clash-verge-rev.clash-verge-rev"


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def classify(name):
    path = PureWindowsPath(name.strip().strip('"').lower())
    if path.name in ("clash-verge.exe", "verge-mihomo.exe"):
        return path.name
    if PROFILE in path.parts:
        return "verge_profile"
    if "edgewebview" in path.parts or path.name in ("webview2loader.dll", "msedgewebview2.exe"):
        return "webview_runtime"
    if not path.is_absolute():
        return "unresolved"
    return "other"


def intervals(tree, rows):
    processes = {}
    for line in tree.splitlines():
        match = re.fullmatch(r"\s*(\d+),\s*(\d+|MAX),\s*clash-verge\.exe\s+\(\s*(\d+)\)\s*",
                             line, re.IGNORECASE)
        if match:
            start, end, pid = match.groups()
            require(int(pid) not in processes, "Ambiguous process lifetime")
            processes[int(pid)] = (int(start), int(end) if end != "MAX" else math.inf)
    require(rows and len(rows) == len(processes), "Missing or unrelated Verge launch")
    windows = []
    previous = -1
    for row in rows:
        pid = row["main_pid"]
        start, end = processes[pid]
        duration = row["ui_ms"]
        resume = row["resume_ms"]
        require(0 <= resume < duration <= 60000, "Invalid startup timing")
        # Process creation occurs between the harness start and ResumeThread.
        # Include early hint I/O in the uncertainty band. Report the inner
        # interval separately and allow for rounding both samples to .01 ms.
        earliest = start - math.ceil(resume * 1000) - 11
        inner = start + math.floor((duration - resume) * 1000) - 11
        outer = start + math.ceil(duration * 1000) + 11
        require(previous < earliest <= start < inner <= outer < end, "Invalid or overlapping process window")
        windows.append((row["mode"], pid, earliest, start, inner, outer))
        previous = end
    return windows


def analyze(stats, tree, detail, rows):
    for field in ("Buffers", "Events"):
        loss = re.findall(rf"Total # Lost {field}\s*:\s*(\d+)", stats)
        require(loss == ["0"], "Trace incomplete or missing loss statistics")
    windows = intervals(tree, rows)
    require("IO Type" in detail and "IO Size" in detail and "Filename" in detail,
            "Missing xperf disk detail")
    reads = []
    for line in detail.splitlines():
        if not line.lstrip().startswith("DiskRead"):
            continue
        parts = line.split(",", 15)
        require(len(parts) == 16 and parts[0].strip() == "DiskRead", "Malformed disk read")
        start, end, size = int(parts[1]), int(parts[2]), int(parts[5], 16)
        require(0 <= start <= end and size > 0, "Invalid disk read timing or size")
        reads.append((start, end, size, classify(parts[-1])))
    require(reads, "No trace reads to check")
    results = []
    for mode, pid, earliest, start, inner, outer in windows:
        totals = Counter()
        counts = Counter()
        uncertain = Counter()
        for issued, finished, size, kind in reads:
            if start <= issued and finished <= inner:
                totals[kind] += size
                counts[kind] += 1
            elif earliest <= finished and issued <= outer:
                uncertain[kind] += size
        results.append(dict(mode=mode, main_pid=pid, read_bytes=dict(totals), read_ops=dict(counts),
                            boundary_bytes=dict(uncertain)))
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    root = parser.parse_args().directory
    try:
        samples = [json.loads(line) for line in (root / "runs/runs.jsonl").read_text(encoding="utf8").splitlines()]
        reports = [(root / f"{name}.txt").read_text(encoding="utf-8-sig")
                   for name in ("tracestats", "tree", "detail")]
        print(json.dumps(analyze(*reports, samples), indent=2))
    except (OSError, KeyError, TypeError, ValueError) as error:
        parser.exit(1, f"Invalid startup trace: {error}\n")
