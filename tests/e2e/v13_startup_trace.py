"""Audit xperf DiskRead events by path, independent of the PDH whole-guest counter."""
from collections import Counter
from datetime import datetime
import argparse
import json
import math
from pathlib import Path, PureWindowsPath
import re

PROFILE = "io.github.clash-verge-rev.clash-verge-rev"
DATABASES = {"asn.mmdb", "country.mmdb", "geoip.dat", "geosite.dat"}
WARNING = re.compile(r"^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d{3})\] WARN Connection attempt \d+ failed:")
CORE_LINE = re.compile(r'^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\.\d{3})\].*? level=info msg="([^"]*)')
CORE_EVENTS = (("config_start", "Start initial configuration in progress"),
               ("config_done", "Initial configuration complete,"),
               ("api_pipe", "RESTful API pipe listening at:"),
               ("mixed_listener", "Mixed(http+socks) proxy listening at:"))


def require(ok, reason):
    if not ok:
        raise ValueError(reason)


def classify(name):
    path = PureWindowsPath(name.strip().strip('"').lower())
    if path.name in ("clash-verge.exe", "verge-mihomo.exe"):
        return path.name
    if path.name in DATABASES:
        if PROFILE in path.parts:
            return f"profile/{path.name}"
        if path.parent.name == "resources":
            return f"resources/{path.name}"
    if PROFILE in path.parts:
        return "verge_profile"
    if "edgewebview" in path.parts or path.name in ("webview2loader.dll", "msedgewebview2.exe"):
        return "webview_runtime"
    if not path.is_absolute():
        return "unresolved"
    return "other"


def issue_group(process, pid):
    """Keep xperf attribution separate from path classification and timing."""
    match = re.fullmatch(r"(.+?)\s+\(\s*(\d+)\)", process.strip().lower())
    if not match:
        return "unresolved"
    name, actual = match.groups()
    if int(actual) == pid and name == "clash-verge.exe":
        return "main"
    if name in {"verge-mihomo.exe", "rbprewarm.exe", "msedgewebview2.exe", "system", "msmpeng.exe"}:
        return name
    return "other"


def covered_us(spans):
    """Time during which one or more reads were in flight, without double counting."""
    total = right = 0
    for start, end in sorted(spans):
        total += max(0, end - max(start, right))
        right = max(right, end)
    return total


def sidecar_phases(lines, bounds):
    """Sidecar startup log milestones, never a connectivity or health check."""
    start, window, ui, stop = bounds
    if not start <= window <= ui <= stop:
        return {"status": "clock_change"}
    times = {}
    for line in lines:
        match = CORE_LINE.match(line)
        if not match:
            continue
        when = round(datetime.fromisoformat(match[1]).timestamp()*1000)
        if not start <= when <= stop:
            continue
        for name, prefix in CORE_EVENTS:
            if match[2].startswith(prefix):
                times.setdefault(name, when - start)
                break
    if not times:
        return {"status": "no_matching_lines"}
    if times.get("config_start", 0) > times.get("config_done", stop - start):
        return {"status": "clock_change"}
    result = dict(status="observed", elapsed_ms=times)
    if "mixed_listener" in times:
        result["listener_minus_ui_ms"] = times["mixed_listener"] - (ui - start)
    return result


def retry_phases(lines, bounds):
    """Classify only timestamped warnings. Never copy addresses or log payloads."""
    if not all(b >= a for a, b in zip(bounds, bounds[1:])):
        return {"status": "clock_change"}
    start, window, ui, stop = bounds
    offsets = []
    for line in lines:
        match = WARNING.match(line)
        if not match:
            continue
        stamp = datetime.fromisoformat(match[1])
        # Logs use local time with millisecond precision.
        when = round(stamp.timestamp()*1000)
        if start <= when <= stop:
            offsets.append(when - start)
    if not offsets:
        return {"status": "no_matching_lines"}
    counts = Counter()
    for offset in offsets:
        when = offset + start
        if min(abs(when - window), abs(when - ui)) <= 2:
            counts["boundary"] += 1
        elif when < window:
            counts["pre_window"] += 1
        elif when < ui:
            counts["window_to_ui"] += 1
        else:
            counts["after_ui"] += 1
    return dict(status="observed", first_ms=min(offsets), last_ms=max(offsets),
                span_ms=max(offsets)-min(offsets), count=len(offsets), phases=dict(counts))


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
        window = row["window_ms"]
        require(all(type(x) in (float, int) for x in (resume, window, duration))
                and 0 <= resume <= window <= duration <= 60000, "Invalid startup timing")
        # Process creation occurs between the harness start and ResumeThread.
        # Include early hint I/O in the uncertainty band. Report the inner
        # interval separately and allow for rounding both samples to .01 ms.
        earliest = start - math.ceil(resume * 1000) - 11
        before_window = start + math.floor((window - resume) * 1000) - 11
        after_window = start + math.ceil(window * 1000) + 11
        inner = start + math.floor((duration - resume) * 1000) - 11
        outer = start + math.ceil(duration * 1000) + 11
        require(previous < earliest <= start < inner <= outer < end, "Invalid or overlapping process window")
        windows.append((row["mode"], pid, earliest, start, before_window, after_window, inner, outer))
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
        reads.append((start, end, size, classify(parts[-1]), parts[13]))
    require(reads, "No trace reads to check")
    results = []
    for mode, pid, earliest, start, before_window, after_window, inner, outer in windows:
        totals = Counter()
        counts = Counter()
        uncertain = Counter()
        phase_bytes = {key: Counter() for key in ("pre_window", "window_boundary", "window_to_ui")}
        by_process = {}
        spans = []
        for issued, finished, size, kind, process in reads:
            if start <= issued and finished <= inner:
                totals[kind] += size
                counts[kind] += 1
                phase = ("pre_window" if finished <= before_window else
                         "window_to_ui" if issued >= after_window else "window_boundary")
                phase_bytes[phase][kind] += size
                by_process.setdefault(issue_group(process, pid), Counter())[kind] += size
                spans.append((issued, finished))
            elif earliest <= finished and issued <= outer:
                uncertain[kind] += size
        results.append(dict(mode=mode, main_pid=pid, read_bytes=dict(totals), read_ops=dict(counts),
                            boundary_bytes=dict(uncertain), phase_bytes=phase_bytes,
                            xperf_process_bytes=by_process, read_in_flight_us=covered_us(spans)))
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
