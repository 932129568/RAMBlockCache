"""Compare matched read passes on a single read-only lab mount."""
import argparse
import json
from pathlib import Path
from statistics import median

from v13_volume_report import SIZES, counters, require, verify_control, verify_reads

TAR_DIGEST = "477c8b7d188cc9cf4bd8de24fdb8d28b723af4242be7e9518f32010e7e32c79c"


def schedule():
    for pair in range(1, 5):
        for mode in (("detached", "attached") if pair % 2 else ("attached", "detached")):
            yield pair, mode


def paired(base, test):
    delta = [round(t-b, 3) for b, t in zip(base, test)]
    return dict(detached=round(median(base), 3), attached=round(median(test), 3),
                paired_delta=round(median(delta), 3), deltas=delta,
                faster_pairs=sum(d < 0 for d in delta))


def summarize(trials, initial, tar=False):
    require([(i, m) for i, m, _ in trials] == list(schedule()), "Missing or reordered pair")
    report = verify_reads(initial)
    expected = (report["reads"], report["hits"], report["hit_bytes"])
    finished = 0
    fixture = None
    times = {}
    archive_times = {}
    observations = []
    for pair, mode, rows in trials:
        require(len(rows) == 26, "Missing trial boundary or measurement")
        begin, end = rows[1], rows[-1]
        require(begin["pair"] == pair and begin["mode"] == mode, "Mislabeled trial")
        if fixture is None:
            fixture = begin["fixture_id"]
        require(fixture and fixture == begin["fixture_id"], "Changed fixture within comparison")
        require(type(begin["started_ns"]) is int and type(end["finished_ns"]) is int
                and finished < begin["started_ns"] < end["finished_ns"], "Trials overlapped or ran out of order")
        finished = end["finished_ns"]
        before, after = begin["baseline"], end["final"]
        require(counters(before) == expected, "Counter reset or unrelated reads between trials")
        require(not any(s[k] for s in (before, after) for k in ("dirty", "resident")),
                "Cache not empty at trial boundary")
        report = verify_reads(rows[:1] + rows[2:-1], mode, expected)
        expected = tuple(n + report[k] for n, k in zip(expected, ("reads", "hits", "hit_bytes")))
        require(counters(after) == expected, "Unexpected reads after final pass")
        sample = end.get("tar")
        require((sample is not None) == tar, "Missing or unexpected tar trial")
        if tar:
            require(sample["size"] == 524288 and sample["sha256"] == TAR_DIGEST
                    and type(sample["elapsed_ns"]) is int and sample["elapsed_ns"] > 0,
                    "Invalid archive output or timing")
            require(counters(sample["before"]) == expected, "Counter drift before tar")
            observed = counters(sample["after"])
            requests, hits, hit_bytes = (b-a for a, b in zip(expected, observed))
            require(0 <= hits <= requests and 0 <= hit_bytes <= hits*65536
                    and bool(hits) == bool(hit_bytes), "Invalid tar counters")
            require(not any(s[k] for s in (sample["before"], sample["after"]) for k in ("resident", "dirty")),
                    "Unexpected cache occupancy during tar trial")
            if mode == "detached":
                require(not requests and not sample["admission"], "Control reached driver during tar")
            archive_times[pair, mode] = sample["elapsed_ns"] / 1000
            observations.append(dict(pair=pair, mode=mode, reads=requests, hits=hits,
                                     hit_bytes=hit_bytes, admission=sample["admission"]))
            expected = observed
        for case in report["cases"]:
            times[pair, mode, case["block"]] = (case["first_us"], case["later_median_us"], case["sum_us"])
    results = {}
    for size, _ in SIZES:
        result = {}
        for idx, metric in enumerate(("first_us", "repeat_median_us", "six_pass_sum_us")):
            base = [times[i, "detached", size][idx] for i in range(1, 5)]
            test = [times[i, "attached", size][idx] for i in range(1, 5)]
            result[metric] = paired(base, test)
        results[size] = result
    if tar:
        base = [archive_times[i, "detached"] for i in range(1, 5)]
        test = [archive_times[i, "attached"] for i in range(1, 5)]
        results["tar"] = dict(elapsed_us=paired(base, test), observations=observations)
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--tar", action="store_true")
    args = parser.parse_args()
    root = args.directory

    def journal(name):
        return [json.loads(line) for line in (root / name).read_text(encoding="utf8").splitlines()]

    try:
        initial = journal("measurements.jsonl")
        verify_control(journal("control.jsonl"), initial)
        trials = [(pair, mode, journal(f"pair-{pair}-{mode}.jsonl")) for pair, mode in schedule()]
        print(json.dumps(summarize(trials, initial, tar=args.tar), indent=2))
    except (KeyError, ValueError, OSError, TypeError, IndexError) as error:
        parser.exit(1, f"Invalid paired evidence: {error}\n")
