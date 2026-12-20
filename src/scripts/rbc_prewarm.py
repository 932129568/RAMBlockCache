"""Opt-in resident Windows file hints for an ordinary user-mode launcher.

Use one context per launcher, not per document. submit() never waits for a
worker reply. The caller owns application launch, including all fallback paths.
"""
from concurrent.futures import Future, ThreadPoolExecutor
from contextlib import suppress
import json
import os
from pathlib import Path
import subprocess
import threading


def _skipped(reason):
    result = Future()
    result.set_result({"ok": False, "skipped": reason})
    return result


class ResidentPrewarm:
    """At most one in-flight hint, no waiting backlog or command execution."""

    def __init__(self, executable, *, budget_mib=4, coalesce_ms=2000):
        self.executable = Path(executable)
        if not self.executable.is_absolute():
            raise ValueError("Specify the full path to the trusted rbprewarm.exe")
        if type(budget_mib) is not int or not 1 <= budget_mib <= 64:
            raise ValueError("budget_mib must be 1..64")
        if type(coalesce_ms) is not int or not 100 <= coalesce_ms <= 10000:
            raise ValueError("coalesce_ms must be 100..10000")
        self.budget = budget_mib
        self.window = coalesce_ms
        self._lock = threading.Lock()
        self._started = self._ready = False
        self._process = self._pool = self._pending = None

    def __enter__(self):
        if self._started:
            raise RuntimeError("Use a new context to restart the worker")
        self._started = True
        try:
            self._process = subprocess.Popen(
                [self.executable, "--worker", "--budget-mib", str(self.budget)],
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                creationflags=subprocess.CREATE_NO_WINDOW)
            self._pool = ThreadPoolExecutor(max_workers=1, thread_name_prefix="rbc-file-hint")
            if self._pool.submit(self._read).result(timeout=5) != {"ready": True}:
                raise ValueError("Unexpected worker handshake")
            self._ready = True
        except (OSError, ValueError, TimeoutError):
            self.close()
        except BaseException:
            self.close()
            raise
        return self

    def _read(self):
        line = self._process.stdout.readline(16385)
        if not line.endswith(b"\n") or len(line) > 16384:
            raise ValueError("Invalid worker response frame")
        return json.loads(line)

    def _exchange(self, frame):
        try:
            self._process.stdin.write(frame)
            self._process.stdin.flush()
            reply = self._read()
            if not isinstance(reply, dict) or type(reply.get("ok")) is not bool:
                raise ValueError("Invalid worker response")
            return reply
        except (OSError, ValueError):
            with self._lock:
                self._ready = False
            return {"ok": False, "skipped": "worker_failure"}

    def submit(self, path, *, size=None, ranges=None):
        """Return a Future. Optionally provide both size and [offset,length] ranges.

        No file is opened by this caller. Local path, reparse, range, size and
        memory checks run in the worker. A skipped hint does not imply residency.
        """
        body = {"path": os.fspath(path), "coalesce_ms": self.window}
        if size is not None or ranges is not None:
            body.update(size=size, ranges=ranges)
        try:
            frame = json.dumps(body, ensure_ascii=False, allow_nan=False,
                               separators=(",", ":")).encode("utf8") + b"\n"
        except (ValueError, TypeError):
            return _skipped("invalid_hint")
        if len(frame) > 16384:
            return _skipped("frame_limit")
        with self._lock:
            if not self._ready or self._process.poll() is not None:
                return _skipped("unavailable")
            if self._pending is not None and not self._pending.done():
                return _skipped("busy")
            self._pending = self._pool.submit(self._exchange, frame)
            return self._pending

    def close(self):
        with self._lock:
            idle = self._ready and (self._pending is None or self._pending.done())
            self._ready = False
        if self._process is None:
            return
        if idle:
            with suppress(OSError, subprocess.TimeoutExpired):
                self._process.stdin.close()
                self._process.wait(timeout=1)
        # An interrupted worker can stall either pipe. Kill only this child
        # before joining its I/O thread, never the caller's application.
        if self._process.poll() is None:
            self._process.kill()
        self._process.wait()
        if self._pool is not None:
            self._pool.shutdown(wait=True)
        with suppress(OSError):
            self._process.stdin.close()
        self._process.stdout.close()
        self._process = None

    def __exit__(self, *_):
        self.close()
