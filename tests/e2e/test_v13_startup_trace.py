"""Synthetic xperf rows exercise attribution boundaries without capturing ETW."""
from datetime import datetime
import unittest

from v13_startup_trace import analyze, classify, intervals, retry_phases, sidecar_phases

STATS = "Total # Lost Buffers : 0\nTotal # Lost Events  : 0\n"
TREE = "     10000,   23000,        clash-verge.exe (4242)\n"
ROWS = [dict(main_pid=4242, mode="direct", ui_ms=10, window_ms=5, resume_ms=2)]
HEADER = "IO Type, Start Time, End Time, IO Time, Disk SrvT, IO Size, Filename\n"


def read(start, end, path):
    return (f" DiskRead, {start}, {end}, 1, 1, 0x00001000, 0x0, 0, 0, 0, 0, 0, 0,"
            f" System (4), 0, {path}\n")


class StartupTrace(unittest.TestCase):
    def test_sidecar_observations_are_separate_from_ui_and_ignore_old_logs(self):
        base = int(datetime(2026, 1, 1, 12).timestamp()*1000)
        bounds = [base+n for n in (100, 200, 300, 800)]
        def line(n, message):
            return f'[2026-01-01 12:00:00.{n:03d}] time="..." level=info msg="{message}"'
        listener = "Mixed(http+socks) proxy listening at: private"
        lines = [line(10, listener), line(360, "Start initial configuration in progress"),
                 line(372, "Initial configuration complete, total time: 12ms"),
                 line(380, "RESTful API pipe listening at: private"),
                 line(400, listener), line(450, listener)]
        self.assertEqual(sidecar_phases(lines, bounds),
                         dict(status="observed", elapsed_ms=dict(config_start=260, config_done=272,
                              api_pipe=280, mixed_listener=300), listener_minus_ui_ms=100))
        self.assertNotIn("listener_minus_ui_ms", sidecar_phases(lines[:4], bounds))
        self.assertEqual(sidecar_phases([], bounds)["status"], "no_matching_lines")

    def test_retry_bands_filter_other_runs_and_hide_messages(self):
        base = int(datetime(2026, 1, 1, 12).timestamp()*1000)
        lines = [f"[2026-01-01 12:00:00.{n:03d}] WARN Connection attempt 1 failed: private"
                 for n in (1, 100, 199, 301, 499, 560, 992)]
        bounds = [base+n for n in (50, 200, 500, 700)]
        report = retry_phases(lines, bounds)
        self.assertEqual(report, dict(status="observed", first_ms=50, last_ms=510, span_ms=460, count=5,
                                     phases=dict(pre_window=1, boundary=2, window_to_ui=1, after_ui=1)))
        self.assertEqual(retry_phases([], bounds)["status"], "no_matching_lines")
        self.assertEqual(retry_phases(lines, bounds[::-1])["status"], "clock_change")

    def test_time_edges_and_path_classes(self):
        detail = HEADER + read(9900, 10100, r"C:\data\clash-verge.exe")
        detail += read(8500, 9000, r"C:\data\clash-verge.exe")
        detail += read(10500, 11500, r"C:\folder,one\Clash-Verge.exe")
        detail += read(12500, 13500, "Unknown")
        detail += read(17600, 18800, r"C:\temp\foo.bin")
        detail += read(21000, 22000, r"C:\temp\outside.bin")
        [result] = analyze(STATS, TREE, detail, ROWS)
        self.assertEqual(result["read_bytes"], {"clash-verge.exe": 4096, "unresolved": 4096})
        self.assertEqual(result["boundary_bytes"], {"clash-verge.exe": 8192, "other": 4096})
        self.assertEqual(classify(r'C:\EdgeWebView\Application\test.dll'), "webview_runtime")
        self.assertEqual(classify(r'C:\io.github.clash-verge-rev.clash-verge-rev\cache'), "verge_profile")

    def test_phase_bands_and_overlapping_requests(self):
        source = r"C:\portable\resources\GeoIP.dat"
        target = r"C:\io.github.clash-verge-rev.clash-verge-rev\geoip.dat"
        app = read(11000, 12000, source).replace("System (4)", "clash-verge.exe (4242)")
        detail = HEADER + read(15400, 16400, target) + app + read(11500, 12500, source)
        detail += read(12400, 15200, "Unknown")
        [result] = analyze(STATS, TREE, detail, ROWS)
        self.assertEqual(result["phase_bytes"]["pre_window"], {"resources/geoip.dat": 8192})
        self.assertEqual(result["phase_bytes"]["window_to_ui"], {"profile/geoip.dat": 4096})
        self.assertEqual(result["phase_bytes"]["window_boundary"], {"unresolved": 4096})
        self.assertEqual(result["xperf_process_bytes"]["main"], {"resources/geoip.dat": 4096})
        self.assertEqual(result["read_in_flight_us"], 5200)
        self.assertEqual(sum(result["read_bytes"].values()), 16384)
        for window in (0, 11, True):
            with self.assertRaises(ValueError):
                intervals(TREE, [dict(ROWS[0], window_ms=window)])

    def test_rejects_unusable_trace_and_windows(self):
        detail = HEADER + read(12000, 15000, "Unknown")
        for stats, tree, data in (
                ("", TREE, detail), (STATS.replace("0", "2"), TREE, detail),
                (STATS, TREE * 2, detail), (STATS, "", detail),
                (STATS, TREE, HEADER), (STATS, TREE, detail + " DiskRead, malformed\n")):
            with self.assertRaises(ValueError):
                analyze(stats, tree, data, ROWS)
        for row in (dict(ROWS[0], ui_ms=1), dict(ROWS[0], ui_ms=15)):
            with self.assertRaises(ValueError):
                intervals(TREE, [row])


if __name__ == "__main__":
    unittest.main()
