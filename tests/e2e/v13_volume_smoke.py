"""Direct-read correctness test on the new V13 lab volume only."""
import argparse
import hashlib
import json
from pathlib import Path
import os
import time
from random import Random

import v13_tar_trial

from prepare_v12_readstage_fixture import DirectWriter
from v12_read_benchmark import read_passes, read_v12_snapshot

STATS = ("reads", "hits", "fast", "writes", "dirty", "resident", "l2", "promotions",
         "prefetch", "vdl", "trims", "hit_bytes")
ADMISSION = ("options", "sections", "filesystem", "name", "metadata", "capacity", "allocation",
             "context", "admitted", "flags", "range", "no_context", "stream", "buffer",
             "basic", "attributes", "standard", "state", "alignment", "volume", "partial",
             "missing_sections", "data_section", "image_section",
             "disk_rejected", "fs_rejected", "readonly_verified", "readonly_data",
             "section_revoked", "streams_now", "fill_bytes_now", "owned_pins_now")

JOURNAL = None


def snap(command=1):
    return read_v12_snapshot(command, STATS if command == 1 else ADMISSION, lab_v13=True)


def report(**values):
    line = json.dumps(values)
    if JOURNAL:
        # A crash during process teardown can lose the entire PowerShell pipe.
        # Persist each observation outside the measured interval.
        JOURNAL.write(line + "\n")
        JOURNAL.flush()
        os.fsync(JOURNAL.fileno())
    print(line, flush=True)


CASES = ((65536, 1), (4096, 1), (16384, 2))
LENGTH = 512 << 10


def check_passes(size, workers, before, samples):
    """Return per-pass deltas. Zero or partial admission is not a successful test."""
    expected = LENGTH // size * workers
    previous = before
    deltas = []
    for index, current in enumerate(samples):
        requests, hits, hit_bytes = (
            current[key] - previous[key] for key in ("reads", "hits", "hit_bytes"))
        if (current["dirty"] or not 0 <= hits <= requests <= expected
                or hit_bytes != size * hits):
            raise RuntimeError(f"Invalid counters on pass {index+1}: {requests}, {hits}, {hit_bytes}")
        if not index and workers == 1 and hits:
            raise RuntimeError("First touch on a fresh single-reader stream reported a hit")
        deltas.append((requests, hits))
        previous = current
    return deltas


def complete(size, workers, deltas):
    expected = LENGTH // size * workers
    return (len(deltas) >= 2 and all(requests == expected for requests, _ in deltas)
            and any(hits > 0 for _, hits in deltas[1:]))


def fixture(root, size):
    return root / f"test-{size}.dat", Random(size).randbytes(LENGTH)


def verify_admission(reasons, covered):
    return (covered and reasons.get("readonly_verified") == 1
            and reasons.get("admitted") == 1 and not reasons.get("section_revoked"))


