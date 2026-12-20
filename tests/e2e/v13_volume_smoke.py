"""Direct-read correctness test on the new V13 lab volume only."""
import argparse
import hashlib
import json
from pathlib import Path
import os
import time
from random import Random

from prepare_v12_readstage_fixture import DirectWriter
from v12_read_benchmark import read_passes, read_v12_snapshot

STATS = ("reads", "hits", "fast", "writes", "dirty", "resident", "l2", "promotions",
         "prefetch", "vdl", "trims", "hit_bytes")
ADMISSION = ("options", "sections", "filesystem", "name", "metadata", "capacity", "allocation",
             "context", "admitted", "flags", "range", "no_context", "stream", "buffer",
             "basic", "attributes", "standard", "state", "alignment", "volume", "partial",
             "missing_sections", "data_section", "image_section")


def snap(command=1):
    return read_v12_snapshot(command, STATS if command == 1 else ADMISSION, lab_v13=True)


def report(**values):
    print(json.dumps(values), flush=True)


CASES = ((65536, 1), (4096, 1), (16384, 2))


def fixture(root, size):
    return root / f"test-{size}.dat", Random(size).randbytes(512 << 10)


def exercise(root, size, count, workers):
    path, data = fixture(root, size)
    digest = hashlib.sha256(data).hexdigest()
    before, admission = snap(), snap(7)
    samples = []

    def observe(index):
        # Let deferred fills run outside the timed intervals.
        time.sleep(0.12)
        samples.append(snap())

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
    report(block=size, workers=workers, requests=requests, hits=hits, hit_bytes=hit_bytes,
           hits_by_pass=[s["hits"]-before["hits"] for s in samples], resident=after["resident"],
           admission=reasons, sha256=digest, verified_passes=len(reads))
    if (after["dirty"] or not 0 <= hits <= requests or hit_bytes != size * hits
            or requests > count * workers * (len(data) // size)):
        raise RuntimeError("impossible telemetry or unexpected activity")
    # Write a new version only on a test volume. Test both direct and buffered reopen.
    replacement = bytes([0x46]) * len(data)
    path.write_bytes(replacement)
    reopened = read_passes(path, "direct", len(data), 1, block_bytes=size)
    if reopened[0]["sha256"] != hashlib.sha256(replacement).hexdigest() or path.read_bytes() != replacement:
        raise RuntimeError("replacement data mismatch")
    return hits


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", type=Path)
    parser.add_argument("--prepare", action="store_true", help="write before detaching the new lab VHD")
    args = parser.parse_args()
    root = args.directory.resolve(strict=True)
    if (not root.is_dir() or root.drive.upper() == os.environ["SystemDrive"].upper()
            or root.parent != Path(root.anchor) or not root.name.startswith("RBC-V13-")
            or len(root.name) != 40 or any(c not in "0123456789abcdef" for c in root.name[8:])):
        parser.error("Expected a lab directory on a separate volume")
    if args.prepare:
        if any(root.iterdir()):
            parser.error("Fixture directory must be empty")
        writer = DirectWriter()
        for size, _ in CASES:
            path, data = fixture(root, size)
            writer.fixture(path, data, verify_path=False)
        report(fixtures=len(CASES))
        return
    cfg = read_v12_snapshot(2, ("version_budget", "block_writeback", "l2_read",
                                "write_prefetch"), lab_v13=True)
    report(config=cfg)
    if cfg != dict(version_budget=(128 << 32) | 0x0D000003, block_writeback=4096,
                   l2_read=1 << 32, write_prefetch=0):
        raise RuntimeError("Wrong driver build or configuration")
    counts = [exercise(root, size, 6, workers) for size, workers in CASES]
    if not all(counts):
        raise RuntimeError(f"Some read sizes had no hits: {counts}. Check admission.")
    report(verified=True, hits=sum(counts))


if __name__ == "__main__":
    main()
