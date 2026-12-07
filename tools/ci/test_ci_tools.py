# SPDX-License-Identifier: GPL-3.0-or-later
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import changed_areas  # noqa: E402
import check_needs  # noqa: E402
import firmware_summary  # noqa: E402
import unpin_libs  # noqa: E402

BUILD = """RAM:   [==        ]  17.4% (used 57012 bytes from 327680 bytes)
Flash: [==        ]  25.0% (used 1635908 bytes from 6553600 bytes)
"""
TESTS_OK = "================ 154 test cases: 154 succeeded in 00:00:15.393 ================"
TESTS_BAD = "========= 10 test cases: 2 failed, 8 succeeded in 00:00:01.0 ========="


class ChangedAreasTest(unittest.TestCase):
    def test_docs_only_runs_nothing_heavy(self):
        self.assertEqual(changed_areas.areas_for(["README.md", "docs/x.md"]), {"firmware": False, "app": False})

    def test_firmware_and_shared(self):
        self.assertEqual(changed_areas.areas_for(["firmware/src/main.cpp"]), {"firmware": True, "app": False})
        self.assertEqual(changed_areas.areas_for(["shared/fixtures/a.json"]), {"firmware": True, "app": True})
        self.assertEqual(changed_areas.areas_for(["app/src/x.ts"]), {"firmware": False, "app": True})

    def test_workflow_change_runs_all(self):
        self.assertEqual(changed_areas.areas_for([".github/workflows/ci.yml"]), {"firmware": True, "app": True})

    def test_unknown_base(self):
        self.assertIsNone(changed_areas.changed_files(""))
        self.assertIsNone(changed_areas.changed_files("0" * 40))


class FirmwareSummaryTest(unittest.TestCase):
    def test_ok(self):
        md, warns, errs = firmware_summary.evaluate(*firmware_summary.parse(TESTS_OK, BUILD), 70, 90, 80)
        self.assertEqual((warns, errs), ([], []))
        self.assertIn("154/154", md)
        self.assertIn("25.0 %", md)

    def test_failed_tests_and_limits(self):
        usage, tests = firmware_summary.parse(TESTS_BAD, BUILD)
        _, warns, errs = firmware_summary.evaluate(usage, tests, 20, 24, 80)
        self.assertTrue(any("fehlgeschlagen" in e for e in errs))
        self.assertTrue(any("Flash" in e for e in errs))
        _, warns, errs = firmware_summary.evaluate(usage, (1, 0, 1), 20, 90, 80)
        self.assertEqual(len(warns), 1)
        self.assertEqual(errs, [])

    def test_missing_values_fail(self):
        _, _, errs = firmware_summary.evaluate(*firmware_summary.parse("", ""), 70, 90, 80)
        self.assertEqual(len(errs), 3)


class UnpinLibsTest(unittest.TestCase):
    def test_unpins_only_libraries(self):
        src = (
            "platform = https://github.com/pioarduino/x/releases/download/55.03.313/p.zip\n"
            "lib_deps =\n"
            "    ${env.lib_deps}\n"
            "    ; Kommentar mit foo/bar@1.0\n"
            "    zinggjm/GxEPD2@1.6.9\n"
            "    adafruit/Adafruit GFX Library@1.13.0\n"
            "    bblanchon/ArduinoJson@7.4.3\n"
        )
        out, changed = unpin_libs.unpin(src)
        self.assertIn("    zinggjm/GxEPD2\n", out)
        self.assertIn("    adafruit/Adafruit GFX Library\n", out)
        self.assertIn("55.03.313", out)
        self.assertIn("; Kommentar mit foo/bar@1.0", out)
        self.assertEqual(changed, ["zinggjm/GxEPD2", "adafruit/Adafruit GFX Library", "bblanchon/ArduinoJson"])

    def test_real_platformio_ini(self):
        root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
        with open(os.path.join(root, "firmware", "platformio.ini"), encoding="utf-8") as f:
            out, changed = unpin_libs.unpin(f.read())
        self.assertGreaterEqual(len(changed), 8)
        self.assertNotIn("GxEPD2@", out)


class CheckNeedsTest(unittest.TestCase):
    def test_success_and_skipped_pass(self):
        self.assertEqual(check_needs.failed_jobs({"a": {"result": "success"}, "b": {"result": "skipped"}}), {})

    def test_failure_and_cancelled_fail(self):
        bad = check_needs.failed_jobs({"a": {"result": "failure"}, "b": {"result": "cancelled"},
                                       "c": {"result": "success"}})
        self.assertEqual(bad, {"a": "failure", "b": "cancelled"})


if __name__ == "__main__":
    unittest.main()
