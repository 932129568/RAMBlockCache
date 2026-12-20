#!/usr/bin/env python3
"""Compare the native application prefetch launcher with its Python reference on Windows.

Usage: python tests/e2e/native_app_prewarm.py PATH_TO_NATIVE_EXE [-v]
Set RBC_TEST_SPARSE_PREFETCH=1 to exercise real sparse extents.
Set RBC_TEST_COMPRESSED_PREFETCH=1 to exercise a real NTFS-compressed file.
Set RBC_TEST_LARGE_PREFETCH=1 to write one 65 MiB ordinary fixture and test the view boundary.
"""

import argparse
from concurrent.futures import ThreadPoolExecutor
import ctypes
from ctypes import wintypes
import hashlib
import json
import math
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest


REFERENCE = Path(__file__).resolve().parents[2] / "src" / "scripts" / "v12_app_prewarm.py"
MIB = 1024 * 1024
KIB = 1024
CHILD_EXIT = 7
FILE_ATTRIBUTE_SPARSE_FILE = 0x0200
FILE_ATTRIBUTE_COMPRESSED = 0x0800


class AllocatedRange(ctypes.Structure):
    _fields_ = [("offset", ctypes.c_int64), ("length", ctypes.c_int64)]


class ZeroRange(ctypes.Structure):
    _fields_ = [("start", ctypes.c_int64), ("end", ctypes.c_int64)]


class WindowsFixture:
    def __init__(self):
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        self.device_io = kernel.DeviceIoControl
        self.device_io.argtypes = (wintypes.HANDLE, wintypes.DWORD, ctypes.c_void_p,
                                   wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD,
                                   ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p)
        self.device_io.restype = wintypes.BOOL
        self.get_attributes = kernel.GetFileAttributesW
        self.get_attributes.argtypes = (wintypes.LPCWSTR,)
        self.get_attributes.restype = wintypes.DWORD
        self.get_disk_size = kernel.GetCompressedFileSizeW
        self.get_disk_size.argtypes = (wintypes.LPCWSTR, ctypes.POINTER(wintypes.DWORD))
        self.get_disk_size.restype = wintypes.DWORD

    def control(self, file, code, source=None, output=None):
        import msvcrt

        bytes_returned = wintypes.DWORD()
        if not self.device_io(
            msvcrt.get_osfhandle(file.fileno()), code,
            ctypes.byref(source) if source is not None else None,
            ctypes.sizeof(source) if source is not None else 0,
            ctypes.byref(output) if output is not None else None,
            ctypes.sizeof(output) if output is not None else 0,
            ctypes.byref(bytes_returned), None,
        ):
            raise ctypes.WinError(ctypes.get_last_error())
        return bytes_returned.value

    def allocated_ranges(self, file, logical_size):
        query = AllocatedRange(0, logical_size)
        extents = (AllocatedRange * 32)()
        returned = self.control(file, 0x000940CF, query, extents)  # FSCTL_QUERY_ALLOCATED_RANGES
        count, remainder = divmod(returned, ctypes.sizeof(AllocatedRange))
        if remainder or count > len(extents):
            raise ValueError(f"unexpected allocated ranges response: {returned} bytes")
        return [(item.offset, item.length) for item in extents[:count]]

    def attributes(self, path):
        attributes = self.get_attributes(str(path))
        if attributes == 0xFFFFFFFF:
            raise ctypes.WinError(ctypes.get_last_error())
        return attributes

    def disk_bytes(self, path):
        ctypes.set_last_error(0)
        high = wintypes.DWORD()
        low = self.get_disk_size(str(path), ctypes.byref(high))
        if low == 0xFFFFFFFF and ctypes.get_last_error():
            raise ctypes.WinError(ctypes.get_last_error())
        return (high.value << 32) | low


def sample_digest(path, samples):
    digest = hashlib.sha256()
    with path.open("rb") as source:
        for offset, length in samples:
            source.seek(offset)
            data = source.read(length)
            if len(data) != length:
                raise ValueError(f"short digest sample at {offset}: {len(data)} bytes")
            digest.update(data)
    return digest.hexdigest()


