"""Validate a finished V13 volume lab from its files, without loading a driver."""
import argparse
import hashlib
import json
from pathlib import Path
from random import Random
from statistics import median

# An independent expectation for the .5 fixture and the lab wire configuration.
SIZES = ((65536, 1), (4096, 1), (16384, 2))
SIZE = 512 * 1024
CONFIG = dict(version_budget=(128 << 32) | 0x0D000005, block_writeback=4096,
              l2_read=1 << 32, write_prefetch=0)


def require(ok, message):
    if not ok:
        raise ValueError(message)


def verify_control(control, rows):
    require(len(control) == 3 and len(rows) == 24, "Incomplete control or read journal")
    require(control[0] == rows[0] == {"config": CONFIG}, "Wrong driver configuration")
    reject = control[1]["writable_control"]
    require(control[1]["requests"] == 0 and reject.get("disk_rejected") == 1
            and reject.get("no_context") == 32 and not reject.get("admitted")
            and not reject.get("readonly_verified"), "Writable mount did not bypass all reads")
    require(control[2] == dict(replaced_block=32768, direct_reopen=True, buffered_reopen=True),
            "Missing replacement check")


def counters(stats):
    values = tuple(stats[k] for k in ("reads", "hits", "hit_bytes"))
    require(all(type(v) is int and v >= 0 for v in values) and values[1] <= values[0],
            "Invalid cumulative counters")
    return values


def verify_reads(rows, mode="attached", baseline=(0, 0, 0)):
    require(len(rows) == 24 and rows[0] == {"config": CONFIG}, "Incomplete trial or wrong driver")
    require(mode in ("attached", "detached"), "Unknown attachment mode")
    attached = mode == "attached"
    base_reads, base_hits, base_bytes = baseline
    reads = hits = hit_bytes = later_hits = later_reads = 0
    cases = []
    for index, (size, workers) in enumerate(SIZES):
        start = 1 + index * 7
        summary = rows[start + 6]
        count = SIZE * workers // size if attached else 0
        expected_hash = hashlib.sha256(Random(size).randbytes(SIZE)).hexdigest()
        require((summary["block"], summary["workers"], summary["verified_passes"]) == (size, workers, 6)
                and summary["sha256"] == expected_hash, f"Unexpected fixture or digest for {size}")
        reasons = summary["admission"]
        require(summary.get("mode", "attached") == mode, "Mismatched attachment mode")
        if attached:
            require(reasons.get("admitted") == reasons.get("readonly_verified") == 1
                    and not reasons.get("section_revoked"), f"Missing read-only verification for {size}")
        else:
            require(reasons == {}, "Admission activity during detached control")
        deltas = []
        for i, row in enumerate(rows[start:start+6], 1):
            stats, gauges = row["stats"], row["admission_snapshot"]
            require(row["block_bytes"] == size and row["pass_index"] == i, "Reordered pass")
            require(gauges["owned_pins_now"] == 0 and gauges["streams_now"] == int(attached)
                    and stats["dirty"] == 0, f"Unexpected state in {size} pass {i}")
            if not attached:
                require(stats["resident"] == 0 and gauges["fill_bytes_now"] == 0,
                        "Resident bytes or fills during detached control")
            raw_reads, raw_hits, raw_bytes = counters(stats)
            delta = raw_hits - base_hits - hits
            require(type(delta) is int and 0 <= delta <= count
                    and (i > 1 or workers > 1 or not delta), "Impossible hit count")
            reads += count
            hits += delta
            hit_bytes += size * delta
            require(raw_reads == base_reads + reads and raw_bytes == base_bytes + hit_bytes,
                    f"Inconsistent counters in {size} pass {i}")
            if i > 1:
                later_reads += count
                later_hits += delta
            deltas.append(delta)
        require(any(deltas[1:]) == attached and summary["fully_admitted_and_reused"] is attached
                and summary["hits_by_pass"] == deltas and summary["reads_by_pass"] == [count] * 6
                and summary["hits"] == sum(deltas) and summary["requests"] == count * 6
                and summary["hit_bytes"] == sum(deltas) * size, f"Inconsistent summary for {size}")
        times = summary["read_us_by_pass"]
        require(len(times) == 6 and all(type(t) in (float, int) and 0 < t < float("inf")
                                        for t in times), "Invalid pass times")
        cases.append(dict(block=size, workers=workers, hits_by_pass=deltas,
                          first_us=times[0], later_median_us=median(times[1:]), sum_us=sum(times)))
    require(all(rows[-2][k + "_after_close"] == 0
                for k in ("resident", "dirty", "streams", "fill", "owned_pins")), "Resources did not drain")
    require(rows[-1] == dict(verified=True, hits=hits), "Missing final read verification")
    return dict(reads=reads, hits=hits, hit_bytes=hit_bytes, later_hits=later_hits,
                later_reads=later_reads, cases=cases, drain_ms=rows[-2]["waited_ms"])


def verify(control, rows, result):
    verify_control(control, rows)
    report = verify_reads(rows)
    require(result["passed"] is True, "Lab did not finish successfully")
    require(type(result["cleanup"]) is bool, "Missing cleanup status")
    return dict(report, cleanup=result["cleanup"])


def load(directory):
    def read(name):
        return (directory / name).read_text(encoding="utf-8-sig")
    def lines(name):
        return [json.loads(line) for line in read(name).splitlines()]
    return verify(lines("control.jsonl"), lines("measurements.jsonl"), json.loads(read("result.json")))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    try:
        report = load(parser.parse_args().directory)
    except (KeyError, ValueError, OSError, TypeError, IndexError) as error:
        parser.exit(1, f"Invalid lab evidence: {error}\n")
    print(json.dumps(report, indent=2))
    # Preserve a distinct exit status for successful reads but incomplete cleanup.
    raise SystemExit(0 if report["cleanup"] else 2)
