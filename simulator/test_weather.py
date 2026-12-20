import copy
import sys
import tkinter as tk
import unittest
from unittest.mock import patch

import export_weather
import main
import weather_sample


class WeatherSampleTests(unittest.TestCase):
    def test_invalid_sample_rejected(self):
        for field in ("hours", "days"):
            data = copy.deepcopy(weather_sample.DEFAULT)
            data[field].pop()
            with self.assertRaises(ValueError):
                weather_sample.validate(data)
        data = copy.deepcopy(weather_sample.DEFAULT)
        data["hours"][2]["time"] = data["hours"][1]["time"]
        with self.assertRaises(ValueError):
            weather_sample.validate(data)

    def test_native_renderer_states_and_extremes(self):
        if not (export_weather.HERE / "dashboard.dll").exists():
            self.skipTest("Build the native renderer with python simulator/build.py")
        data = copy.deepcopy(weather_sample.DEFAULT)
        data["location"] = "Very long location name"
        data["current"].update(temperature=-120, apparent=-140, code=99)
        data["today"].update(high=100, low=-120, apparent_high=120, apparent_low=-140, rain=100)
        for hour in data["hours"]:
            hour.update(temperature=-120, rain=100, code=99)
        for day in data["days"]:
            day.update(high=100, low=-120, rain=100, code=86)
        data["hours"][0]["temperature"] = None
        fresh = export_weather.draw(data)
        stale = export_weather.draw(data, 1)
        unavailable = export_weather.draw(data, 2)
        self.assertNotEqual(fresh, stale)
        self.assertNotEqual(stale, unavailable)
        self.assertEqual(len(fresh), 960*540)
        for y in range(540):
            self.assertTrue(all(v == 255 for v in fresh[y*960:y*960+15]))
            self.assertTrue(all(v == 255 for v in fresh[y*960+945:(y+1)*960]))
        self.assertTrue(all(v == 255 for v in fresh[530*960:]))
        for i in range(12):
            x0, x1 = 26 + i*908//12 + 3, 26 + (i+1)*908//12 - 3
            self.assertTrue(any(fresh[y*960+x0:y*960+x1].count(0) for y in range(210, 341)))
        for i in range(5):
            x0, x1 = 26 + i*908//5 + 3, 26 + (i+1)*908//5 - 3
            self.assertTrue(any(fresh[y*960+x0:y*960+x1].count(0) for y in range(404, 525)))

    def test_actual_and_apparent_have_a_clear_gutter(self):
        if not (export_weather.HERE / "dashboard.dll").exists():
            self.skipTest("Build the native renderer with python simulator/build.py")
        for actual, apparent in ((-12, -18), (-120, -140)):
            data = copy.deepcopy(weather_sample.DEFAULT)
            data["current"].update(temperature=actual, apparent=apparent, code=99)
            pixels = export_weather.draw(data)
            for y in range(85, 190):
                self.assertEqual(pixels[y*960+250:y*960+258], b"\xff"*8)
            self.assertTrue(any(pixels[y*960+112:y*960+245].count(0) for y in range(90, 150)))
            self.assertTrue(any(pixels[y*960+263:y*960+368].count(0) for y in range(120, 160)))

    def test_simulator_switch_refresh_and_offline(self):
        if not (export_weather.HERE / "dashboard.dll").exists():
            self.skipTest("Build the native renderer with python simulator/build.py")
        root = tk.Tk()
        root.withdraw()
        try:
            with patch.object(sys, "argv", ["main.py", "--weather"]):
                board = main.BoardSimulator(root)
            self.assertEqual(board.app, "Weather")
            for view in ("Offline saved", "No cache", "Fresh"):
                board.weather_view.set(view)
                board.refresh()
                self.assertEqual(board.image.width(), 960)
            board.press("GPIO21")
            board.release("GPIO21")
            self.assertEqual(board.stop, 0)
            board.app_choice.set("Transit")
            board.select_app()
            board.press("GPIO21")
            board.release("GPIO21")
            self.assertEqual(board.stop, 1)
            board.offline.set(True)
            board.refresh()
            self.assertEqual(board.image.width(), 960)
        finally:
            root.destroy()


if __name__ == "__main__":
    unittest.main()