@unittest.skipUnless(os.name == "nt", "Windows application prefetch launcher")
class NativeAppPrewarmTest(unittest.TestCase):
    native_exe: Path

    def setUp(self):
        workspace = self.enterContext(tempfile.TemporaryDirectory(prefix="rbc native prewarm "))
        self.root = Path(workspace)
        self.commands = {
            "native": [self.native_exe],
            "reference": [sys.executable, REFERENCE],
        }

    def fixture(self, name, data):
        path = self.root / name
        path.write_bytes(data)
        return path

    def plan(self, file, ranges, *, size=None, aliases=False):
        path = self.root / "read plan.json"
        length_key, ranges_key = (
            ("source_pack_bytes", "candidate_ranges") if aliases else ("pack_length", "ranges")
        )
        payload = {
            "pack": file.name,
            length_key: file.stat().st_size if size is None else size,
            ranges_key: ranges,
        }
        path.write_text(json.dumps(payload), encoding="utf-8-sig")
        return path

    def invoke(self, implementation, *args):
        return subprocess.run(
            [*self.commands[implementation], *args],
            cwd=self.root,
            capture_output=True,
            timeout=20,
            check=False,
        )

    def report(self, data):
        payload = json.loads(data)
        self.assertGreater(payload["budget_bytes"], 0)
        self.assertTrue(math.isfinite(payload["elapsed_ms"]))
        self.assertGreaterEqual(payload["elapsed_ms"], 0)
        for counter in ("requested_bytes", "buffered_bytes"):
            self.assertEqual(payload[counter], sum(file[counter] for file in payload["files"]))
        self.assertLessEqual(payload["requested_bytes"] + payload["buffered_bytes"],
                             payload["budget_bytes"])
        if "application" in payload:
            elapsed = payload["application"]["elapsed_ms"]
            total = payload["application"]["total_ms"]
            self.assertTrue(math.isfinite(elapsed) and math.isfinite(total))
            self.assertGreaterEqual(elapsed, 0)
            self.assertGreaterEqual(total, elapsed)
        return payload

    def report_facts(self, payload):
        return {
            "requested_bytes": payload["requested_bytes"],
            "buffered_bytes": payload["buffered_bytes"],
            "budget_bytes": payload["budget_bytes"],
            "files": [
                (Path(file["path"]).resolve(), file["requested_bytes"], file["buffered_bytes"],
                 file["mapped_views"])
                for file in payload["files"]
            ],
        }

    def assert_overlap_timing(self, payload):
        self.assertEqual(payload["prefetch_mode"], "overlap")
        app = payload["application"]
        for start, elapsed in ((app["start_ms"], app["elapsed_ms"]),
                               (payload["prefetch_start_ms"], payload["elapsed_ms"])):
            self.assertTrue(math.isfinite(start))
            self.assertGreaterEqual(start, 0)
            self.assertLessEqual(start + elapsed, app["total_ms"] + 1e-6)

    def test_small_files_share_the_budget(self):
        first = self.fixture("first input.bin", bytes(192 * KIB))
        second = self.fixture("second input.bin", bytes(900 * KIB))
        unused = self.fixture("outside budget.bin", b"not needed")
        expected = {
            "requested_bytes": MIB,
            "buffered_bytes": 0,
            "budget_bytes": MIB,
            "files": [(first.resolve(), 192 * KIB, 0, 1), (second.resolve(), 832 * KIB, 0, 1)],
        }
        for name in self.commands:
            with self.subTest(implementation=name):
                # Repeating the first input must not spend the budget twice.
                result = self.invoke(name, first, first, second, unused, "--budget-mib", "1")
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(result.stderr, b"")
                self.assertEqual(self.report_facts(self.report(result.stdout)), expected)

    def worker(self, requests, *, final_lf=True):
        result = subprocess.run(
            [*self.commands["native"], "--worker", "--budget-mib", "1"],
            cwd=self.root,
            input=b"\n".join(requests) + (b"\n" if final_lf and requests else b""),
            capture_output=True,
            timeout=20,
            check=False,
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stderr, b"")
        ready, *replies = [json.loads(line) for line in result.stdout.splitlines()]
        self.assertEqual(ready, {"ready": True})
        self.assertEqual(len(replies), len(requests))
        return replies

    def test_worker_handles_final_frame_without_newline(self):
        file = self.fixture("final.bin", bytes(KIB))
        valid = json.dumps({"path": str(file)}).encode()
        self.assertEqual(self.worker([]), [])
        for final in (valid, valid[:-1], b" " * (16 * KIB + 1)):
            with self.subTest(length=len(final)):
                first, last = self.worker([valid, final], final_lf=False)
                self.assertEqual(first["requested_bytes"], KIB)
                self.assertIs(last["ok"], final == valid)
                if final == valid:
                    self.assertEqual(first, last)
                else:
                    self.assertTrue(last["error"])

    def test_worker_replies_before_eof_and_releases_file(self):
        file = self.fixture("pending.bin", bytes(KIB))
        request = json.dumps({"path": str(file)}).encode() + b"\r\n"
        with subprocess.Popen(
            [*self.commands["native"], "--worker"], cwd=self.root,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        ) as proc, ThreadPoolExecutor(max_workers=1) as reader:
            def response():
                return json.loads(reader.submit(proc.stdout.readline).result(timeout=5))

            try:
                self.assertEqual(response(), {"ready": True})
                for size in (KIB, 2 * KIB):
                    file.write_bytes(bytes(size))
                    proc.stdin.write(request)
                    proc.stdin.flush()
                    self.assertEqual(response()["requested_bytes"], size)
                    file.unlink()
                proc.stdin.close()
                self.assertEqual(proc.wait(timeout=5), 0)
                self.assertEqual(proc.stdout.read(), b"")
                self.assertEqual(proc.stderr.read(), b"")
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait(timeout=5)

    def test_worker_reuses_one_process_for_bounded_local_file_plans(self):
        large = self.fixture("资料 with space.bin", bytes(MIB + KIB))
        plan = {"path": str(large), "size": MIB + KIB, "ranges": [[8 * KIB, KIB], [0, KIB]]}
        requests = [
            json.dumps(obj, ensure_ascii=False).encode("utf-8")
            for obj in ({"path": str(large)}, plan, {"path": str(large)})
        ]
        full, selection, again = self.worker(requests)
        self.assertEqual(full, {"ok": True, "requested_bytes": MIB, "buffered_bytes": 0, "mapped_views": 1})
        self.assertEqual(selection, {**full, "requested_bytes": 2 * KIB})
        self.assertEqual(again, full)
        self.assertEqual(large.read_bytes(), bytes(MIB + KIB))

    def test_worker_coalesces_only_matching_opt_in_ranges(self):
        file = self.fixture("范围.bin", bytes(32 * KIB))
        plan = dict(path=str(file), size=32*KIB, ranges=[[8*KIB, KIB], [0, KIB]], coalesce_ms=10000)
        same = dict(plan, ranges=plan["ranges"][::-1])
        changed = dict(plan, ranges=[[0, KIB], [12*KIB, KIB]])
        plain = {k: v for k, v in changed.items() if k != "coalesce_ms"}
        invalid = [dict(plan, coalesce_ms=v) for v in (0, -1, 99, 10001, True, 150.5, "500")]
        invalid += [dict(plan, size=33*KIB), dict(plan, ranges=[[0, KIB], [0, KIB]])]
        requests = [plan, same, changed, plain, plain, changed, *invalid]
        first, duplicate, different, legacy, legacy2, restart, *errors = self.worker(
            [json.dumps(r).encode() for r in requests])
        if first.get("skipped") == "memory_guard":
            self.skipTest("Prewarm memory reserve unavailable")
        self.assertEqual(first, dict(ok=True, requested_bytes=2*KIB, buffered_bytes=0, mapped_views=1))
        self.assertEqual(duplicate, dict(ok=True, skipped="recent_request", requested_bytes=0,
                                         buffered_bytes=0, mapped_views=0))
        self.assertEqual([different, legacy, legacy2, restart], [first]*4)
        self.assertTrue(all(not r["ok"] and r["error"] for r in errors))

    def test_worker_tar_reopens_after_same_size_replacement_and_timeout(self):
        import v13_tar_trial as tar
        tar.prepare(self.root)
        archive = self.root / tar.ARCHIVE
        original = archive.stat()
        with subprocess.Popen(
            [*self.commands["native"], "--worker", "--budget-mib", "1"], cwd=self.root,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        ) as proc, ThreadPoolExecutor(max_workers=1) as reader:
            def response():
                return json.loads(reader.submit(proc.stdout.readline).result(timeout=5))

            def prewarm(window=10000):
                frame = json.dumps(dict(path=str(archive), coalesce_ms=window)).encode()
                proc.stdin.write(frame + b"\n")
                proc.stdin.flush()
                return response()

            try:
                self.assertEqual(response(), {"ready": True})
                first = prewarm()
                if first.get("skipped") == "memory_guard":
                    self.skipTest("Prewarm memory reserve unavailable")
                self.assertEqual(first["requested_bytes"], original.st_size)
                self.assertEqual(prewarm()["skipped"], "recent_request")
                expected = tar.extract(self.root)
                replacement = self.fixture("replacement.zip", archive.read_bytes())
                os.utime(replacement, ns=(original.st_atime_ns, original.st_mtime_ns))
                replacement.replace(archive)
                self.assertNotEqual(archive.stat().st_ino, original.st_ino)
                self.assertEqual(prewarm(), first)
                self.assertEqual(prewarm()["skipped"], "recent_request")
                time.sleep(0.15)
                self.assertEqual(prewarm(100), first)
                self.assertEqual(tar.extract(self.root)["sha256"], expected["sha256"])
                proc.stdin.close()
                self.assertEqual(proc.wait(timeout=5), 0)
                self.assertEqual(proc.stderr.read(), b"")
            finally:
                if proc.poll() is None:
                    proc.kill()
                    proc.wait(timeout=5)

    def test_worker_rejects_bad_frames_and_recovers(self):
        file = self.fixture("ordinary request.bin", bytes(KIB))
        valid = json.dumps({"path": str(file)}).encode()
        objects = [
            {"path": str(file), "command": [sys.executable]},
            {"path": str(file), "size": KIB},
            {"path": str(file), "size": KIB, "ranges": [[KIB, 1]]},
            {"path": str(file), "size": KIB + 1, "ranges": [[0, 1]]},
            {"path": str(self.root / "missing.bin")},
            {"path": "ordinary request.bin"},
            {"path": r"\\localhost\unused-share\document.txt"},
            {"path": r"\\.\pipe\rbprewarm-test"},
            {"path": f"{file}\0suffix"},
        ]
        invalid = [b"{", b" " * (16 * KIB + 1)]
        invalid.extend(json.dumps(obj).encode() for obj in objects)
        *failures, success = self.worker([*invalid, valid])
        for response in failures:
            self.assertIs(response["ok"], False, response)
            self.assertIsInstance(response["error"], str)
            self.assertTrue(response["error"])
        self.assertEqual(success["requested_bytes"], KIB)

    def test_worker_refuses_regular_stdio_and_launch_options(self):
        for args in (["--worker", "--budget-mib", "65"],
                     ["--worker", "--run", sys.executable],
                     ["--worker"]):
            with self.subTest(args=args):
                result = subprocess.run(
                    [*self.commands["native"], *args],
                    stdin=subprocess.DEVNULL,
                    capture_output=True,
                    timeout=20,
                    check=False,
                )
                self.assertEqual(result.returncode, 2, result.stderr)
                self.assertEqual(result.stdout, b"")

    def test_disjoint_ranges_are_batched_without_charging_the_gaps(self):
        first = self.fixture("staged input.pack", bytes(160 * KIB))
        second = self.fixture("plain input.bin", bytes(32 * KIB))
        # The ranges are deliberately out of order and span a gap larger than a page.
        ranges = [[128 * KIB, 4 * KIB], [4 * KIB, 4 * KIB], [12 * KIB, 4 * KIB]]
        expected = {
            "requested_bytes": 44 * KIB,
            "buffered_bytes": 0,
            "budget_bytes": MIB,
            "files": [(first.resolve(), 12 * KIB, 0, 1), (second.resolve(), 32 * KIB, 0, 1)],
        }
        for aliases in (False, True):
            plan = self.plan(first, ranges, aliases=aliases)
            for name in self.commands:
                with self.subTest(implementation=name, aliases=aliases):
                    result = self.invoke(name, first, second, "--budget-mib", "1", "--range-plan", plan)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    self.assertEqual(result.stderr, b"")
                    self.assertEqual(self.report_facts(self.report(result.stdout)), expected)

    def test_no_prefetch_and_child_arguments_do_not_leak_into_the_launcher(self):
        file = self.fixture("test input.bin", b"payload")
        ignored_plan = self.fixture("invalid but ignored plan.json", b"not JSON")
        arguments = ["--", "path with spaces", 'embedded "quotes"', "space and trailing\\",
                     'slash before \\"quote', "", "--budget-mib", "99"]
        child = "import json,sys; print(json.dumps(sys.argv[1:])); sys.exit(7)"
        for delimiter in ([], ["--"]):
            for name in self.commands:
                with self.subTest(implementation=name, delimiter=delimiter):
                    result = self.invoke(name, file, "--no-prefetch", "--range-plan", ignored_plan,
                                         "--budget-mib", "1", "--run", *delimiter,
                                         sys.executable, "-c", child, *arguments)
                    self.assertEqual(result.returncode, CHILD_EXIT, result.stderr)
                    self.assertEqual(json.loads(result.stdout), arguments)
                    payload = self.report(result.stderr)
                    self.assertFalse(payload["prefetch_enabled"])
                    self.assertEqual(payload["files"], [])
                    self.assertEqual(payload["requested_bytes"], 0)
                    self.assertEqual(payload["buffered_bytes"], 0)
                    self.assertEqual(payload["budget_bytes"], MIB)
                    self.assertEqual(payload["application"]["exit_code"], CHILD_EXIT)

    def test_independent_report_preserves_both_child_streams(self):
        file = self.fixture("input.bin", b"test")
        child = (
            "import sys; print('child stdout', flush=True); "
            "print('child stderr', file=sys.stderr, flush=True); sys.exit(7)"
        )
        for name in self.commands:
            with self.subTest(implementation=name):
                output = self.root / f"{name} report.json"
                result = self.invoke(name, file, "--budget-mib", "1", "--report-json", output,
                                     "--run", sys.executable, "-c", child)
                self.assertEqual(result.returncode, CHILD_EXIT, result.stderr)
                self.assertEqual(result.stdout.splitlines(), [b"child stdout"])
                self.assertEqual(result.stderr.splitlines(), [b"child stderr"])
                payload = self.report(output.read_text(encoding="utf-8-sig"))
                self.assertTrue(payload["prefetch_enabled"])
                self.assertEqual(payload["application"]["exit_code"], CHILD_EXIT)
                self.assertEqual(self.report_facts(payload), {
                    "requested_bytes": 4, "buffered_bytes": 0, "budget_bytes": MIB,
                    "files": [(file.resolve(), 4, 0, 1)],
                })

    def test_native_overlap_prefetch_and_child_report(self):
        file = self.fixture("overlap input.pack", b"abcdefgh")
        plan = self.plan(file, [[4, 2], [0, 2]])
        output = self.root / "overlap report.json"
        child = (
            "import sys; print(sys.argv[1]); "
            "print('child diagnostic', file=sys.stderr); sys.exit(7)"
        )
        result = self.invoke("native", file, "--overlap", "--range-plan", plan, "--budget-mib", "1",
                             "--report-json", output, "--run", sys.executable, "-c", child,
                             'argument with spaces and "quotes"')
        self.assertEqual(result.returncode, CHILD_EXIT, result.stderr)
        self.assertEqual(result.stdout.splitlines(), [b'argument with spaces and "quotes"'])
        self.assertEqual(result.stderr.splitlines(), [b"child diagnostic"])
        payload = self.report(output.read_text(encoding="utf-8"))
        self.assertTrue(payload["prefetch_enabled"])
        self.assertNotIn("prefetch_error", payload)
        self.assertEqual(payload["application"]["exit_code"], CHILD_EXIT)
        self.assert_overlap_timing(payload)
        self.assertEqual(self.report_facts(payload), {
            "requested_bytes": 4, "buffered_bytes": 0, "budget_bytes": MIB,
            "files": [(file.resolve(), 4, 0, 1)],
        })

    def test_native_overlap_reports_partial_prepare_on_sharing_error_and_runs_child(self):
        first = self.fixture("first.bin", b"prepared view")
        locked = self.fixture("locked.bin", b"unavailable")
        windows = ctypes.WinDLL("kernel32", use_last_error=True)
        handle_type = wintypes.HANDLE
        windows.CreateFileW.argtypes = (wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
                                        wintypes.DWORD, wintypes.DWORD, handle_type)
        windows.CreateFileW.restype = handle_type
        windows.CloseHandle.argtypes = (handle_type,)
        windows.CloseHandle.restype = wintypes.BOOL
        handle = windows.CreateFileW(str(locked), 0x80000000, 0, None, 3, 0x80, None)
        if handle == ctypes.c_void_p(-1).value:
            raise ctypes.WinError(ctypes.get_last_error())
        try:
            result = self.invoke("native", first, locked, "--overlap", "--run", sys.executable,
                                 "-c", "import sys; print('child still ran'); sys.exit(7)")
        finally:
            windows.CloseHandle(handle)
        self.assertEqual(result.returncode, CHILD_EXIT, result.stderr)
        self.assertEqual(result.stdout.splitlines(), [b"child still ran"])
        payload = self.report(result.stderr)
        self.assert_overlap_timing(payload)
        self.assertIn("CreateFileW", payload["prefetch_error"])
        self.assertIn("locked.bin", payload["prefetch_error"])
        self.assertEqual(payload["requested_bytes"], 0)
        self.assertEqual(payload["buffered_bytes"], 0)
        self.assertEqual([Path(file["path"]).name for file in payload["files"]], ["first.bin", "locked.bin"])
        self.assertEqual(payload["application"]["exit_code"], CHILD_EXIT)

    def test_native_overlap_requires_an_enabled_prefetch_and_child(self):
        file = self.fixture("input.bin", b"source")
        child = "from pathlib import Path; import sys; Path(sys.argv[1]).touch()"
        marker = self.root / "unexpected child"
        for flags in (("--overlap",),
                      ("--overlap", "--no-prefetch", "--run", sys.executable, "-c", child, marker)):
            with self.subTest(flags=flags):
                result = self.invoke("native", file, *flags)
                self.assertEqual(result.returncode, 2, result.stderr)
                self.assertIn(b"--overlap requires --run", result.stderr)
                self.assertFalse(marker.exists())

    def test_report_collisions_leave_files_untouched_without_launching(self):
        file = self.fixture("input.bin", b"source")
        plan = self.plan(file, [[0, 2]])
        existing = self.fixture("existing report.json", b"previous report")
        child = "from pathlib import Path; import sys; Path(sys.argv[1]).touch(); sys.exit(7)"
        marker = self.root / "unexpected child"
        for conflict in (file, plan, existing):
            original = conflict.read_bytes()
            for name in self.commands:
                with self.subTest(implementation=name, conflict=conflict.name):
                    result = self.invoke(name, file, "--range-plan", plan, "--report-json", conflict,
                                         "--run", sys.executable, "-c", child, marker)
                    self.assertEqual(result.returncode, 2, result.stderr)
                    self.assertIn(b"--report-json", result.stderr)
                    self.assertEqual(conflict.read_bytes(), original)
                    self.assertFalse(marker.exists())

    def test_child_created_report_is_never_truncated(self):
        file = self.fixture("input.bin", b"source")
        child = (
            "from pathlib import Path; import sys; "
            "path=Path(sys.argv[1]); "
            "f=path.open('xb'); f.write(b'created by child'); f.close(); sys.exit(7)"
        )
        for name in self.commands:
            with self.subTest(implementation=name):
                output = self.root / f"{name}-late.json"
                result = self.invoke(name, file, "--no-prefetch", "--report-json", output,
                                     "--run", sys.executable, "-c", child, output)
                self.assertEqual(result.returncode, CHILD_EXIT, result.stderr)
                self.assertEqual(output.read_bytes(), b"created by child")

    def test_invalid_ranges_are_rejected_before_the_child_launches(self):
        file = self.fixture("small.pack", bytes(8 * KIB))
        child = "from pathlib import Path; import sys; Path(sys.argv[1]).touch(); sys.exit(7)"
        marker = self.root / "unexpected child"
        cases = {
            "negative offset": [[-1, 1]],
            "negative length": [[0, -1]],
            "zero length": [[0, 0]],
            "beyond end": [[8 * KIB - 1, 2]],
            "overlap": [[16, 4], [12, 8]],
            "oversized offset": [[1 << 64, 1]],
            "oversized length": [[1, 1 << 64]],
            "overflowing interval": [[1, (1 << 64) - 1]],
        }
        launch_modes = [(name, ()) for name in self.commands] + [("native", ("--overlap",))]
        for case, ranges in cases.items():
            plan = self.plan(file, ranges)
            for name, flags in launch_modes:
                with self.subTest(implementation=name, flags=flags, invalid_range=case):
                    result = self.invoke(name, file, *flags, "--range-plan", plan,
                                         "--run", sys.executable, "-c", child, marker)
                    self.assertEqual(result.returncode, 1, result.stderr)
                    self.assertFalse(marker.exists())
        wrong_size = self.plan(file, [[0, 1]], size=(1 << 32))
        malformed = self.fixture("malformed plan.json", b"{")
        for name, flags in launch_modes:
            with self.subTest(implementation=name, flags=flags, invalid_range="stale source size"):
                result = self.invoke(name, file, *flags, "--range-plan", wrong_size,
                                     "--run", sys.executable, "-c", child, marker)
                self.assertEqual(result.returncode, 1, result.stderr)
                self.assertFalse(marker.exists())
        result = self.invoke("native", file, "--overlap", "--range-plan", malformed,
                             "--run", sys.executable, "-c", child, marker)
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertFalse(marker.exists())
        self.assertEqual(file.stat().st_size, 8 * KIB)

    def enable_file_feature(self, windows, target, code, description, source=None):
        try:
            windows.control(target, code, source)
        except OSError as error:
            if getattr(error, "winerror", None) in (1, 50):  # Unsupported filesystem operation.
                self.skipTest(f"fixture volume does not support {description}: {error}")
            raise

    def assert_ordinary_fixture(self, windows, file):
        flags = windows.attributes(file)
        if flags & (FILE_ATTRIBUTE_SPARSE_FILE | FILE_ATTRIBUTE_COMPRESSED):
            self.skipTest("fixture directory does not produce ordinary, uncompressed files")

    def assert_buffered_plan(self, name, file, ordinary, ranges, expected_bytes):
        plan = self.plan(file, ranges)
        result = self.invoke(name, file, ordinary, "--budget-mib", "1", "--range-plan", plan)
        self.assertEqual(result.returncode, 0, result.stderr)
        remaining = MIB - expected_bytes
        self.assertEqual(self.report_facts(self.report(result.stdout)), {
            "requested_bytes": remaining, "buffered_bytes": expected_bytes, "budget_bytes": MIB,
            "files": [(file.resolve(), 0, expected_bytes, 0), (ordinary.resolve(), remaining, 0, 1)],
        })

    @unittest.skipUnless(os.environ.get("RBC_TEST_SPARSE_PREFETCH") == "1",
                         "set RBC_TEST_SPARSE_PREFETCH=1 to exercise real sparse extents")
    def test_sparse_plan_reads_only_allocated_intersections(self):
        windows = WindowsFixture()
        size = 2 * MIB
        tail_offset = size - 7 * KIB
        tail_data = (b"allocated tail contents\n" * 150)[:3 * KIB]
        ranges = [[size - 80 * KIB, 16 * KIB], [tail_offset, 5 * KIB]]
        samples = [(ranges[0][0], 256), (tail_offset, len(tail_data))]
        ordinary = self.fixture("handoff input.bin", bytes(MIB))
        self.assert_ordinary_fixture(windows, ordinary)
        for name in self.commands:
            for populated in (False, True):
                with self.subTest(implementation=name, allocated_tail=populated):
                    file = self.root / f"sparse {name}-{populated}.pack"
                    with file.open("xb+") as target:
                        self.enable_file_feature(windows, target, 0x000900C4, "sparse files")
                        self.assertTrue(windows.attributes(file) & FILE_ATTRIBUTE_SPARSE_FILE)
                        target.truncate(size)
                        # CRT truncate can physically write zeroes when growing a file.
                        self.enable_file_feature(windows, target, 0x000980C8,
                                                 "sparse zero ranges", ZeroRange(0, size))
                        if populated:
                            target.seek(tail_offset)
                            target.write(tail_data)
                        target.flush()
                        os.fsync(target.fileno())
                        try:
                            extents = windows.allocated_ranges(target, size)
                        except OSError as error:
                            if getattr(error, "winerror", None) in (1, 50):
                                self.skipTest(f"fixture volume cannot enumerate sparse extents: {error}")
                            raise

                    # Use the filesystem's extent granularity. The initialized tail may occupy
                    # sectors outside the bytes written, but the plan must bound those reads.
                    expected = sum(
                        max(0, min(start + length, offset + extent_length) - max(start, offset))
                        for start, length in ranges
                        for offset, extent_length in extents
                    )
                    if populated:
                        self.assertGreater(expected, 0)
                    else:
                        self.assertEqual(extents, [])
                        self.assertEqual(expected, 0)
                    chosen_data = tail_data if populated else bytes(len(tail_data))
                    digest = hashlib.sha256(bytes(256) + chosen_data).hexdigest()
                    self.assertEqual(sample_digest(file, samples), digest)
                    disk_before = windows.disk_bytes(file)
                    self.assertLess(disk_before, MIB)

                    self.assert_buffered_plan(name, file, ordinary, ranges, expected)

                    self.assertEqual(file.stat().st_size, size)
                    self.assertTrue(windows.attributes(file) & FILE_ATTRIBUTE_SPARSE_FILE)
                    self.assertEqual(windows.disk_bytes(file), disk_before)
                    self.assertEqual(sample_digest(file, samples), digest)

    @unittest.skipUnless(os.environ.get("RBC_TEST_COMPRESSED_PREFETCH") == "1",
                         "set RBC_TEST_COMPRESSED_PREFETCH=1 to exercise an NTFS-compressed file")
    def test_compressed_plan_uses_buffered_reads_without_mapping(self):
        windows = WindowsFixture()
        size = 192 * KIB
        pattern = b"RAMBlockCache compression test\n"
        data = (pattern * (size // len(pattern) + 1))[:size]
        ranges = [[4 * KIB + 3, 6 * KIB], [64 * KIB + 1, 5 * KIB]]
        samples = [(offset, min(length, 2048)) for offset, length in ranges]
        digest = hashlib.sha256(b"".join(data[offset:offset + length]
                                         for offset, length in samples)).hexdigest()
        ordinary = self.fixture("compression handoff input.bin", bytes(MIB))
        self.assert_ordinary_fixture(windows, ordinary)
        for name in self.commands:
            with self.subTest(implementation=name):
                file = self.root / f"compressed {name}.pack"
                with file.open("xb+") as target:
                    self.enable_file_feature(windows, target, 0x0009C040, "NTFS compression",
                                             wintypes.USHORT(1))
                    target.write(data)
                    target.flush()
                    os.fsync(target.fileno())
                flags = windows.attributes(file)
                self.assertTrue(flags & FILE_ATTRIBUTE_COMPRESSED)
                self.assertFalse(flags & FILE_ATTRIBUTE_SPARSE_FILE)
                disk_before = windows.disk_bytes(file)
                self.assertLess(disk_before, size)
                self.assertEqual(sample_digest(file, samples), digest)

                self.assert_buffered_plan(name, file, ordinary, ranges,
                                          sum(length for _, length in ranges))

                self.assertEqual(file.stat().st_size, size)
                self.assertEqual(windows.attributes(file), flags)
                self.assertEqual(windows.disk_bytes(file), disk_before)
                self.assertEqual(sample_digest(file, samples), digest)

    @unittest.skipUnless(os.environ.get("RBC_TEST_LARGE_PREFETCH") == "1",
                         "set RBC_TEST_LARGE_PREFETCH=1 to write one 65 MiB ordinary fixture")
    def test_single_unaligned_range_crosses_large_view_boundary(self):
        windows = WindowsFixture()
        size = 65 * MIB
        file = self.root / "large ordinary fixture.bin"
        block = bytes(MIB)
        with file.open("xb") as target:
            self.assert_ordinary_fixture(windows, file)
            for _ in range(size // len(block)):
                target.write(block)
        self.assertEqual(file.stat().st_size, size)

        offset = 4 * KIB + 3
        budget = 64 * MIB
        # The range reaches EOF, but the budget truncates its tail. Because offset != 0,
        # the first full-size view cannot satisfy the whole 64 MiB budget by itself.
        plan = self.plan(file, [[offset, size - offset]])
        expected = {"requested_bytes": budget, "buffered_bytes": 0, "budget_bytes": budget,
                    "files": [(file.resolve(), budget, 0, 2)]}
        for name in self.commands:
            with self.subTest(implementation=name):
                result = self.invoke(name, file, "--budget-mib", "64", "--range-plan", plan)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual(self.report_facts(self.report(result.stdout)), expected)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path, help="built native application prefetch launcher")
    args, unittest_args = parser.parse_known_args()
    NativeAppPrewarmTest.native_exe = args.exe.resolve(strict=True)
    if not NativeAppPrewarmTest.native_exe.is_file():
        parser.error("exe must be a file")
    unittest.main(argv=[sys.argv[0], *unittest_args])
