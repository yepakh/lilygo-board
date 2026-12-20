import json
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "service"))
from configuration import render_config, template_names


class ManifestTest(unittest.TestCase):
    def test_manager_renders_defaults_and_empty_platform(self):
        folder = ROOT / "apps" / "BusScheduler"
        manifest = json.loads((folder / "firmware.json").read_text(encoding="utf-8"))
        template = (folder / manifest["config_template"]).read_text(encoding="utf-8")
        self.assertEqual(manifest["config_format"], "json")
        self.assertEqual(template_names(template, "json"), set(manifest["default_values"]))
        values = dict(manifest["default_values"], stop_1_platform="")
        result = json.loads(render_config(template, "json", values))
        self.assertEqual(result["app"], "bus_scheduler")
        self.assertEqual(result["stop_1_id"], "33000736")
        self.assertEqual(result["stop_2_id"], "33000733")
        self.assertEqual(result["stop_1_platform"], "")
        self.assertTrue((folder / manifest["preview"]).is_file())


if __name__ == "__main__":
    unittest.main()
