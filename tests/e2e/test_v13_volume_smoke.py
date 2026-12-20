import io
import json
import tempfile
import unittest
from unittest.mock import patch
import v13_volume_smoke as smoke

from v13_volume_smoke import check_passes, complete, drained, verify_admission, CASES, LENGTH


def stats(n, hits, size=65536, dirty=0):
    return dict(reads=n, hits=hits, hit_bytes=hits * size, dirty=dirty)


class Admission(unittest.TestCase):
    def test_pin_leak_is_logged_before_aborting(self):
        def read(*args, observe_pass, **kwargs):
            observe_pass(1)
            self.fail("must abort on the first nonzero pin sample")

        gauges = dict(owned_pins_now=1)
        with tempfile.TemporaryFile("w+", encoding="utf8") as journal, \
                patch.object(smoke, "JOURNAL", journal), \
                patch.object(smoke, "snap", side_effect=[stats(0, 0), {}, stats(8, 0), gauges]), \
                patch.object(smoke, "read_passes", read), \
                patch.object(smoke, "fixture", return_value=(None, b"x")), \
                patch.object(smoke.time, "sleep"), patch("sys.stdout", io.StringIO()), \
                patch.object(smoke.os, "fsync", wraps=smoke.os.fsync) as sync:
            with self.assertRaisesRegex(RuntimeError, "still pinned"):
                smoke.exercise(None, 65536, 6, 1)
            sync.assert_called_once_with(journal.fileno())
            journal.seek(0)
            row = json.loads(journal.read())
            self.assertEqual(row["pass_index"], 1)
            self.assertEqual(row["admission_snapshot"], gauges)

    def test_readonly_evidence_is_mandatory(self):
        good = dict(readonly_verified=1, admitted=1, readonly_data=1)
        self.assertTrue(verify_admission(good, True))
        self.assertFalse(verify_admission(good, False))
        for change in (dict(readonly_verified=0), dict(admitted=0),
                       dict(section_revoked=1), dict(admitted=2)):
            self.assertFalse(verify_admission(good | change, True))

    def test_cache_and_contexts_must_all_drain(self):
        stats = dict(resident=0, dirty=0)
        gauges = dict(streams_now=0, fill_bytes_now=0, owned_pins_now=0)
        self.assertTrue(drained(stats, gauges))
        for key in stats:
            self.assertFalse(drained(stats | {key: 1}, gauges))
        for key in gauges:
            self.assertFalse(drained(stats, gauges | {key: 1}))

    def test_per_pass_deltas_with_nonzero_baseline(self):
        for size, workers in CASES:
            n = workers * LENGTH // size
            before = stats(117, 18, size)
            rows = [stats(117 + n*i, 18 + n*(i-1), size) for i in range(1, 7)]
            deltas = check_passes(size, workers, before, rows)
            self.assertEqual(deltas, [(n, 0)] + [(n, n)] * 5)
            self.assertTrue(complete(size, workers, deltas))

    def test_zero_or_partial_admission_cannot_pass(self):
        for data in [[], [(0, 0)] * 6, [(8, 0)] * 6, [(8, 0), (7, 7)]]:
            self.assertFalse(complete(65536, 1, data))

    def test_parallel_first_touch_does_not_prove_later_reuse(self):
        rows = [stats(64, 25, 16384), stats(128, 25, 16384)]
        deltas = check_passes(16384, 2, stats(0, 0), rows)
        self.assertFalse(complete(16384, 2, deltas))
        self.assertTrue(complete(16384, 2, deltas + [(64, 2)]))

    def test_detect_bad_intermediate_samples(self):
        cases = [[stats(8, 1)], [stats(8, 0), stats(7, 0)],
                 [stats(8, 0), stats(16, 9)], [stats(8, 0), stats(16, 1, 4096)],
                 [stats(8, 0, dirty=4096)], [stats(9, 0)]]
        for rows in cases:
            with self.assertRaises(RuntimeError):
                check_passes(65536, 1, stats(0, 0), rows)


if __name__ == "__main__":
    unittest.main()
