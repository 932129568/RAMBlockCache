"""First open and immediate reopen of independent Windows tar fixtures."""
import argparse
import hashlib
import io
import json
import math
from pathlib import Path
import os
from random import Random
from statistics import median
import subprocess
import sys
import tempfile
import time
import zipfile

from prepare_v12_readstage_fixture import DirectWriter
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "src/scripts"))
from rbc_prewarm import ResidentPrewarm

MEMBER = "document.bin"


def archive(deflate):
    # Keep the output size constant. A ZIP comment pads compressed input to
    # a single aligned write without appending data after the archive.
    length = (4 << 20) - 98 - 2*len(MEMBER)
    size = (2 if deflate else 4) << 20
    prefix = Random(130056).randbytes(size - (16384 if deflate else 98 + 2*len(MEMBER)))
    payload = prefix + bytes(length - len(prefix))
    contents = io.BytesIO()
    with zipfile.ZipFile(contents, "w") as z:
        info = zipfile.ZipInfo(MEMBER, (2026, 1, 1, 0, 0, 0))
        if deflate:
            info.compress_type = zipfile.ZIP_DEFLATED
        z.writestr(info, payload)
        padding = size - contents.tell() - 46 - len(MEMBER) - 22
        if not 0 <= padding <= 65535:
            raise RuntimeError("ZIP padding outside format limits")
        z.comment = b"." * padding
    if contents.tell() != size:
        raise RuntimeError("Unaligned ZIP fixture")
    return contents.getvalue(), hashlib.sha256(payload).hexdigest()


def run(exe, path, digest, disk, client, arm):
    command = [exe, "-xOf", path, MEMBER]
    before = disk.sample()
    start = time.perf_counter_ns()
    future = client.submit(path) if arm == "resident" else None
    result = subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, creationflags=subprocess.CREATE_NO_WINDOW,
                            check=True, timeout=20)
    app_done = time.perf_counter_ns()
    response = future.result(timeout=5) if future is not None else None
    drained = time.perf_counter_ns()
    after = disk.sample()
    if result.stderr or hashlib.sha256(result.stdout).hexdigest() != digest:
        raise RuntimeError("Unexpected tar output")
    return dict(arm=arm, elapsed_us=(app_done-start)/1000,
                through_reply_us=(drained-start)/1000, sha256=digest, worker=response,
                guest_read_bytes=after[0]-before[0], guest_read_ops=after[1]-before[1])


def schedule(pairs):
    for i in range(1, pairs+1):
        for arm in (("direct", "resident") if i % 2 else ("resident", "direct")):
            yield i, arm


def verify(row, size, digest):
    if row["sha256"] != digest:
        raise ValueError("Wrong output digest")
    expected = None
    if row["arm"] == "resident":
        expected = ({"ok": True, "requested_bytes": size, "mapped_views": 1, "buffered_bytes": 0}
                    if row["phase"] == "first" else {"ok": True, "requested_bytes": 0, "mapped_views": 0,
                                                      "buffered_bytes": 0, "skipped": "recent_request"})
    if row["worker"] != expected:
        raise ValueError(f"Hint contract not satisfied: {row['worker']}")
    if (not 0 < row["elapsed_us"] <= row["through_reply_us"] < math.inf
            or any(type(row[k]) is not int or row[k] < 0 for k in ("guest_read_bytes", "guest_read_ops"))):
        raise ValueError("Invalid time or guest disk measurements")


def summary(rows, pairs, size, digest):
    expected = [(i, a, p) for i, a in schedule(pairs) for p in ("first", "reopen")]
    if [(r["pair"], r["arm"], r["phase"]) for r in rows] != expected:
        raise ValueError("Incomplete or reordered pairs")
    for row in rows:
        verify(row, size, digest)
    results = {"pairs": pairs, "archive_bytes": size, "sha256": digest}
    for phase in ("first", "reopen"):
        metrics = {}
        for key in ("elapsed_us", "through_reply_us", "guest_read_bytes", "guest_read_ops"):
            direct, hint = ([r[key] for r in rows if r["phase"] == phase and r["arm"] == arm]
                            for arm in ("direct", "resident"))
            delta = [round(b-a, 3) for a, b in zip(direct, hint)]
            metrics[key] = dict(direct=median(direct), resident=median(hint),
                                paired_delta=median(delta), lower=sum(d < 0 for d in delta), deltas=delta)
            if key == "elapsed_us":
                metrics[key]["median_percent_change"] = round(median(
                    (b/a-1)*100 for a, b in zip(direct, hint)), 3)
        results[phase] = metrics
    return results


def main():
    from v13_launch_metrics import GuestDisk
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("worker", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--pairs", choices=(2, 4, 6, 8), default=6, type=int)
    parser.add_argument("--deflate", action="store_true", help="2 MiB compressed input, same output length")
    args = parser.parse_args()
    worker = args.worker.resolve(strict=True)
    exe = Path(os.environ["SystemRoot"]) / "System32/tar.exe"
    args.output.mkdir()
    data, digest = archive(args.deflate)
    writer = DirectWriter(write_extent=len(data))
    rows = []
    with (tempfile.TemporaryDirectory(prefix="first-open-", dir=args.output.resolve()) as scratch,
          ResidentPrewarm(worker) as client, GuestDisk() as disk,
          (args.output / "runs.jsonl").open("x", encoding="utf8") as log):
        # Initialize the application on a separate buffered archive. Do not
        # read from measured files before their own first submit/launch.
        warm = Path(scratch) / "init.zip"
        warm.write_bytes(data)
        verify(dict(run(exe, warm, digest, disk, client, "resident"), phase="first"), len(data), digest)
        files = {}
        for i, arm in schedule(args.pairs):
            path = Path(scratch) / f"{i}-{arm}.zip"
            writer.fixture(path, data)
            files[i, arm] = path
        for i, arm in schedule(args.pairs):
            for phase in ("first", "reopen"):
                row = run(exe, files[i, arm], digest, disk, client, arm)
                rows.append(dict(row, pair=i, phase=phase))
                print(json.dumps(rows[-1]), file=log, flush=True)
                verify(rows[-1], len(data), digest)
    report = summary(rows, args.pairs, len(data), digest)
    (args.output / "summary.json").write_text(json.dumps(report, indent=2), encoding="utf8")
    print(json.dumps(report))


if __name__ == "__main__":
    main()
