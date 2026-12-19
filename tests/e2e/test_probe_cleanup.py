"""Offline fault injection for probes. No driver, network or disk fixture required."""
import contextlib
import ctypes
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import struct
import sys
from types import SimpleNamespace
import unittest
from unittest import mock


MB = 1 << 20
DIGEST = hashlib.sha256(b"fixture").hexdigest()
STATS = {"InstanceCount": 1, "ReadReq": 7, "ReadHit": 3, "CurBytes": 1, "ChunkCount": 1}
ARGS = ["--size-mb", "1", "--loops", "1"]


def load(name):
    path = Path(__file__).resolve().parents[2] / "tools" / f"probe_{name}.py"
    spec = importlib.util.spec_from_file_location(name, path)
    mod = importlib.util.module_from_spec(spec)
    with mock.patch.object(ctypes, "WinDLL", create=True):
        spec.loader.exec_module(mod)
    mod.os = mock.Mock(path=mock.Mock(wraps=os.path), environ={})
    mod.os.path.exists.return_value = False
    mod.os.getpid.return_value = 123
    mod.os.urandom.return_value = b"fixture"
    mod.shutil = mock.Mock()
    mod.open = mock.mock_open()
    mod.time = mock.Mock()
    mod.time.time.return_value = mod.time.perf_counter.return_value = 1.0
    mod.tempfile = mock.MagicMock()
    mod.tempfile.TemporaryDirectory.return_value.__enter__.return_value = "owned"
    mod.rpc = mock.Mock(side_effect=AssertionError("unexpected RPC"))
    return mod


