import json
from pathlib import Path
import struct
import sys
import unittest

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "service"))
from configuration import render_config, template_names


class WeatherManifestTests(unittest.TestCase):
    def test_manager_contract_and_preview(self):
        folder = ROOT / "apps" / "WeatherDashboard"
        manifest = json.loads((folder / "firmware.json").read_text(encoding="utf-8"))
        template = (folder / manifest["config_template"]).read_text(encoding="utf-8")
        self.assertEqual(template_names(template, "json"), set(manifest["default_values"]))
        config = json.loads(render_config(template, "json", manifest["default_values"]))
        self.assertEqual(config, {"app": "weather-dashboard", "location": "Dresden", "latitude": "51.05", "longitude": "13.74"})
        image = (folder / manifest["preview"]).read_bytes()
        self.assertEqual(image[:8], b"\x89PNG\r\n\x1a\n")
        self.assertEqual(struct.unpack(">II", image[16:24]), (960, 540))
        self.assertEqual(manifest["binary"], "../../build/firmware/WeatherDashboard/WeatherDashboard.ino.bin")


if __name__ == "__main__":
    unittest.main()
