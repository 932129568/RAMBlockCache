"""Compare matched read passes on a single read-only lab mount."""
import argparse
import hashlib
import json
from pathlib import Path
from random import Random
from statistics import median

from v13_volume_report import CONFIG, SIZE, SIZES, require


def schedule():
    for pair in range(1, 5):
        for mode in (("detached", "attached") if pair % 2 else ("attached", "detached")):
            yield pair, mode


def summarize(trials):
    require([(i, m) for i, m, _ in trials] == list(schedule()), "Missing or reordered pair")
    times = {}
    for pair, mode, rows in trials:
        require(len(rows) == 24 and rows[0] == {"config": CONFIG}, "Incomplete trial or wrong driver")
        total_hits = 0
        for index, (size, workers) in enumerate(SIZES):
            pos = 1 + 7 * index
            row = rows[pos+6]
            expected = SIZE * workers // size
            require(row["mode"] == mode and row["block"] == size and row["workers"] == workers
                    and row["verified_passes"] == 6 and row["sha256"] ==
                    hashlib.sha256(Random(size).randbytes(SIZE)).hexdigest(), "Mismatched fixture")
            require(all(r["pass_index"] == i and r["block_bytes"] == size
                        and r["admission_snapshot"]["owned_pins_now"] == 0 and r["stats"]["dirty"] == 0
                        for i, r in enumerate(rows[pos:pos+6], 1)), "Invalid pass state")
            if mode == "detached":
                require(not row["admission"] and not row["requests"] and not row["hits"]
                        and row["reads_by_pass"] == [0]*6, "Control reached driver")
            else:
                require(row["fully_admitted_and_reused"] is True
                        and row["admission"].get("readonly_verified") == 1
                        and row["reads_by_pass"] == [expected]*6
                        and row["requests"] == expected*6 and any(row["hits_by_pass"][1:]),
                        "Incomplete admission or reuse")
            counts = row["hits_by_pass"]
            require(len(counts) == 6 and all(type(n) is int and 0 <= n <= expected for n in counts)
                    and row["hits"] == sum(counts) and row["hit_bytes"] == size*sum(counts),
                    "Invalid hit totals")
            total_hits += row["hits"]
            values = row["read_us_by_pass"]
            require(len(values) == 6 and all(0 < t < float("inf") for t in values), "Invalid timing")
            times[pair, mode, size] = (values[0], median(values[1:]), sum(values))
        require(all(rows[-2][k + "_after_close"] == 0
                    for k in ("resident", "dirty", "streams", "fill", "owned_pins")), "Incomplete drain")
        require(rows[-1] == dict(verified=True, hits=total_hits), "Missing verification")
    results = {}
    for size, _ in SIZES:
        result = {}
        for idx, metric in enumerate(("first_us", "repeat_median_us", "six_pass_sum_us")):
            base = [times[i, "detached", size][idx] for i in range(1, 5)]
            test = [times[i, "attached", size][idx] for i in range(1, 5)]
            delta = [round(t-b, 3) for b, t in zip(base, test)]
            result[metric] = dict(detached=round(median(base), 3), attached=round(median(test), 3),
                                  paired_delta=round(median(delta), 3), deltas=delta,
                                  faster_pairs=sum(d < 0 for d in delta))
        results[size] = result
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    root = parser.parse_args().directory
    trials = []
    for pair, mode in schedule():
        path = root / f"pair-{pair}-{mode}.jsonl"
        rows = [json.loads(line) for line in path.read_text(encoding="utf8").splitlines()]
        trials.append((pair, mode, rows))
    print(json.dumps(summarize(trials), indent=2))
