import ctypes
from ctypes import wintypes
import io
import json
import mmap
import os
from pathlib import Path
import runpy
import stat
import subprocess
import sys
import tempfile
import unittest
from types import SimpleNamespace
from unittest.mock import Mock, patch


HELPER = Path(__file__).resolve().parents[2] / "src" / "scripts" / "v12_app_prewarm.py"


@unittest.skipUnless(os.name == "nt", "Windows prefetch launcher")
class PrefetchLauncherTest(unittest.TestCase):
    def test_sparse_file_reads_only_existing_extents_and_preserves_holes(self):
        import msvcrt

        windows = runpy.run_path(str(HELPER))["WindowsPrefetch"]()
        set_sparse = 0x900C4
        grain = 64 * 1024
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            sparse = root / "sparse.bin"
            normal = root / "normal.bin"
            normal.write_bytes(b"a" * grain)
            with sparse.open("w+b", buffering=0) as source:
                handle = msvcrt.get_osfhandle(source.fileno())
                returned = wintypes.DWORD()
                if not windows.device_control(handle, set_sparse, None, 0, None, 0,
                                              ctypes.byref(returned), None):
                    self.skipTest(f"sparse files unsupported: {ctypes.get_last_error()}")
                source.truncate(4 * grain)
                zero_range = (ctypes.c_int64 * 2)(0, 4 * grain)
                if not windows.device_control(handle, 0x000980C8, ctypes.byref(zero_range),
                                              ctypes.sizeof(zero_range), None, 0,
                                              ctypes.byref(returned), None):
                    raise ctypes.WinError(ctypes.get_last_error())
                self.assertTrue(os.fstat(source.fileno()).st_file_attributes
                                & stat.FILE_ATTRIBUTE_SPARSE_FILE)
                before = list(windows._allocated_ranges(handle, 0, 4 * grain))
                self.assertEqual(before, [])

            with patch.object(windows, "create_mapping", wraps=windows.create_mapping) as create_map:
                result = windows.files([sparse, normal], grain)
                self.assertEqual(create_map.call_count, 1)
            self.assertEqual(
                [(row["requested_bytes"], row["buffered_bytes"], row["mapped_views"]) for row in result],
                [(0, 0, 0), (grain, 0, 1)],
            )
            with sparse.open("r+b", buffering=0) as source:
                handle = msvcrt.get_osfhandle(source.fileno())
                self.assertEqual(list(windows._allocated_ranges(handle, 0, 4 * grain)), before)
                source.seek(grain)
                source.write(b"x" * 4096)
                expected = sum(length for _, length in windows._allocated_ranges(handle, 0, 4 * grain))
            self.assertGreater(expected, 0)
            self.assertLess(expected, 4 * grain)
            with patch.object(windows, "create_mapping") as create_map:
                result = windows.files([sparse], 4 * grain)[0]
                self.assertEqual(result["buffered_bytes"], expected)
                self.assertEqual(result["requested_bytes"], 0)
                self.assertEqual(result["mapped_views"], 0)
                self.assertEqual(windows.file(sparse, 1024), 1024)
                create_map.assert_not_called()
            with sparse.open("rb", buffering=0) as source:
                handle = msvcrt.get_osfhandle(source.fileno())
                self.assertEqual(sum(length for _, length in windows._allocated_ranges(
                    handle, 0, 4 * grain)), expected)

    def test_allocated_ranges_continue_after_more_data_and_clip_bounds(self):
        windows = runpy.run_path(str(HELPER))["WindowsPrefetch"]()
        pages = iter([(False, 100, 500), (True, 700, 300)])
        queries = []

        def device_control(handle, option, query, input_size, output, output_size, received, pending):
            queries.append((handle, query._obj.offset, query._obj.length))
            success, offset, length = next(pages)
            output[0].offset = offset
            output[0].length = length
            received._obj.value = input_size
            ctypes.set_last_error(234)
            return success

        windows.device_control = device_control
        self.assertEqual(list(windows._allocated_ranges(42, 200, 700)), [(200, 400), (700, 200)])
        self.assertEqual(queries, [(42, 200, 700), (42, 600, 300)])

    def test_invalid_pagination_fails_and_eof_keeps_read_bytes(self):
        windows = runpy.run_path(str(HELPER))["WindowsPrefetch"]()

        def no_progress(*args):
            ctypes.set_last_error(234)
            return False

        windows.device_control = no_progress
        with self.assertRaisesRegex(OSError, "did not advance"):
            list(windows._allocated_ranges(123, 0, 32))
        report = {"buffered_bytes": 0}
        windows._read_ranges(io.BytesIO(b"x"), 123, [(0, 32)], 32, False, report)
        self.assertEqual(report["buffered_bytes"], 1)

    def test_io_failure_keeps_actual_buffered_bytes_and_no_unsubmitted_requests(self):
        module = runpy.run_path(str(HELPER))
        windows = module["WindowsPrefetch"]()
        windows.prefetch = Mock()

        def stage_file(path, ranges, size, budget, views, spans, report):
            if path.name == "ordinary.bin":
                return 8192
            report["buffered_bytes"] = 4096
            raise OSError("buffered read failed")

        windows._prefetch_file = stage_file
        with self.assertRaises(module["PrefetchError"]) as error:
            windows.files([Path("ordinary.bin"), Path("compressed.bin")], 16384)
        self.assertEqual([(file["requested_bytes"], file["buffered_bytes"])
                          for file in error.exception.files], [(0, 0), (0, 4096)])
        windows.prefetch.assert_not_called()

    def test_compressed_file_consumes_shared_budget_without_mapping(self):
        windows = runpy.run_path(str(HELPER))["WindowsPrefetch"]()
        pretend_os = SimpleNamespace(fstat=lambda _: SimpleNamespace(
            st_size=16384, st_file_attributes=stat.FILE_ATTRIBUTE_COMPRESSED))
        with tempfile.TemporaryDirectory() as directory:
            fixture = Path(directory) / "compressed.bin"
            fixture.write_bytes(b"x" * 16384)
            with patch.dict(windows._prefetch_file.__globals__, {"os": pretend_os}), \
                    patch.object(windows, "create_mapping") as create_map, \
                    patch.object(windows, "device_control") as device_control, \
                    patch.object(windows, "prefetch") as prefetch:
                result = windows.files([fixture], 6144, [(4096, 4096), (12288, 4096)])[0]
        self.assertEqual(result["requested_bytes"], 0)
        self.assertEqual(result["buffered_bytes"], 6144)
        self.assertEqual(result["mapped_views"], 0)
        create_map.assert_not_called()
        device_control.assert_not_called()
        prefetch.assert_not_called()

    def test_measured_ranges_share_views_without_prefetching_gaps(self):
        windows = runpy.run_path(str(HELPER))["WindowsPrefetch"]()
        with tempfile.TemporaryDirectory() as directory:
            fixture = Path(directory) / "fixture.bin"
            fixture.write_bytes(bytes(160 * 1024))
            ranges = [(4096, 4096), (12 * 1024, 4096), (128 * 1024, 4096)]
            result = windows.files([fixture], 12 * 1024, ranges, fixture.stat().st_size)
            self.assertEqual(result[0]["requested_bytes"], 12 * 1024)
            self.assertEqual(result[0]["mapped_views"], 1)

            with patch.dict(windows._map_ranges.__globals__, {"MAX_VIEW_SPAN": 64 * 1024}):
                result = windows.files([fixture], 10 * 1024, ranges, fixture.stat().st_size)
            self.assertEqual(result[0]["requested_bytes"], 10 * 1024)
            self.assertEqual(result[0]["mapped_views"], 2)

    def test_large_unaligned_range_respects_view_size_and_shared_budget(self):
        windows = runpy.run_path(str(HELPER))["WindowsPrefetch"]()
        granularity = mmap.ALLOCATIONGRANULARITY
        limit = 2 * granularity
        data = bytes(range(251)) * ((8 * granularity) // 251 + 1)
        calls = []
        windows.create_mapping = Mock(return_value=123)
        windows.close = Mock()
        windows.unmap = Mock()

        def map_view(mapping, access, high, low, length):
            self.assertEqual(mapping, 123)
            self.assertLessEqual(length, limit)
            self.assertEqual(low % granularity, 0)
            address = (len(calls) + 1) * limit
            calls.append((address, (high << 32) + low, length))
            return address

        windows.map_view = Mock(side_effect=map_view)
        windows.current_process = Mock(return_value=456)

        def prefetch(process, count, entries, flags):
            self.assertEqual((process, flags), (456, 0))
            windows.unmap.assert_not_called()
            actual = []
            for entry in entries:
                matches = [
                    base + entry.address - address
                    for address, base, length in calls
                    if address <= entry.address and entry.address + entry.length <= address + length
                ]
                self.assertEqual(len(matches), 1)
                actual.append((matches[0], entry.length))
            self.assertEqual(count, 4)
            self.assertEqual(actual, [
                (granularity // 4, limit - granularity // 4),
                (limit, granularity // 4),
                (3 * granularity, 1024),
                (5 * granularity + 64, 768),
            ])
            self.assertEqual(
                b"".join(data[start:start + length] for start, length in actual),
                data[granularity // 4:granularity // 4 + limit]
                + data[3 * granularity:3 * granularity + 1024]
                + data[5 * granularity + 64:5 * granularity + 832],
            )
            return True

        windows.prefetch = Mock(side_effect=prefetch)
        with tempfile.TemporaryDirectory() as directory:
            fixture = Path(directory) / "fixture.bin"
            fixture.write_bytes(data)
            ranges = [(granularity // 4, limit), (3 * granularity, 1024),
                      (5 * granularity + 64, 2048)]
            with patch.dict(windows._map_ranges.__globals__, {"MAX_VIEW_SPAN": limit}):
                result = windows.files([fixture], limit + 1792, ranges)
        self.assertEqual(result[0]["requested_bytes"], limit + 1792)
        self.assertEqual(result[0]["mapped_views"], 3)
        windows.prefetch.assert_called_once()
        windows.close.assert_called_once_with(123)
        self.assertEqual([call.args[0] for call in windows.unmap.call_args_list],
                         [address for address, _, _ in reversed(calls)])

    def test_mapping_failure_releases_previous_views_without_prefetching(self):
        windows = runpy.run_path(str(HELPER))["WindowsPrefetch"]()
        limit = mmap.ALLOCATIONGRANULARITY
        windows.create_mapping = Mock(return_value=123)
        windows.map_view = Mock(side_effect=[limit, 0])
        windows.close = Mock()
        windows.unmap = Mock()
        windows.prefetch = Mock()
        with tempfile.TemporaryDirectory() as directory:
            fixture = Path(directory) / "fixture.bin"
            fixture.write_bytes(bytes(2 * limit))
            with patch.dict(windows._map_ranges.__globals__, {"MAX_VIEW_SPAN": limit}):
                with self.assertRaises(OSError):
                    windows.files([fixture], 2 * limit)
        windows.unmap.assert_called_once_with(limit)
        windows.close.assert_called_once_with(123)
        windows.prefetch.assert_not_called()

    def test_command_delimiter_output_and_exit_code(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = Path(directory) / "fixture.bin"
            fixture.write_bytes(b"fixture")
            child = "import json,sys; print(json.dumps(sys.argv[1:])); sys.exit(7)"
            result = subprocess.run(
                [sys.executable, str(HELPER), str(fixture), "--no-prefetch", "--run",
                 sys.executable, "-c", child, "--", "a path with spaces"],
                capture_output=True,
                check=False,
            )
        self.assertEqual(result.returncode, 7, result.stderr)
        self.assertEqual(json.loads(result.stdout), ["--", "a path with spaces"])
        report = json.loads(result.stderr)
        self.assertEqual(report["application"]["exit_code"], 7)
        self.assertFalse(report["prefetch_enabled"])
        self.assertEqual(report["requested_bytes"], 0)
        self.assertEqual(report["buffered_bytes"], 0)

    def test_independent_report_preserves_child_stderr_and_exit(self):
        with tempfile.TemporaryDirectory() as directory:
            fixture = Path(directory) / "fixture.bin"
            fixture.write_bytes(b"fixture")
            report = Path(directory) / "report.json"
            result = subprocess.run(
                [sys.executable, str(HELPER), str(fixture), "--no-prefetch", "--report-json", str(report),
                 "--run", sys.executable, "-c", "import sys; print('diagnostic', file=sys.stderr); sys.exit(7)"],
                capture_output=True,
                check=False,
            )
            payload = json.loads(report.read_text(encoding="utf-8"))
        self.assertEqual(result.returncode, 7)
        self.assertEqual(result.stderr.strip(), b"diagnostic")
        self.assertEqual(payload["application"]["exit_code"], 7)

    def test_report_cannot_overwrite_input_plan_or_existing_report(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            fixture, plan, report = (root / name for name in ("input.pack", "plan.json", "report.json"))
            for path in (fixture, plan, report):
                path.write_bytes(b"original")
            for conflict in (fixture, plan, report):
                with self.subTest(conflict=conflict):
                    result = subprocess.run(
                        [sys.executable, str(HELPER), str(fixture), "--no-prefetch",
                         "--range-plan", str(plan), "--report-json", str(conflict),
                         "--run", sys.executable, "-c", "raise SystemExit(7)"],
                        capture_output=True,
                        check=False,
                    )
                    self.assertEqual(result.returncode, 2, result.stderr)
                    self.assertIn(b"--report-json", result.stderr)
                    self.assertEqual(conflict.read_bytes(), b"original")


if __name__ == "__main__":
    unittest.main()
