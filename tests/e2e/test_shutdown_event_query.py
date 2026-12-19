"""Event attribution tests, with no Windows event, registry or disk probes."""
import json
from pathlib import Path
import runpy
import subprocess
import sys
import unittest
from unittest.mock import patch


SCRIPT = Path(__file__).resolve().parents[2] / "src/scripts/shutdown_experiment_report.py"
STAMP = "2026-12-14 00:40:38"
EVENT = {"local": STAMP, "id": 1074, "provider": "User32",
         "message": "Power Action Reboot", "action": "Reboot"}
ROW = json.dumps(EVENT)


class ShutdownEventQuery(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with patch.object(sys, "path", sys.path.copy()), patch.dict(
            sys.modules, {"winreg": object(), "read_shutdown_sentinel": object()}
        ):
            cls.report = runpy.run_path(str(SCRIPT))

    def query(self, text, rc=0, stderr=""):
        result = subprocess.CompletedProcess([], rc, text, stderr)
        with patch("os.path.isfile", return_value=True), patch("subprocess.run", return_value=result):
            return self.report["query_events"]()

    def test_failed_shell_cannot_supply_partial_evidence(self):
        events, note = self.query(ROW + "\n{", 1, "access denied")
        self.assertEqual(events, [], note)
        self.assertIn("exit=1", note)
        self.assertIn("access denied", note)
        self.assertEqual(self.report["attribute"](STAMP, events), ("UNATTRIBUTED", ""))

    def test_damaged_batch_does_not_attribute_from_surviving_rows(self):
        for bad in ["{", "garbage", "null", "{}", json.dumps(dict(EVENT, local="")),
                    json.dumps(dict(EVENT, action="bad")), json.dumps(dict(EVENT, message=1))]:
            with self.subTest(bad=bad):
                events, note = self.query(ROW + "\n" + bad)
                self.assertEqual(events, [], note)
                self.assertIn("line 2", note)

    def test_good_and_empty_results(self):
        events, note = self.query("\n" + ROW + "\n")
        self.assertEqual(events, [EVENT])
        self.assertIn("query OK", note)
        self.assertEqual(self.report["attribute"](STAMP, events), ("Reboot", EVENT["message"]))
        events, note = self.query("")
        self.assertEqual(events, [])
        self.assertIn("no rows", note)


if __name__ == "__main__":
    unittest.main()