def exercise(root, size, count, workers, *, detached=False):
    path, data = fixture(root, size)
    digest = hashlib.sha256(data).hexdigest()
    before, admission = snap(), snap(7)
    samples = []

    def observe(index):
        # Let deferred fills run outside the timed intervals.
        time.sleep(0.12)
        samples.append(snap())
        gauges = snap(7)
        report(pass_index=index, block_bytes=size, stats=samples[-1], admission_snapshot=gauges)
        if gauges["owned_pins_now"]:
            raise RuntimeError("User MDL still pinned after completed read pass")

    # First open after remount must be the measured handle, not a hash pass.
    reads = read_passes(path, "direct", len(data), count, block_bytes=size, workers=workers,
                        observe_pass=observe)
    after = samples[-1]
    reasons = {key: n - admission[key] for key, n in snap(7).items() if n != admission[key]}
    for row in reads:
        if row["sha256"] != digest:
            raise RuntimeError("direct read mismatch")
    if path.read_bytes() != data:
        raise RuntimeError("buffered verification mismatch")
    hits = after["hits"] - before["hits"]
    requests = after["reads"] - before["reads"]
    hit_bytes = after["hit_bytes"] - before["hit_bytes"]
    if len(reads) != count or len(samples) != count:
        raise RuntimeError("Missing direct-read pass")
    deltas = check_passes(size, workers, before, samples)
    covered = verify_admission(reasons, complete(size, workers, deltas))
    if detached and (requests or hits or reasons or any(s["resident"] for s in samples)):
        raise RuntimeError("Driver activity during detached control")
    report(block=size, workers=workers, requests=requests, hits=hits, hit_bytes=hit_bytes,
           mode="detached" if detached else "attached",
           hits_by_pass=[h for _, h in deltas], resident=after["resident"],
           reads_by_pass=[n for n, _ in deltas], expected_reads=count * workers * (len(data) // size),
           fully_admitted_and_reused=covered,
           read_us_by_pass=[round(row["timed_ns"] / 1000, 2) for row in reads],
           admission=reasons, sha256=digest, verified_passes=len(reads))
    return hits, covered


def writable_control(root):
    # A separate fourth file on the writable mount. The read-only experiment
    # must refuse admission even when the exclusive open otherwise qualifies.
    size = 32768
    path, data = fixture(root, size)
    before, admission = snap(), snap(7)
    rows = read_passes(path, "direct", len(data), 2, block_bytes=size)
    after = snap()
    reasons = {key: n - admission[key] for key, n in snap(7).items() if n != admission[key]}
    report(writable_control=reasons, requests=after["reads"] - before["reads"])
    if (len(rows) != 2 or any(r["sha256"] != hashlib.sha256(data).hexdigest() for r in rows)
            or reasons.get("disk_rejected") != 1 or reasons.get("readonly_verified")
            or reasons.get("admitted") or reasons.get("owned_pins_now")
            or before["reads"] != after["reads"]
            or before["hits"] != after["hits"]):
        raise RuntimeError("Writable volume negative control failed")
    replacement = bytes([0x46]) * len(data)
    path.write_bytes(replacement)
    reopened = read_passes(path, "direct", len(data), 1, block_bytes=size)
    if reopened[0]["sha256"] != hashlib.sha256(replacement).hexdigest() or path.read_bytes() != replacement:
        raise RuntimeError("replacement data mismatch")
    report(replaced_block=size, direct_reopen=True, buffered_reopen=True)


def drained(stats, gauges):
    return not (stats["resident"] or stats["dirty"] or gauges["streams_now"]
                or gauges["fill_bytes_now"] or gauges["owned_pins_now"])


def main():
    global JOURNAL
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", type=Path)
    parser.add_argument("--journal", type=Path, help="new local evidence file outside the lab volume")
    parser.add_argument("--pair", type=int, choices=range(1, 5))
    parser.add_argument("--tar", action="store_true", help="include Windows tar ordinary reads")
    phase = parser.add_mutually_exclusive_group()
    phase.add_argument("--prepare", action="store_true", help="write before detaching the new lab VHD")
    phase.add_argument("--writable-control", action="store_true", help="require rejection on writable mount")
    phase.add_argument("--detached", action="store_true", help="require no activity on the loaded filter")
    args = parser.parse_args()
    if args.tar and not (args.prepare or args.pair):
        parser.error("--tar requires preparation or a matched trial")
    if args.pair and (args.prepare or args.writable_control or not args.journal):
        parser.error("--pair requires a read trial and a journal")
    if args.detached and not args.pair:
        parser.error("--detached requires --pair")
    root = args.directory.resolve(strict=True)
    if (not root.is_dir() or root.drive.upper() == os.environ["SystemDrive"].upper()
            or root.parent != Path(root.anchor) or not root.name.startswith("RBC-V13-")
            or len(root.name) != 40 or any(c not in "0123456789abcdef" for c in root.name[8:])):
        parser.error("Expected a lab directory on a separate volume")
    if args.prepare:
        if any(root.iterdir()):
            parser.error("Fixture directory must be empty")
        writer = DirectWriter()
        for size, _ in (*CASES, (32768, 1)):
            path, data = fixture(root, size)
            writer.fixture(path, data, verify_path=False)
        if args.tar:
            v13_tar_trial.prepare(root)
        report(fixtures=len(CASES) + 1 + int(args.tar))
        return
    if args.journal:
        if args.journal.resolve().drive.upper() == root.drive.upper():
            parser.error("Journal cannot be on the lab volume")
        JOURNAL = args.journal.open("x", encoding="utf8")
    try:
        run_test(root, args.writable_control, detached=args.detached, pair=args.pair, tar=args.tar)
    finally:
        if JOURNAL:
            JOURNAL.close()
            JOURNAL = None


def run_test(root, control, *, detached=False, pair=None, tar=False):
    cfg = read_v12_snapshot(2, ("version_budget", "block_writeback", "l2_read",
                                "write_prefetch"), lab_v13=True)
    report(config=cfg)
    if cfg != dict(version_budget=(128 << 32) | 0x0D000005, block_writeback=4096,
                   l2_read=1 << 32, write_prefetch=0):
        raise RuntimeError("Wrong driver build or configuration")
    if control:
        writable_control(root)
        return
    baseline, gauges = snap(), snap(7)
    if not drained(baseline, gauges):
        raise RuntimeError("Resources remaining from previous run")
    if pair:
        report(pair=pair, mode="detached" if detached else "attached", fixture_id=root.name,
               started_ns=time.monotonic_ns(), baseline=baseline)
    counts = [exercise(root, size, 6, workers, detached=detached) for size, workers in CASES]
    # One 128 MiB sweep spans eight 500 ms ticks. Observe two cycles after
    # the last close without keeping the file handles or port connection open.
    started = time.monotonic()
    final, gauges = snap(), snap(7)
    while not drained(final, gauges) and time.monotonic() - started < 9:
        time.sleep(0.25)
        final, gauges = snap(), snap(7)
    report(resident_after_close=final["resident"], dirty_after_close=final["dirty"],
           streams_after_close=gauges["streams_now"], fill_after_close=gauges["fill_bytes_now"],
           owned_pins_after_close=gauges["owned_pins_now"],
           waited_ms=round(1000 * (time.monotonic() - started)))
    if not drained(final, gauges):
        raise RuntimeError("Cache did not drain after all test files closed")
    if not detached and not all(ok for _, ok in counts):
        raise RuntimeError(f"Missing admission or reuse on later passes: {counts}")
    report(verified=True, hits=sum(hits for hits, _ in counts))
    if pair:
        archive = v13_tar_trial.measure(root, snap) if tar else None
        report(finished_ns=time.monotonic_ns(), final=final, tar=archive)
        if tar and not drained(archive["after"], snap(7)):
            raise RuntimeError("Live cache resources after tar exit")


if __name__ == "__main__":
    main()
