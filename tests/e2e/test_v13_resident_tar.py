import hashlib
import io
import unittest
import zipfile
from copy import deepcopy
from pathlib import Path
import threading
from unittest.mock import patch

import v13_resident_tar as trial


class ResidentHints(unittest.TestCase):
    def test_compressed_and_stored_reference(self):
        for compressed, size in ((False, 4 << 20), (True, 2 << 20)):
            data, expected = trial.archive(compressed)
            self.assertEqual(len(data), size)
            with zipfile.ZipFile(io.BytesIO(data)) as archive:
                info = archive.getinfo(trial.MEMBER)
                self.assertEqual(info.compress_type, zipfile.ZIP_DEFLATED if compressed else zipfile.ZIP_STORED)
                payload = archive.read(info)
                self.assertEqual(len(payload), 4194182)
                self.assertEqual(hashlib.sha256(payload).hexdigest(), expected)

    def test_full_schedule_and_both_phases_required(self):
        rows = []
        self.assertEqual(list(trial.schedule(2)), [(1, "direct"), (1, "resident"),
                                                  (2, "resident"), (2, "direct")])
        for i, arm in trial.schedule(2):
            for phase in ("first", "reopen"):
                worker = None
                if arm == "resident":
                    worker = dict(ok=True, requested_bytes=1024, mapped_views=1, buffered_bytes=0)
                    if phase == "reopen":
                        worker.update(skipped="recent_request", requested_bytes=0, mapped_views=0)
                rows.append(dict(pair=i, arm=arm, phase=phase, elapsed_us=5 if worker else 10,
                                 through_reply_us=11, guest_read_bytes=0, guest_read_ops=0,
                                 worker=worker, sha256="expected"))
        result = trial.summary(rows, 2, 1024, "expected")
        self.assertEqual(result["first"]["elapsed_us"]["median_percent_change"], -50)
        for change in (dict(sha256="wrong"), dict(worker=None), dict(guest_read_ops=-1),
                       dict(elapsed_us=12), dict(phase="reopen"), dict(pair=2)):
            bad = deepcopy(rows)
            bad[2].update(change)
            with self.subTest(change=change), self.assertRaises(ValueError):
                trial.summary(bad, 2, 1024, "expected")

    def test_invalid_inputs_and_closed_fallback(self):
        exe = Path(__file__).resolve()
        for kwargs in ({"budget_mib": 0}, {"coalesce_ms": True}, {"budget_mib": 65}):
            with self.assertRaises(ValueError):
                trial.ResidentPrewarm(exe, **kwargs)
        with self.assertRaises(ValueError):
            trial.ResidentPrewarm("rbprewarm.exe")
        client = trial.ResidentPrewarm(exe)
        self.assertEqual(client.submit(exe).result()["skipped"], "unavailable")
        self.assertEqual(client.submit("x"*16384).result()["skipped"], "frame_limit")
        self.assertEqual(client.submit(exe, size=10, ranges=[[0, float("nan")]]).result()["skipped"],
                         "invalid_hint")

    def test_busy_never_queues_a_second_hint(self):
        gate = threading.Event()
        with patch("rbc_prewarm.subprocess.CREATE_NO_WINDOW", 0, create=True), \
                patch("rbc_prewarm.subprocess.Popen") as popen:
            child = popen.return_value
            child.poll.return_value = None
            child.stdout.readline.return_value = b'{"ready":true}\n'
            with trial.ResidentPrewarm(Path(__file__).resolve()) as client:
                def stalled(limit):
                    gate.wait(3)
                    return b'{"ok":true}\n'

                child.stdout.readline.side_effect = stalled
                first = client.submit("first")
                try:
                    self.assertEqual(client.submit("second").result(timeout=1)["skipped"], "busy")
                finally:
                    gate.set()
                self.assertTrue(first.result(timeout=2)["ok"])
                self.assertEqual(child.stdin.write.call_count, 1)
                child.stdout.readline.side_effect = lambda limit: b""
                self.assertEqual(client.submit("third").result(timeout=2)["skipped"], "worker_failure")
                self.assertEqual(client.submit("fourth").result()["skipped"], "unavailable")


if __name__ == "__main__":
    unittest.main()
