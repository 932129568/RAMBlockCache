"""Small, isolated fixtures for the source archive CLI."""

import contextlib
import io
import os
from pathlib import Path
import runpy
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile


SCRIPT = Path(__file__).resolve().parents[2] / "tools" / "_pack_sources.py"


class SourceArchive(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.enterContext(contextlib.chdir(self.root))
        self.source = Path("src/内存.c")
        self.source.parent.mkdir()
        self.source.write_bytes(b"int main(void);")
        self.out = Path("sources.zip")
        self.out.write_bytes(b"previous archive")
        self.stdout = io.StringIO()

    def pack(self):
        with patch.object(sys, "argv", [str(SCRIPT), str(self.out)]), contextlib.redirect_stdout(self.stdout):
            runpy.run_path(str(SCRIPT), run_name="__main__")

    def test_success_preserves_source_paths_and_omits_outputs(self):
        for name in (".gitignore", "src/ui/web/dist/index.html", "tests/core/build/generated.c",
                     "dist/skipped.c", "src/build.obj"):
            path = Path(name)
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(b"sample")
        self.pack()
        with zipfile.ZipFile(self.out) as archive:
            self.assertEqual(archive.namelist(), [".gitignore", "src/内存.c", "src/ui/web/dist/index.html"])
            self.assertEqual(archive.read(self.source.as_posix()), self.source.read_bytes())
            self.assertIsNone(archive.testzip())
        self.assertIn("packed_files=3", self.stdout.getvalue())

    def test_incomplete_archive_never_replaces_previous_output(self):
        for operation, target in (("builtins.open", self.source), ("os.path.getsize", self.source),
                                  ("os.scandir", self.source.parent), ("os.replace", None)):
            original = {"builtins.open": open, "os.path.getsize": os.path.getsize,
                        "os.scandir": os.scandir, "os.replace": os.replace}[operation]

            def fail(path, *args, **kwargs):
                if target is None or Path(path) == target.absolute():
                    raise PermissionError(f"locked: {path}")
                return original(path, *args, **kwargs)

            with self.subTest(operation=operation), patch(operation, side_effect=fail):
                with self.assertRaisesRegex(PermissionError, "locked"):
                    self.pack()
                self.assertEqual(self.out.read_bytes(), b"previous archive")
                self.assertEqual(set(self.root.iterdir()), {self.root / "src", self.root / self.out})
                self.assertNotIn("packed_files=", self.stdout.getvalue())


if __name__ == "__main__":
    unittest.main()