class ProbeTests(unittest.TestCase):
    def invoke(self, mod, args):
        self.output = io.StringIO()
        with (mock.patch.object(sys, "argv", ["probe", *args]),
              contextlib.redirect_stdout(self.output), contextlib.redirect_stderr(io.StringIO())):
            return mod.main()

    def test_empty_runs_rejected_before_io(self):
        for name, args in [
            ("unbuffered_read", ["--passes", "0"]),
            ("through_staleness", ["--mb", "0"]),
            ("write_readback_integrity", ["--loops", "-1"]),
            ("stale_attribution", ["--force", "--loops", "0"]),
            ("disk_truth", ["--size-mb", "0"]),
        ]:
            with self.subTest(probe=name):
                mod = load(name)
                with self.assertRaises(SystemExit) as err:
                    self.invoke(mod, args)
                self.assertEqual(err.exception.code, 2)
                mod.os.makedirs.assert_not_called()
                mod.open.assert_not_called()

    def test_incomplete_read_despite_other_traffic(self):
        for n, expected in [(MB, 0), (MB - 1, 1)]:
            mod = load("unbuffered_read")
            mod.stats = mock.Mock(side_effect=[STATS, dict(STATS, ReadReq=8)])
            mod.unbuffered_read = mock.Mock(return_value=(n, 1.0))
            self.assertEqual(self.invoke(mod, ["--dir", "root", "--mb", "1", "--passes", "1"]), expected)
            mod.open.assert_called_once_with(os.path.join("owned", "probe.bin"), "wb")

    def through(self):
        mod = load("through_staleness")
        mod.stats = mock.Mock(return_value=STATS)
        mod.write_pattern = mock.Mock(side_effect=["A", "B"])
        mod.unbuffered_sha = mock.Mock(side_effect=[(MB, "A"), (MB, "B")])
        mod.rpc = mock.Mock()
        return mod

    def test_no_volume_does_not_delete_preexisting_file(self):
        mod = self.through()
        mod.stats.return_value = {"InstanceCount": 0}
        self.assertEqual(self.invoke(mod, ["--dir", "root"]), 2)
        mod.os.remove.assert_not_called()
        mod.write_pattern.assert_not_called()

    def test_write_oracle_uses_input_only(self):
        mod = load("through_staleness")
        result = mod.write_pattern("test", 1, 42)
        self.assertEqual(result, hashlib.sha256((42).to_bytes(4, "little") * (MB // 4)).hexdigest())
        mod.open.assert_called_once_with("test", "wb")

    def test_flush_and_cleanup_must_succeed_before_pass(self):
        for failure in ["flush", "cleanup"]:
            with self.subTest(failure=failure):
                mod = self.through()
                if failure == "flush":
                    mod.rpc.side_effect = RuntimeError("flush")
                else:
                    mod.tempfile.TemporaryDirectory.return_value.__exit__.side_effect = RuntimeError("cleanup")
                with self.assertRaisesRegex(RuntimeError, failure):
                    self.invoke(mod, ["--dir", "root", "--mb", "1", "--json", "out"])
                self.assertNotIn("VERDICT: PASS", self.output.getvalue())
                mod.open.assert_not_called()

    def test_warmup_mismatch_cannot_pass(self):
        mod = self.through()
        mod.unbuffered_sha.side_effect = [(MB, "wrong"), (MB, "B")]
        self.assertEqual(self.invoke(mod, ["--dir", "root", "--mb", "1"]), 1)

    def test_readback_keeps_write_and_cleanup_failures(self):
        mod = load("write_readback_integrity")
        mod.stats_sample = mock.Mock(return_value=None)
        mod.write_pattern = mock.Mock(side_effect=OSError("write failed"))
        mod.shutil.rmtree.side_effect = PermissionError("locked")
        self.assertEqual(self.invoke(mod, ARGS), 1)
        report = json.loads("".join(c.args[0] for c in mod.open.return_value.write.call_args_list))
        self.assertEqual(report["VERDICT"], "ERROR")
        self.assertEqual(report["error"], "write failed")
        self.assertEqual(report["cleanup_error"], "locked")
        self.assertFalse(mod.os.makedirs.call_args.kwargs["exist_ok"])

    def test_readback_counters_cannot_be_invented(self):
        mod = load("write_readback_integrity")
        mod.stats_sample = mock.Mock(return_value=STATS)  # no WriteReq
        mod.write_pattern = mock.Mock(return_value=1.0)
        mod.unbuffered_sha256 = mock.Mock(return_value=(MB, DIGEST, 1.0))
        self.assertEqual(self.invoke(mod, ARGS), 0)
        report = json.loads("".join(c.args[0] for c in mod.open.return_value.write.call_args_list))
        self.assertFalse(report["counters_verified"])
        self.assertNotIn("dWriteReq", report["rows"][0])

    def test_restore_failure_stops_later_rounds(self):
        for name in ("stale_attribution", "disk_truth"):
            with self.subTest(probe=name):
                mod = load(name)
                read = mock.Mock(return_value=(MB, DIGEST, 1.0))
                mod.unbuffered_sha256 = mod.unbuf_sha = read
                restore = mock.Mock(side_effect=[None, RuntimeError("restore failed")])
                mod.set_attach = mod.set_read = restore
                mod.invalidate = mock.Mock()
                args = ["--force"] if name == "stale_attribution" else []
                self.assertEqual(self.invoke(mod, args + ["--loops", "2", "--size-mb", "1"]), 2)
                self.assertEqual(restore.call_count, 2)
                self.assertEqual(read.call_count, 2)
                mod.invalidate.assert_not_called()

    def test_invalidate_failure_or_mismatch_cannot_pass(self):
        for fault in [None, RuntimeError("invalidate failed")]:
            mod = load("disk_truth")
            mod.set_read = mock.Mock()
            mod.invalidate = mock.Mock(side_effect=fault)
            mod.unbuf_sha = mock.Mock(side_effect=[(MB, DIGEST, 1.0)] * 2 + [(MB, "wrong", 1.0)])
            self.assertEqual(self.invoke(mod, ARGS), 2)

    def test_unaligned_only_mismatch_in_pair(self):
        mod = load("aligned_write")
        mod.stats = mock.Mock(return_value=STATS)
        mod.sha_unbuffered = mock.Mock(side_effect=[(8 * MB, DIGEST), (8 * MB + 512, "wrong")])
        self.assertEqual(self.invoke(mod, []), 2)

    def test_unwind_control_live_and_frame_required(self):
        pe = SimpleNamespace(rts=[(0xe000, 0xe010, 5)], secname=lambda _: None, r2o=lambda _: None)
        good = (pe, pe.rts, [])
        bad = (pe, [], pe.rts)
        for live, control, frame, expected in [
            (good, good, None, 0), (None, good, None, 3), (good, None, None, 3),
            (bad, good, None, 2), (good, good, struct.error("short frame"), 3),
        ]:
            with self.subTest(code=expected, frame=frame):
                mod = load("unwind_integrity")
                mod.sweep = mock.Mock(side_effect=[live, control])
                mod.check_unwind = mock.Mock(return_value=(True, "ok"))
                mod.dump_one = mock.Mock()
                mod.rsp_alloc = mock.Mock(return_value=64, side_effect=frame)
                self.assertEqual(self.invoke(mod, []), expected)
                if expected:
                    self.assertNotIn("未发现 unwind", self.output.getvalue())


if __name__ == "__main__":
    unittest.main()
