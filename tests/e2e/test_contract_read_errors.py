"""Verify that existing source files must be readable to pass static contracts."""

from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import runpy
import unittest
from unittest.mock import patch


REPO = Path(__file__).resolve().parents[2]
ACTIVE_SOURCE = Path("src/ctl/rbfeatctl.c")


class ContractReadErrors(unittest.TestCase):
    def run_freshness(self, timestamps, *, pre=False):
        # Keep these tests independent of local QA builds and their real mtimes.
        def mtime(path):
            value = timestamps.get(Path(path).name, FileNotFoundError())
            if isinstance(value, OSError):
                raise value
            return value

        output = StringIO()
        script = REPO / "src/scripts/check_repo.py"
        argv = [str(script)] + (["--pre"] if pre else [])
        with patch("os.walk", return_value=[]), patch("sys.argv", argv), \
                patch("os.path.getmtime", side_effect=mtime), redirect_stdout(output), \
                self.assertRaises(SystemExit) as result:
            runpy.run_path(str(script), run_name="__main__")
        return result.exception.code, output.getvalue()

    def test_freshness_rejects_stat_errors_and_keeps_other_findings(self):
        status, output = self.run_freshness({
            "test_wsconc.obj": PermissionError("injected sharing violation"),
            "test_wsconc.exe": 100, "test_wsconc.c": 110,
            "rel_test_wsconc.out": OSError("injected I/O error"),
        })
        self.assertEqual(status, 1, output)
        self.assertIn("test_wsconc.obj: injected sharing violation", output)
        self.assertIn("rel_test_wsconc.out: injected I/O error", output)
        self.assertIn("stale artifact:", output)

    def test_freshness_skips_missing_outputs_and_pre_build_logs(self):
        status, output = self.run_freshness({
            "test_wsconc.exe": 100, "test_wsconc.c": 102,
            "rel_test_wsconc.out": PermissionError("pre-build log"),
        }, pre=True)
        self.assertEqual(status, 0, output)

    def test_freshness_rejects_unreadable_source_timestamp(self):
        status, output = self.run_freshness({
            "test_wsconc.exe": 100, "test_wsconc.c": PermissionError("source locked"),
        })
        self.assertEqual(status, 1, output)
        self.assertIn("test_wsconc.c: source locked", output)

    def run_with_read_error(self, script, source, error):
        read_text = Path.read_text

        def read_with_failure(path, *args, **kwargs):
            if path == REPO / source:
                raise error("injected read failure")
            return read_text(path, *args, **kwargs)

        output = StringIO()
        exit_code = 0
        with patch.object(Path, "read_text", read_with_failure), redirect_stdout(output):
            try:
                runpy.run_path(str(REPO / "src/scripts" / script), run_name="__main__")
            except SystemExit as result:
                exit_code = result.code
        return exit_code, output.getvalue()

    def test_manifest_reports_unreadable_production_source(self):
        status, output = self.run_with_read_error(
            "check_build_manifest.py", ACTIVE_SOURCE, PermissionError
        )
        self.assertEqual(status, 1, output)
        self.assertIn(f"layering: cannot read {ACTIVE_SOURCE.as_posix()}: injected read failure", output)

    def test_l2_reports_unreadable_rename_target(self):
        status, output = self.run_with_read_error(
            "check_l2_contract.py", ACTIVE_SOURCE, PermissionError
        )
        self.assertEqual(status, 1, output)
        self.assertIn(
            f"cannot read active rename target {ACTIVE_SOURCE.as_posix()}: injected read failure", output
        )

    def test_l2_still_skips_missing_legacy_file(self):
        legacy = Path("deliverables/RB-l2-enable.ps1")
        status, output = self.run_with_read_error(
            "check_l2_contract.py", legacy, FileNotFoundError
        )
        self.assertEqual(status, 0, output)
        self.assertRegex(output, rf"\[SKIP\] active rename target absent \([^)]+\): {legacy.as_posix()}")


if __name__ == "__main__":
    unittest.main()
