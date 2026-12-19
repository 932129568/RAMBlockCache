"""Exercise Gate10 against in-memory mutations, without changing the checkout."""
import contextlib
import io
from pathlib import Path
import runpy
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
GATE = runpy.run_path(str(ROOT / "src/scripts/check_blocksize_contract.py"))


class BlockSizeTest(unittest.TestCase):
    def run_gate(self, mutate):
        real = Path.read_text
        counts = {}

        def read(path, *args, **kwargs):
            counts[path] = counts.get(path, 0) + 1
            return mutate(path, real(path, *args, **kwargs))

        output = io.StringIO()
        with patch.object(Path, "read_text", read), contextlib.redirect_stdout(output):
            code = GATE["main"]()
        return code, output.getvalue(), counts

    def test_read_once(self):
        code, output, counts = self.run_gate(lambda path, text: text)
        self.assertEqual(code, 0, output)
        self.assertEqual(set(counts.values()), {1})

    def test_cannot_skip_unreadable_second_definition(self):
        def mutate(path, text):
            if path == GATE["SETTINGS_SCHEMA_TS"]:
                raise PermissionError("denied")
            if path == GATE["SETTINGS_TS"]:
                return text + "\nconst BLOCK_SIZES = [4096,8192,16384,32768,65536];"
            return text

        code, output, _ = self.run_gate(mutate)
        self.assertEqual(code, 1, output)
        self.assertIn("denied", output)

    def test_multiline_refinement(self):
        code, output, _ = self.run_gate(lambda path, text:
            text.replace("  BlockSize: z.number(),", "  BlockSize: z.number()\n    .refine(n => n === 4096),")
            if path == GATE["RPC_SCHEMA_TS"] else text)
        self.assertEqual(code, 1, output)
        self.assertIn("BlockSize", output)

    def test_comment_does_not_supply_the_whitelist(self):
        code, output, _ = self.run_gate(lambda path, text:
            text.replace("export const BLOCK_SIZES", "// export const BLOCK_SIZES")
            if path == GATE["SETTINGS_SCHEMA_TS"] else text)
        self.assertEqual(code, 1, output)
        self.assertIn("BLOCK_SIZES", output)


if __name__ == "__main__":
    unittest.main()
