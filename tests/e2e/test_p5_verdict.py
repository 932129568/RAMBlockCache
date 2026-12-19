"""Offline evidence mutations for the optional P5 CSV and the LBA probe."""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import runpy
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch

verdict = runpy.run_path(str(Path(__file__).resolve().parents[2] / 'src/scripts/p5_verdict.py'))['main']
HEADER = "tag,l2s,l2h,coreHit,coreMiss,dL2h,dL2m\n"
SAMPLE = "post-reread-64k,10,5,20,10,1,0\n"


class EvidenceTest(unittest.TestCase):
    def check(self, csv_text=None, lba="lba|blk_min=8 s_Slots=3", digest="37700a6860ebbb853"):
        with TemporaryDirectory() as directory:
            log = Path(directory, 'fixture.log')
            log.write_text("deployed 37700a6860ebbb853\nfinal l2 status: stores=10 hits=5\n" + lba, encoding='utf-8')
            args = ['p5_verdict.py', str(log), '--expect-sha', digest]
            if csv_text is not None:
                csv_path = log.with_suffix('.csv')
                csv_path.write_text(csv_text, encoding="utf-8")
                args += ['--csv', str(csv_path)]
            output = StringIO()
            with patch.object(sys, 'argv', args), redirect_stdout(output):
                code = verdict()
            return code, output.getvalue()

    def test_optional_csv_and_exact_counters(self):
        self.assertEqual(self.check()[0], 0)
        code, text = self.check(HEADER + SAMPLE.replace(",20,", ",9007199254740993.0,"))
        self.assertEqual(code, 0)
        self.assertIn("coreHit=9007199254740993", text)

    def test_supplied_broken_csv_cannot_be_hidden_by_log(self):
        for invalid in ["", HEADER, HEADER + SAMPLE + "x,1\n", HEADER + SAMPLE.replace(",5,", ",NaN,"),
                        HEADER + SAMPLE.replace(",1,0", ",-1,0"), HEADER + SAMPLE.replace(",1,0", ",0.4,0"),
                        HEADER + SAMPLE.replace(",20,", ",18446744073709551616,"),
                        HEADER.replace("coreHit", "l2h") + SAMPLE]:
            with self.subTest(invalid=invalid):
                code, text = self.check(invalid)
                self.assertEqual(code, 2)
                self.assertNotIn("MUST-SATISFIED", text)

    def test_unrelated_lines_are_not_one_observation(self):
        self.assertEqual(self.check(lba="lba|blk_min=8\nlba|s_Slots=3")[0], 2)
        self.assertEqual(self.check(digest="")[0], 2)
        self.assertEqual(self.check(digest="deployed")[0], 2)


if __name__ == "__main__":
    unittest.main()
