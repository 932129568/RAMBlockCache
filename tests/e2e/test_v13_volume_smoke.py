import io
from copy import deepcopy
import hashlib
import json
import tempfile
from pathlib import Path
import unittest
from unittest.mock import patch
import v13_volume_smoke as smoke
import v13_volume_report as audit
import v13_volume_pairs as pairs

from v13_volume_smoke import check_passes, complete, drained, verify_admission, CASES, LENGTH


def stats(n, hits, size=65536, dirty=0):
    return dict(reads=n, hits=hits, hit_bytes=hits * size, dirty=dirty)


class Admission(unittest.TestCase):
    def test_pair_ratios_and_volume_evidence(self):
        result = pairs.paired([1, 30, 100], [1, 3, 100], ratios=True)
        self.assertEqual(result["median_detached_over_attached"], 1)
        obs = dict(mode="attached", reads=2, hits=0, hit_bytes=0, admission={"flags": 12})
        self.assertEqual(pairs.application_window([obs])["evidence"], "no_hits")
        obs.update(hits=1, hit_bytes=4096)
        self.assertEqual(pairs.application_window([obs])["evidence"], "unattributed_volume_hits")

    def test_tar_fixture_is_reproducible_and_cannot_overwrite(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            tar = smoke.v13_tar_trial
            tar.prepare(root)
            with self.assertRaises(FileExistsError):
                tar.prepare(root)
            with tar.zipfile.ZipFile(root / tar.ARCHIVE) as archive:
                self.assertEqual(archive.namelist(), [tar.MEMBER])
                data = archive.read(tar.MEMBER)
                self.assertEqual(len(data), 524288)
                self.assertEqual(hashlib.sha256(data).hexdigest(), pairs.TAR_DIGEST)

    def test_independent_report_checks_raw_counters_and_cleanup(self):
        control = [dict(config=audit.CONFIG),
                   dict(requests=0, writable_control=dict(disk_rejected=1, no_context=32)),
                   dict(replaced_block=32768, direct_reopen=True, buffered_reopen=True)]
        rows = control[:1]
        reads = hits = hit_bytes = 0
        for size, workers in CASES:
            n = LENGTH * workers // size
            for idx in range(6):
                reads += n
                if idx:
                    hits += n
                    hit_bytes += n * size
                rows.append(dict(block_bytes=size, pass_index=idx+1,
                                 stats=dict(reads=reads, hits=hits, hit_bytes=hit_bytes, dirty=0),
                                 admission_snapshot=dict(owned_pins_now=0, streams_now=1)))
            digest = hashlib.sha256(smoke.Random(size).randbytes(LENGTH)).hexdigest()
            rows.append(dict(block=size, workers=workers, verified_passes=6, sha256=digest,
                             admission=dict(admitted=1, readonly_verified=1), requests=6*n,
                             fully_admitted_and_reused=True, reads_by_pass=[n]*6,
                             hits_by_pass=[0]+[n]*5, read_us_by_pass=[1]*6,
                             hits=5*n, hit_bytes=5*n*size))
        rows.extend([dict(resident_after_close=0, dirty_after_close=0, streams_after_close=0,
                          fill_after_close=0, owned_pins_after_close=0, waited_ms=1),
                     dict(verified=True, hits=hits)])
        result = dict(passed=True, cleanup=False)
        report = audit.verify(control, rows, result)
        self.assertEqual((report["hits"], report["reads"], report["cleanup"]), (1000, 1200, False))
        trials = []
        current = dict(reads=reads, hits=hits, hit_bytes=hit_bytes, resident=0, dirty=0)
        for pair, mode in pairs.schedule():
            trial = deepcopy(rows)
            for r in trial:
                if "stats" in r:
                    if mode == "attached":
                        for k in ("reads", "hits", "hit_bytes"):
                            r["stats"][k] += current[k]
                    else:
                        r["stats"] = current.copy()
                        r["admission_snapshot"].update(streams_now=0, fill_bytes_now=0)
                if "block" in r:
                    r.update(mode=mode, read_us_by_pass=[10]+[2]*5)
                    if mode == "detached":
                        r.update(admission={}, requests=0, hits=0, hit_bytes=0, reads_by_pass=[0]*6,
                                 hits_by_pass=[0]*6, fully_admitted_and_reused=False, read_us_by_pass=[9]*6)
            if mode == "detached":
                trial[-1]["hits"] = 0
            start = len(trials)*10 + 1
            trial.insert(1, dict(pair=pair, mode=mode, started_ns=start,
                                 fixture_id="fixture1", baseline=current.copy()))
            if mode == "attached":
                current["reads"] += reads
                current["hits"] += hits
                current["hit_bytes"] += hit_bytes
            trial.append(dict(finished_ns=start+1, final=current.copy()))
            trials.append((pair, mode, trial))
        timing = pairs.summarize(trials, rows)[65536]
        self.assertEqual(timing["first_us"]["paired_delta"], 1)
        self.assertEqual(timing["repeat_median_us"]["paired_delta"], -7)
        self.assertEqual(timing["six_pass_sum_us"]["paired_delta"], -34)
        with self.assertRaises(ValueError):
            pairs.summarize(trials[:-1], rows)
        detached, attached = trials[0][2], trials[1][2]
        for target, change in (
                (detached[8], dict(requests=1)),
                (detached[3]["stats"], dict(reads=reads+1)),
                (detached[5]["admission_snapshot"], dict(streams_now=1)),
                (attached[1], dict(started_ns=2)),
                (attached[1], dict(pair=3)),
                (attached[1], dict(fixture_id="other")),
                (attached[1]["baseline"], dict(hits=0)),
                (attached[2]["stats"], dict(hits=hits+1)),
                (attached[4]["stats"], dict(hit_bytes=0)),
                (attached[-1]["final"], dict(reads=0))):
            with self.subTest(change=change), patch.dict(target, change), self.assertRaises(ValueError):
                pairs.summarize(trials, rows)
        with self.assertRaises(ValueError):
            pairs.summarize(trials, rows, tar=True)
        for _, mode, trial in trials:
            state = trial[-1]["final"]
            trial[-1]["tar"] = dict(size=524288, sha256=pairs.TAR_DIGEST, before=state,
                                    after=state.copy(), admission={},
                                    elapsed_ns=20000 if mode == "attached" else 30000)
        metrics = pairs.summarize(trials, rows, tar=True)["tar"]
        self.assertEqual(metrics["elapsed_us"]["paired_delta"], -10)
        self.assertEqual(len(metrics["observations"]), 8)
        attached[-1]["tar"]["admission"] = {"options": 1, "flags": 12}
        detailed = pairs.summarize(trials, rows, tar=True, detail=True)
        self.assertEqual(detailed["attached_direct"]["later_hits"], 4000)
        self.assertEqual(detailed["attached_direct"]["reads"], 4800)
        self.assertEqual(detailed["tar"]["elapsed_us"]["faster_pairs"], 4)
        self.assertEqual(detailed["tar"]["attached_window"], dict(
            reads=0, hits=0, hit_bytes=0, admission={"options": 1, "flags": 12}, evidence="no_admitted_reads"))
        for bad in ({"flags": -1}, {"options": True}, {"streams_now": 1}, []):
            with patch.dict(attached[-1]["tar"], admission=bad), self.assertRaises(ValueError):
                pairs.summarize(trials, rows, tar=True)
        control_tar = detached[-1]["tar"]
        for target, change in ((control_tar, dict(sha256="bad")), (control_tar, dict(elapsed_ns=-1)),
                               (control_tar["after"], dict(reads=reads+1))):
            with patch.dict(target, change), self.assertRaises(ValueError):
                pairs.summarize(trials, rows, tar=True)
        for bad in (rows[:-1], rows[:1]+rows[1:7][::-1]+rows[7:]):
            with self.assertRaises(ValueError):
                audit.verify(control, bad, result)
        for target, key in ((rows[2]["stats"], "hit_bytes"), (rows[8]["admission_snapshot"], "owned_pins_now"),
                            (rows[-2], "streams_after_close"), (control[1], "requests")):
            with patch.dict(target, {key: 1}), self.assertRaises(ValueError):
                audit.verify(control, rows, result)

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
