"""Summarize guest pack and index disk reads in a Git first-open WPR recording."""

import argparse
from collections import Counter
import json
import os
from pathlib import Path, PureWindowsPath
import re
import statistics
import subprocess
import sys


def process_windows(process_text, repositories):
    windows = {repo: [] for repo in repositories}
    pattern = re.compile(r'(?:"--git-dir=([^"]+)"|--git-dir=(?:"([^"]+)"|(.+?)))\s+--no-optional-locks')
    for line in process_text.splitlines():
        fields = line.split(",", 8)
        if len(fields) != 9 or not re.fullmatch(r"git\.exe \(\s*\d+\)", fields[4].strip(), re.I):
            continue
        match = pattern.search(fields[8])
        if match:
            path = PureWindowsPath(next(group for group in match.groups() if group is not None))
            if path in windows:
                begin, end = int(fields[0]), int(fields[1])
                if begin < end:
                    windows[path].append((begin, end))
    if any(not spans for spans in windows.values()):
        raise ValueError("trace is missing Git process intervals for some first-open copies")
    return {repo: (min(start for start, _ in spans), max(end for _, end in spans))
            for repo, spans in windows.items()}


def disk_samples(out, windows):
    samples = {repo: {"bytes": Counter(), "reads": Counter(), "process_bytes": Counter()}
               for repo in windows}
    for line in out.splitlines():
        if not line.lstrip().startswith("DiskRead,"):
            continue
        fields = line.split(",", 15)
        if len(fields) != 16:
            raise ValueError("unexpected xperf DiskRead record")
        path = PureWindowsPath(fields[-1].strip().strip('"'))
        if path.suffix not in {".pack", ".idx"} or path.parent.name.lower() != "pack":
            continue
        repo = path.parents[2]
        if repo not in samples:
            continue
        start, end = int(fields[1]), int(fields[2])
        app_start, app_end = windows[repo]
        phase = "before" if end <= app_start else "after" if start >= app_end else "during"
        amount = int(fields[5], 16)
        process = fields[13].strip().rsplit(" (", 1)[0]
        samples[repo]["bytes"][phase] += amount
        samples[repo]["reads"][phase] += 1
        samples[repo]["process_bytes"][process] += amount
    return samples


def run(root, xperf):
    study = json.loads((root / "summary.json").read_text(encoding="utf-8-sig"))
    trace = (root / study["disk_trace"]).resolve(strict=True)
    rows = study["trials"]
    copies = {PureWindowsPath(row["git_dir"]) for row in rows}
    if len(copies) != len(rows) or any(copy.parent != PureWindowsPath(root) for copy in copies):
        raise ValueError("expected one independently prepared repository per trial")

    def analyze(*action):
        return subprocess.check_output([xperf, "-i", trace, "-a", *action], text=True,
                                       errors="replace", timeout=60)

    stats = analyze("tracestats", "-timespan", "actual")
    if any(not re.search(rf"^Total # Lost {item}\s*:\s*0\s*$", stats, re.M)
           for item in ("Buffers", "Events")):
        raise ValueError("trace did not report zero lost events and buffers")
    windows = process_windows(analyze("process", "-withcmdline"), copies)
    samples = disk_samples(analyze("diskio", "-detail"), windows)
    output = []
    for row in rows:
        repo = PureWindowsPath(row["git_dir"])
        disk = samples[repo]
        output.append({
            "repository": repo.name,
            "mode": row["mode"],
            "round": row["round"],
            "git_interval_us": windows[repo],
            "wall_ms": row["wall_ms"],
            "bytes": {phase: disk["bytes"][phase] for phase in ("before", "during", "after")},
            "reads": {phase: disk["reads"][phase] for phase in ("before", "during", "after")},
            "process_bytes": dict(disk["process_bytes"]),
            "total_bytes": sum(disk["bytes"].values()),
        })
    if not any(row["total_bytes"] > 0 for row in output if row["mode"] == "direct"):
        raise ValueError("the direct Git controls did not show any pack or index guest disk reads")
    summary = {}
    for mode in study["median_ms"]:
        group = [row for row in output if row["mode"] == mode]
        summary[mode] = {
            "samples": len(group),
            "median_bytes": {phase: statistics.median(row["bytes"][phase] for row in group)
                             for phase in ("before", "during", "after")},
            "median_total_bytes": statistics.median(row["total_bytes"] for row in group),
            "median_wall_ms": statistics.median(row["wall_ms"] for row in group),
        }
    destination = root / "guest-disk-summary.json"
    with destination.open("x", encoding="utf-8") as report:
        json.dump({"trace": trace.name, "lost_events": 0, "lost_buffers": 0, "median": summary,
                   "trials": output}, report, indent=2)
    print(json.dumps({"summary": str(destination), "groups": summary}, indent=2))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("result", type=Path)
    cli.add_argument("--xperf", type=Path, default=Path(os.environ.get("ProgramFiles(x86)", "")) /
                     "Windows Kits/10/Windows Performance Toolkit/xperf.exe")
    args = cli.parse_args()
    try:
        run(args.result.resolve(strict=True), args.xperf.resolve(strict=True))
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        sys.exit(f"trace analysis failed: {error}")
