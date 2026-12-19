import ctypes
from contextlib import redirect_stderr, redirect_stdout
import hashlib
import io
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import Mock, patch

from v12_read_benchmark import (
    IO_TIMEOUT_MS, PENDING, WAIT_TIMEOUT, Overlapped, main, read_passes, request_bypass_io,
    request_metadata, summarize_trial, wait_io, measurement,
)


class OverlappedTests(unittest.TestCase):
    def test_completed_read_preserves_byte_count(self):
        pending = Overlapped()

        def complete(source, operation, count, timeout, alertable):
            self.assertEqual(source, 8)
            self.assertIs(operation._obj, pending)
            self.assertEqual(timeout, IO_TIMEOUT_MS)
            self.assertFalse(alertable)
            count._obj.value = 4096
            return True

        self.assertEqual(wait_io(complete, 8, pending), 4096)

    def test_timed_out_bypass_request_is_canceled_and_drained(self):
        result = Mock(return_value=False)
        cancel = Mock()
        drain = Mock()
        with (
            patch('v12_read_benchmark.bind', return_value=Mock(return_value=False)),
            patch('v12_read_benchmark.ctypes.get_last_error',
                  side_effect=[PENDING, WAIT_TIMEOUT], create=True),
            self.assertRaises(TimeoutError),
        ):
            request_bypass_io(None, 8, 9, 3, result, cancel, drain)

        cancel.assert_called_once()
        drain.assert_called_once()
        self.assertIs(cancel.call_args.args[1]._obj, drain.call_args.args[1]._obj)
        self.assertTrue(drain.call_args.args[3])

    def test_metadata_request_validates_exact_wire_replies(self):
        for kind, code, payload, expected in (
            ("compression", 0x0009003C, struct.pack("<H", 0), {"compression_format": 0}),
            ("allocated-ranges", 0x000940CF, struct.pack("<qq", 0, 4096),
             {"allocated_offset": 0, "allocated_length": 4096}),
        ):
            def submit(source, control_code, request, size, output, capacity, count, operation):
                self.assertEqual((source, control_code, capacity), (8, code, len(payload)))
                self.assertEqual(operation._obj.event, 9)
                self.assertIsNone(count)
                if kind == "compression":
                    self.assertIsNone(request)
                    self.assertEqual(size, 0)
                else:
                    self.assertEqual(size, 16)
                    self.assertEqual(struct.unpack("<qq", request), (0, 4096))
                ctypes.memmove(output, payload, len(payload))
                return True

            with self.subTest(kind=kind), patch("v12_read_benchmark.bind", return_value=submit):
                for count in (len(payload), len(payload) - 1, len(payload) + 1):
                    cancel, drain = Mock(), Mock()
                    with patch("v12_read_benchmark.wait_io", return_value=count):
                        if count == len(payload):
                            self.assertEqual(
                                request_metadata(None, 8, 9, kind, 4096, Mock(), cancel, drain),
                                {"returned_bytes": len(payload), **expected},
                            )
                        else:
                            with self.assertRaisesRegex(ValueError, "returned"):
                                request_metadata(None, 8, 9, kind, 4096, Mock(), cancel, drain)
                    cancel.assert_not_called()
                    drain.assert_not_called()

    def test_metadata_rejects_invalid_values_even_when_reply_length_matches(self):
        for kind, payload, message in (
            ("compression", struct.pack("<H", 1), "unexpected compression format"),
            ("allocated-ranges", struct.pack("<qq", 0, 2048), "full non-sparse fixture range"),
        ):
            def submit(source, code, request, size, output, capacity, count, operation):
                ctypes.memmove(output, payload, len(payload))
                return True

            with (
                self.subTest(kind=kind),
                patch("v12_read_benchmark.bind", return_value=submit),
                patch("v12_read_benchmark.wait_io", return_value=len(payload)),
                self.assertRaisesRegex(ValueError, message),
            ):
                request_metadata(None, 8, 9, kind, 4096, Mock(), Mock(), Mock())

    def test_metadata_query_timeout_holds_buffers_until_cancel_and_drain(self):
        def submit(source, code, request, size, output, capacity, count, operation):
            self.assertEqual(struct.unpack("<qq", request), (0, 4096))
            pending.append(operation._obj)
            pointers.append((ctypes.addressof(request), ctypes.addressof(output)))
            return False

        def complete(source, operation, count, wait):
            self.assertIs(operation._obj, pending[0])
            self.assertTrue(wait)
            self.assertEqual(ctypes.string_at(pointers[0][0], 16), struct.pack("<qq", 0, 4096))
            ctypes.memmove(pointers[0][1], struct.pack("<qq", 0, 4096), 16)
            return True

        pending, pointers = [], []
        cancel = Mock()
        drain = Mock(side_effect=complete)
        with (
            patch("v12_read_benchmark.bind", return_value=submit),
            patch("v12_read_benchmark.ctypes.get_last_error",
                  side_effect=[PENDING, WAIT_TIMEOUT], create=True),
            self.assertRaises(TimeoutError),
        ):
            request_metadata(None, 8, 9, "allocated-ranges", 4096, Mock(return_value=False), cancel, drain)
        cancel.assert_called_once()
        drain.assert_called_once()

    def test_metadata_query_uses_same_handle_between_requested_passes(self):
        actions = []
        block = b"r" * 4096

        def read(handle, address, length, transferred, overlapped):
            self.assertEqual(handle, 8)
            self.assertEqual(length, len(block))
            ctypes.memmove(address, block, length)
            actions.append("read")
            return True

        def metadata(kernel, source, event, kind, length, result, cancel, drain):
            self.assertEqual((source, event, kind, length), (8, 9, "compression", len(block)))
            actions.append("query")
            return {"returned_bytes": 2, "compression_format": 0}

        bindings = {
            "CreateFileW": Mock(return_value=8), "CreateEventW": Mock(return_value=9), "CloseHandle": Mock(),
            "ReadFile": read, "GetOverlappedResultEx": Mock(), "GetOverlappedResult": Mock(), "CancelIoEx": Mock(),
        }
        query = {}
        with (
            patch("v12_read_benchmark.ctypes.WinDLL", return_value=Mock(), create=True),
            patch("v12_read_benchmark.bind", side_effect=lambda _, name, *_args: bindings[name]),
            patch("v12_read_benchmark.wait_io", return_value=len(block)),
            patch("v12_read_benchmark.request_metadata", side_effect=metadata),
        ):
            results = read_passes("fixture", "direct", len(block), 3, block_bytes=len(block),
                                  metadata_query="compression", metadata_query_after=2, metadata_result=query)
        bindings["CreateFileW"].assert_called_once()
        self.assertEqual(actions, ["read", "read", "query", "read"])
        self.assertEqual(query, {"kind": "compression", "after_pass": 2,
                                 "returned_bytes": 2, "compression_format": 0})
        self.assertEqual([row["sha256"] for row in results], [hashlib.sha256(block).hexdigest()] * 3)


