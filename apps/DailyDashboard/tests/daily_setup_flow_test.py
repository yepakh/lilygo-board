"""Check the sketch's setup and retained-display recovery paths."""
from pathlib import Path
import unittest

SOURCE = (Path(__file__).resolve().parents[1] / "DailyDashboard.ino").read_text(encoding="utf-8")
SETUP = SOURCE.split("void setup() {", 1)[1].split("void loop()", 1)[0]


class DailySetupFlowTests(unittest.TestCase):
    def test_boot_is_the_daily_start_marker(self):
        self.assertIn('diagnosticBegin(DiagnosticApp::Other, nullptr, "daily-1.3")', SETUP)
        self.assertNotIn("diagnosticRecord(DiagnosticType::AppStart)", SETUP)
        self.assertIn("diagnosticRecord(DiagnosticType::AppReady", SETUP)

    def test_setup_return_reaches_dashboard_before_sleep(self):
        before, call, after = SETUP.partition("configureDailyBoard();")
        self.assertTrue(call)
        before_render, render, after_render = after.partition("renderDaily(")
        self.assertTrue(render)
        # Value-returning callbacks do not exit setup().
        self.assertNotRegex(before_render, r"\bsleepDaily\b|\breturn\s*;")
        self.assertRegex(before, r"if\s*\(\s*middleSetup\s*\|\|\s*\(!switchOnly\s*&&\s*!connection\.ssid\[0\]\)\s*\)\s*$")
        self.assertIn("showPage();", after_render)
        self.assertIn("sleepDaily(!pageShown, switchOnly);", after_render)

    def test_short_middle_press_retains_screen_without_setup(self):
        middle = SETUP.split("if (action == DailyButtonAction::NextScreen)", 1)[1]
        short = middle.split("if (!weatherWaitForBoot", 1)[0]
        self.assertRegex(short, r"screenIndex\s*=\s*dailyNextScreen\(screenIndex\);\s*switchOnly\s*=\s*true;")
        self.assertNotIn("configureDailyBoard", short)
        self.assertRegex(SETUP, r"if\s*\(!switchOnly\)\s*\{\s*diagnosticRecord\(DiagnosticType::WifiStart\)")
        self.assertIn("screenIndex, haveWeather ? &weather : nullptr", SETUP)
        self.assertLess(SETUP.index("loadDailyWeather(weather)"), SETUP.index("renderDaily("))
        self.assertLess(SETUP.index("renderDaily("), SETUP.index("showPage();"))
        self.assertIn("dailyRetryAllocation(allocationRetried, screenIndex, shownScreenIndex)", SETUP)
        self.assertIn("sleepDaily(retry, switchOnly);", SETUP)
        self.assertIn("if (!timer || scheduled) allocationRetried = false;", SETUP)
        self.assertIn("shownScreenIndex = screenIndex;", SETUP)
        self.assertIn("sleepDaily(true, switchOnly);", SETUP)
        self.assertIn("bool switchOnly = plan == DailyWakePlan::CachedRedraw;", SETUP)

    def test_saved_and_exit_restart(self):
        configure = SOURCE.split("void configureDailyBoard() {", 1)[1].split("void sleepDailyTouch()", 1)[0]
        self.assertRegex(configure, r"if\s*\(result == SetupResult::Saved\s*\|\|\s*result == SetupResult::Exit\)\s*ESP\.restart\(\);")


if __name__ == "__main__":
    unittest.main()
