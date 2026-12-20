"""Validate a prewarm plan and report paired starts. No Windows dependencies."""
import itertools
import json
import math
from statistics import median

DIRECT = "direct"
PREFIX = "prefetch"
LEARNED = "learned"
DEFERRED = "after_window"
COMPACT = "compact"
# Include both rotations and reversed rotations. Each mode visits each
# position twice, with each possible within-group predecessor equally often.
ORDERS = (
    (DIRECT, PREFIX, LEARNED),
    (PREFIX, LEARNED, DIRECT),
    (LEARNED, DIRECT, PREFIX),
    (LEARNED, PREFIX, DIRECT),
    (DIRECT, LEARNED, PREFIX),
    (PREFIX, DIRECT, LEARNED),
)
METRICS = ("window_ms", "ui_ms", "guest_read_bytes", "guest_read_ops")
DETAIL = ("resume_ms", "resume_to_window_ms", "window_to_ui_ms", "job_cpu_ms",
          "job_processes", "job_faults", "job_read_transfer", "job_read_ops")


def order(group, learned, deferred=False, compact=False):
    if compact and not learned:
        raise ValueError("Compact trials require an unrestricted learned control")
    if learned and deferred:
        raise ValueError("Choose a single third arm")
    if learned or deferred:
        arms = ORDERS[group % len(ORDERS)]
        if compact:
            return tuple(COMPACT if a == PREFIX else a for a in arms)
        return tuple(DEFERRED if a == LEARNED else a for a in arms) if deferred else arms
    return (DIRECT, PREFIX) if group % 2 == 0 else (PREFIX, DIRECT)


def file_identity(exe):
    st = exe.stat()
    return st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns


def worker_request(exe, size, budget, plan=None):
    body = {"path": str(exe)}
    total = min(size, budget)
    if plan is not None:
        if (not isinstance(plan, dict) or type(plan.get("pack_length")) is not int
                or plan["pack_length"] != size or not isinstance(plan.get("ranges"), list)
                or not plan["ranges"]):
            raise ValueError("Invalid image plan or changed executable size")
        total = end = 0
        for span in plan["ranges"]:
            if (not isinstance(span, list) or len(span) != 2
                    or any(type(x) is not int for x in span)):
                raise ValueError("Invalid image range")
            start, length = span
            if start < end or length < 1 or start + length > size:
                raise ValueError("Overlapping, unsorted or out-of-file range")
            end = start + length
            total += length
        if (total > budget or type(plan.get("requested_bytes")) is not int
                or total != plan["requested_bytes"]):
            raise ValueError("Mismatched image prefetch budget")
        body.update(size=size, ranges=plan["ranges"])
    line = json.dumps(body, ensure_ascii=False, separators=(",", ":")).encode("utf8")
    if len(line) >= 16 * 1024:
        raise ValueError("Worker protocol limit exceeded")
    return line, total


def verify_response(response, requested):
    if (not isinstance(response, dict) or response.get("ok") is not True
            or type(response.get("requested_bytes")) is not int
            or response["requested_bytes"] != requested
            or response.get("buffered_bytes") != 0
            or not isinstance(response.get("mapped_views"), int) or response["mapped_views"] < 1):
        raise RuntimeError(f"Worker did not submit the planned mapped ranges: {response}")


def summarize(rows, groups, learned, deferred=False, compact=False):
    """Abort on missing samples. Deltas are paired within the same group."""
    measured = [r for r in rows if r["mode"] not in ("init", "train")]
    expected = [(n + 1, arm) for n in range(groups) for arm in order(n, learned, deferred, compact)]
    if not groups or [(r["group"], r["mode"]) for r in measured] != expected:
        raise ValueError("Incomplete, reordered or duplicate trials")
    slots = {(r["group"], r["mode"]): r for r in measured}
    arms = order(0, learned, deferred, compact)
    metrics = {}
    detailed = any(k in r for r in measured for k in DETAIL)
    if detailed and not all(k in r for r in measured for k in DETAIL):
        raise ValueError("Incomplete phase or job metrics")
    for metric in METRICS + (DETAIL if detailed else ()):
        series = {arm: [slots[i, arm][metric] for i in range(1, groups + 1)] for arm in arms}
        if not all(type(v) in (int, float) and math.isfinite(v) and v >= 0
                   for values in series.values() for v in values):
            raise ValueError(f"Invalid metric {metric}")
        comparisons = {}
        for base, arm in itertools.combinations(arms, 2):
            delta = [round(b-a, 4) for a, b in zip(series[base], series[arm])]
            comparisons[f"{arm}_minus_{base}"] = {
                "median": round(median(delta), 4),
                "lower": sum(v < 0 for v in delta),
                "equal": delta.count(0),
                "deltas": delta,
            }
        metrics[metric] = {"median": {k: round(median(v), 4) for k, v in series.items()},
                           "paired": comparisons}
    report = {"groups": groups, "metrics": metrics}
    if any("sidecar" in r for r in measured):
        # Do not silently select successful launches. Keep a missing list,
        # and report paired deltas only for a fully observed cohort.
        missing, listener = [], {}
        for r in measured:
            sample = r.get("sidecar", {})
            value = sample.get("elapsed_ms", {}).get("mixed_listener")
            if sample.get("status") != "observed" or type(value) is not int or value < 0:
                missing.append([r["group"], r["mode"]])
            else:
                listener[r["group"], r["mode"]] = value
        extra = dict(observed=len(listener), missing=missing)
        if not missing:
            extra["deltas_ms"] = {
                arm: [listener[i, arm]-listener[i, DIRECT] for i in range(1, groups+1)]
                for arm in arms if arm != DIRECT
            }
        report["sidecar_listener"] = extra
    return report