class ReportTests(unittest.TestCase):
    def test_admission_reset_invalidates_live_report(self):
        digest = hashlib.sha256(bytes(4096)).hexdigest()
        sample = measurement(digest, 4096, 50000, [50000])
        stdout, stderr = io.StringIO(), io.StringIO()
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.bin"
            path.write_bytes(bytes(4096))
            arguments = ["benchmark", "run", str(path), "--label", "reset", "--mode", "direct",
                         "--block-kib", "4", "--passes", "2", "--sha256", digest, "--admission"]
            with (
                patch("sys.argv", arguments),
                patch("v12_read_benchmark.read_passes", return_value=[sample, sample]),
                patch("v12_read_benchmark.v12_admission", side_effect=[{"open_sections": 2}, {"open_sections": 1}]),
                redirect_stdout(stdout), redirect_stderr(stderr),
                self.assertRaises(SystemExit) as error,
            ):
                main()
        self.assertEqual(error.exception.code, 1)
        self.assertIn("admission", stderr.getvalue())
        self.assertEqual(stdout.getvalue(), "")

    def test_summary_keeps_admission_and_rejects_impossible_deltas(self):
        digest = "a" * 64
        sample = measurement(digest, 4096, 50000, [50000])
        row = dict(label="admission", bytes=4096, passes=2, fixture_sha256=digest,
                   measurements=[sample, sample], admission_deltas={"open_admitted": 0, "open_sections": 1})
        self.assertEqual(summarize_trial(row)["admission_deltas"], row["admission_deltas"])
        for field in ("admission_deltas", "v12_deltas", "v12_before_query_deltas", "v12_after_query_deltas"):
            for bad in (None, {}, {"counter": -1}, {"counter": 1 << 64}, {"counter": True}, {"counter": 0.1}):
                with self.subTest(field=field, bad=bad), self.assertRaisesRegex(ValueError, field):
                    summarize_trial({**row, field: bad})

    def test_latency_cannot_exceed_entire_pass_even_for_legacy_reports(self):
        digest = "a" * 64
        sample = measurement(digest, 4096, 50001, [50001])
        row = dict(label="one-read", bytes=4096, passes=2, fixture_sha256=digest)
        for legacy in (False, True):
            if legacy:
                del sample["timed_ns"]
            summarize_trial({**row, "measurements": [sample, sample]})
            with self.subTest(legacy=legacy), self.assertRaisesRegex(ValueError, "latency"):
                summarize_trial({**row, "measurements": [sample, {**sample, "p95_read_us": 50.002}]})

    def test_failed_hit_requirement_keeps_admission_evidence(self):
        digest = hashlib.sha256(bytes(4096)).hexdigest()
        sample = {"sha256": digest, "mib_per_s": 10.0, "p95_read_us": 20.0}
        before = {"read_requests": 1, "read_hits": 0, "read_hit_bytes": 0}
        after = {**before, "read_requests": 3}
        stdout, stderr = io.StringIO(), io.StringIO()
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.bin"
            path.write_bytes(bytes(4096))
            arguments = ["benchmark", "run", str(path), "--label", "evidence", "--mode", "direct",
                         "--block-kib", "4", "--passes", "2", "--sha256", digest,
                         "--require-hit", "--admission"]
            with (
                patch("sys.argv", arguments),
                patch("v12_read_benchmark.read_passes", return_value=[sample, sample]),
                patch("v12_read_benchmark.v12_stats", side_effect=[before, after]),
                patch("v12_read_benchmark.v12_admission", side_effect=[{"open_sections": 2}, {"open_sections": 3}]),
                redirect_stdout(stdout), redirect_stderr(stderr),
                self.assertRaises(SystemExit) as error,
            ):
                main()
        self.assertEqual(error.exception.code, 1)
        report = json.loads(stdout.getvalue())
        self.assertEqual(report["admission_deltas"], {"open_sections": 1})
        self.assertEqual(report["v12_deltas"]["read_requests"], 2)
        self.assertIn(report["require_hit_error"], stderr.getvalue())
        with self.assertRaisesRegex(ValueError, "did not report any cache hits"):
            summarize_trial(report)

    def test_timer_and_legacy_throughput_report_the_same_duration(self):
        digest = "a" * 64
        samples = [measurement(digest, 2 << 20, ms * 1_000_000, [1000]) for ms in (20, 2, 8)]
        for sample in samples:
            sample["worker_sha256"] = [digest, digest]
        row = dict(label="pair", workers=2, bytes=1 << 20, fixture_sha256=digest,
                   passes=3, measurements=samples, measurement="concurrent_io_and_digest_wall_time")
        summary = summarize_trial(row)
        self.assertEqual(summary["hot_median_timed_ms"], 5)
        self.assertEqual(summary["hot_max_timed_ms"], 8)
        self.assertEqual(summary["first_pass_timed_ms"], 20)
        for sample in samples:
            del sample["timed_ns"]
        self.assertEqual(summarize_trial(row), summary)
        samples[0]["timed_ns"] = 100
        with self.assertRaisesRegex(ValueError, "inconsistent timer"):
            summarize_trial(row)

    def test_invalid_pass_cannot_contribute_to_the_summary(self):
        expected = "a" * 64
        sample = {"sha256": expected, "mib_per_s": 35.0, "p95_read_us": 22.0}
        row = {"label": "fixture", "fixture_sha256": expected, "passes": 2, "measurements": [sample, sample]}
        self.assertEqual(summarize_trial(row)["hot_mib_per_s"], 35.0)
        for bad, message in (
            ([], "incomplete"),
            ([sample, {**sample, "sha256": "b" * 64}], "digest"),
            ([sample, {**sample, "mib_per_s": float("nan")}], "timing"),
        ):
            with self.subTest(message=message), self.assertRaisesRegex(ValueError, message):
                summarize_trial({**row, "measurements": bad})


if __name__ == '__main__':
    unittest.main()
