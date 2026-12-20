"""Synthetic xperf rows exercise attribution boundaries without capturing ETW."""
import unittest

from v13_startup_trace import analyze, classify, intervals

STATS = "Total # Lost Buffers : 0\nTotal # Lost Events  : 0\n"
TREE = "     10000,   23000,        clash-verge.exe (4242)\n"
ROWS = [dict(main_pid=4242, mode="direct", ui_ms=10, resume_ms=2)]
HEADER = "IO Type, Start Time, End Time, IO Time, Disk SrvT, IO Size, Filename\n"


def read(start, end, path):
    return (f" DiskRead, {start}, {end}, 1, 1, 0x00001000, 0x0, 0, 0, 0, 0, 0, 0,"
            f" System (4), 0, {path}\n")


class StartupTrace(unittest.TestCase):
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
