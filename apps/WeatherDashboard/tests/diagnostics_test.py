"""Check the board's diagnostic wiring without a device or network."""
from pathlib import Path
import re
import unittest

SOURCE = (Path(__file__).resolve().parents[1] / "WeatherDashboard.ino").read_text(encoding="utf-8")


class WeatherDiagnosticsTests(unittest.TestCase):
    def test_startup_and_refresh_events(self):
        self.assertIn('diagnosticBegin(DiagnosticApp::Other, nullptr, "weather-1.0")', SOURCE)
        for event in ("AppStart", "AppReady", "WifiStart", "WifiEnd", "ClockStart", "ClockEnd",
                      "DisplayStart", "DisplayEnd", "Stage"):
            self.assertIn("diagnosticRecord(DiagnosticType::" + event, SOURCE)
        self.assertGreaterEqual(SOURCE.count("diagnosticFlush(connection.url)"), 2)
        self.assertIn("DiagnosticCode::Timeout", SOURCE)
        self.assertIn("DiagnosticCode::Storage", SOURCE)

    def test_record_fields_exclude_configuration(self):
        records = re.findall(r"diagnosticRecord\((.*?)\);", SOURCE, re.DOTALL)
        self.assertTrue(records)
        for record in records:
            self.assertNotRegex(record, r"connection|location|latitude|longitude|password|ssid|url")


if __name__ == "__main__":
    unittest.main()
