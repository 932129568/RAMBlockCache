"""Mutate build metadata in memory only; no driver build or signing."""
import copy
import json
import runpy
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
GATE = runpy.run_path(str(ROOT / "src/scripts/check_v12_minifilter_contract.py"))
TARGET = json.loads((ROOT / "build/sources.manifest.json").read_text(encoding="utf-8"))["targets"]["minifilter"]


class MinifilterContract(unittest.TestCase):
    def test_read_clock_is_present_and_converts_to_milliseconds(self):
        source = GATE["c_source"](ROOT / "src/minifilter/rb_flt_io.c")
        check = GATE["has_read_clock"]
        self.assertTrue(check(source))
        self.assertFalse(check(source.replace("10000ULL", "1000ULL")))
        self.assertFalse(check(source.replace("rb_engine_observe_time", "unused")))

    def check_lists(self, sources):
        target = copy.deepcopy(TARGET)
        target["sources"] = sources
        items = "".join(f'<ClCompile Include="{s}"/>' for s in sources)
        fails = []
        GATE["check_sources"](target, f"<Project><ItemGroup>{items}</ItemGroup></Project>", fails)
        return "\n".join(fails)

    def test_matching_lists_must_also_cover_disk(self):
        sources = TARGET["sources"]
        self.assertFalse(self.check_lists(sources))
        for removed in ("rb_flt_pref.c", "../core/read_plan.c"):
            with self.subTest(removed=removed):
                self.assertIn("omitted from manifest: " + removed,
                              self.check_lists([s for s in sources if s != removed]))
        self.assertIn("unexpected minifilter source path", self.check_lists(sources + ["../other/unused.c"]))

    def test_flat_object_directory_forbids_duplicates_and_stem_collisions(self):
        for duplicate in ("rb_flt_pref.c", "../core/RB_FLT_PREF.c"):
            with self.subTest(duplicate=duplicate):
                self.assertIn("object collision", self.check_lists(TARGET["sources"] + [duplicate]))

    def test_package_version_must_survive_all_four_bytes(self):
        header = "#define RB_FLT_PACKAGE_VERSION 0x0C00000Bu"
        inf = "[Version]\nDriverVer = 12/14/2026,12.0.0.11\n[Other]\n"
        port = "case RB_FLT_CMD_GET_CONFIG: reply.u.Config.Version = RB_FLT_PACKAGE_VERSION; break;"

        def check(h=header, i=inf, p=port):
            fails = []
            GATE["check_package_version"](h, i, p, fails)
            return fails

        self.assertFalse(check())
        self.assertTrue(check(h=header.replace("0C00", "0C01")))
        self.assertTrue(check(i=inf.replace(".11", ".5")))
        self.assertTrue(check(i=inf.replace("[Version]", "[Other]")))
        self.assertTrue(check(p=port.replace("RB_FLT_PACKAGE_VERSION", "0x0C00000B")))
        self.assertTrue(check(p=port.replace("GET_CONFIG", "GET_STATS")))


if __name__ == "__main__":
    unittest.main()
