import itertools
import json
import unittest
from collections import Counter
from v13_startup_trials import (DIRECT, PREFIX, LEARNED, DEFERRED, COMPACT, METRICS, DETAIL, order,
                                summarize, verify_response, worker_request)


class Trials(unittest.TestCase):
    def test_compact_control(self):
        orders = [order(i, True, compact=True) for i in range(6)]
        self.assertEqual(set(orders), set(itertools.permutations([DIRECT, LEARNED, COMPACT])))
        rows = [dict(group=i+1, mode=arm, **dict.fromkeys(METRICS, 1))
                for i, arms in enumerate(orders) for arm in arms]
        report = summarize(rows, 6, True, compact=True)
        self.assertIn("compact_minus_direct", report["metrics"]["ui_ms"]["paired"])
        with self.assertRaises(ValueError):
            order(0, False, compact=True)
        with self.assertRaises(ValueError):
            summarize(rows, 6, True)

    def test_balanced(self):
        orders = [order(i, True) for i in range(6)]
        self.assertEqual(set(orders), set(itertools.permutations([DIRECT, PREFIX, LEARNED])))
        for column in zip(*orders):
            self.assertEqual(set(Counter(column).values()), {2})
        self.assertEqual(order(0, False), (DIRECT, PREFIX))
        self.assertEqual(order(1, False), (PREFIX, DIRECT))

    def test_timing_arm_and_optional_accounting(self):
        orders = [order(i, False, True) for i in range(6)]
        self.assertEqual(set(orders), set(itertools.permutations([DIRECT, PREFIX, DEFERRED])))
        with self.assertRaises(ValueError):
            order(0, True, True)
        rows = [dict(group=i+1, mode=arm, **dict.fromkeys(METRICS + DETAIL, 1))
                for i, arms in enumerate(orders) for arm in arms]
        summary = summarize(rows, 6, False, True)
        self.assertEqual(summary["metrics"]["job_cpu_ms"]["median"][DEFERRED], 1)
        del rows[2]["job_read_ops"]
        with self.assertRaises(ValueError):
            summarize(rows, 6, False, True)

    def test_paired_deltas_exclude_training(self):
        rows = [dict(mode="init"), dict(mode="train")]
        for i in range(6):
            for mode in order(i, True):
                score = i * 100 + {DIRECT: 20, PREFIX: 21, LEARNED: 15}[mode]
                rows.append(dict(group=i+1, mode=mode, **dict.fromkeys(METRICS, score)))
        result = summarize(rows, 6, True)["metrics"]["ui_ms"]
        self.assertEqual(result["paired"]["learned_minus_direct"]["median"], -5)
        self.assertEqual(result["paired"]["learned_minus_prefetch"]["lower"], 6)
        self.assertEqual(result["paired"]["prefetch_minus_direct"]["lower"], 0)
        for bad in (rows[:-1], rows + [rows[-1]], rows[:2] + rows[2:][::-1]):
            with self.assertRaises(ValueError):
                summarize(bad, 6, True)
        rows[-1]["guest_read_ops"] = -1
        with self.assertRaises(ValueError):
            summarize(rows, 6, True)

    def test_worker_wire_format_and_budget(self):
        plan = dict(pack_length=64, ranges=[[0, 16], [32, 16]], requested_bytes=32)
        payload, n = worker_request("应用.exe", 64, 32, plan)
        self.assertEqual(json.loads(payload), dict(path="应用.exe", size=64, ranges=plan["ranges"]))
        self.assertEqual(n, 32)
        for changes in (dict(pack_length=32), dict(ranges=[]), dict(requested_bytes=31),
                        dict(ranges=[[1, 16], [0, 16]]), dict(ranges=[[0, 16], [15, 16]]),
                        dict(ranges=[[33, 32]]), dict(ranges=[[False, 32]]),
                        dict(ranges=[[0, 64]], requested_bytes=64)):
            with self.assertRaises(ValueError):
                worker_request("x", 64, 32, plan | changes)
        with self.assertRaises(ValueError):
            worker_request("测" * 5600, 64, 32, plan)

    def test_partial_worker_rejected(self):
        good = dict(ok=True, requested_bytes=1024, buffered_bytes=0, mapped_views=1)
        verify_response(good, 1024)
        for changes in (dict(ok=False), dict(requested_bytes=512),
                        dict(mapped_views=0), dict(buffered_bytes=512)):
            with self.assertRaises(RuntimeError):
                verify_response(good | changes, 1024)

    def test_listener_deltas_need_all_arms_and_groups(self):
        rows = [dict(group=i+1, mode=mode, window_ms=20, ui_ms=45, guest_read_bytes=0,
                     guest_read_ops=0, sidecar=dict(status="observed", elapsed_ms=dict(
                         mixed_listener=80 if mode == DIRECT else 70+i)))
                for i in range(2) for mode in order(i, False)]
        self.assertEqual(summarize(rows, 2, False)["sidecar_listener"]["deltas_ms"][PREFIX], [-10, -9])
        rows[-1]["sidecar"] = {"status": "no_matching_lines"}
        self.assertEqual(summarize(rows, 2, False)["sidecar_listener"],
                         dict(observed=3, missing=[[2, DIRECT]]))
