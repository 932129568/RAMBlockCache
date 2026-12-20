"""Ordinary Windows tar reads. Never extract files to disk or enable the filter."""
import hashlib
import os
from pathlib import Path
from random import Random
import subprocess
import time
import zipfile

ARCHIVE = "rbc-documents.zip"
MEMBER = "sample.bin"
SIZE = 512 << 10


def payload():
    return Random(130005).randbytes(SIZE)


def prepare(directory):
    info = zipfile.ZipInfo(MEMBER, (2026, 1, 1, 0, 0, 0))
    info.compress_type = zipfile.ZIP_DEFLATED
    with zipfile.ZipFile(directory / ARCHIVE, "x") as archive:
        archive.writestr(info, payload())


def extract(directory):
    exe = Path(os.environ["SystemRoot"]) / "System32" / "tar.exe"
    command = [exe, "-xOf", directory / ARCHIVE, MEMBER]
    start = time.perf_counter_ns()
    output = subprocess.run(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, check=True, timeout=20,
                            creationflags=subprocess.CREATE_NO_WINDOW)
    elapsed = time.perf_counter_ns() - start
    if output.stderr or output.stdout != payload():
        raise RuntimeError("Unexpected tar output or diagnostics")
    return dict(elapsed_ns=elapsed, size=len(output.stdout),
                sha256=hashlib.sha256(output.stdout).hexdigest())


def measure(directory, snap):
    before, opened = snap(), snap(7)
    result = extract(directory)
    after, closed = snap(), snap(7)
    result.update(before=before, after=after,
                  admission={k: closed[k]-v for k, v in opened.items() if closed[k] != v})
    return result
