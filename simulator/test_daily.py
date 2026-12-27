import copy
import ctypes
import json
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

import daily_sample
import main

DLL = Path(__file__).resolve().parent / "dashboard.dll"


class DailyTests(unittest.TestCase):
    def test_middle_switches_and_refreshes_destination(self):
        board = main.BoardSimulator.__new__(main.BoardSimulator)
        board.app, board.daily_screen = "Daily", 0
        board.root, board.status, board.show_grayscale = Mock(), Mock(), Mock()
        board.lib, board.daily_data = None, daily_sample.DEFAULT
        board.transit_view = SimpleNamespace(get=lambda: "Fresh")
        board.daily_weather_view = SimpleNamespace(get=lambda: "Fresh")
        board.offline = SimpleNamespace(get=lambda: False)
        with patch.object(daily_sample, "draw", return_value=b"") as draw:
            for screen, expected in ((1, ("Unavailable", "Fresh")), (0, ("Fresh", "Fresh"))):
                board.press("BOOT")
                board.release("BOOT")
                self.assertEqual(board.daily_screen, screen)
                self.assertEqual(draw.call_args.args[2:4], expected)
                self.assertEqual(draw.call_args.kwargs["screen"], screen)
            board.release("GPIO21")
            self.assertEqual(board.daily_screen, 0)
            self.assertEqual(draw.call_count, 3)
            board.press("BOOT")
            board.held = True
            board.release("BOOT")
            self.assertEqual(draw.call_count, 3)

    def test_refresh_failure_never_uses_saved_views(self):
        board = main.BoardSimulator.__new__(main.BoardSimulator)
        board.app, board.daily_screen = "Daily", 0
        board.show_grayscale = Mock()
        board.lib, board.daily_data = None, daily_sample.DEFAULT
        board.transit_view = SimpleNamespace(get=lambda: "Fresh")
        board.daily_weather_view = SimpleNamespace(get=lambda: "Unavailable")
        board.offline = SimpleNamespace(get=lambda: False)
        with patch.object(daily_sample, "draw", return_value=b"") as draw:
            board.refresh()
            self.assertEqual(draw.call_args.args[2:4], ("Fresh", "Unavailable"))
            board.offline = SimpleNamespace(get=lambda: True)
            board.refresh()
            self.assertEqual(draw.call_args.args[2:4], ("Unavailable", "Unavailable"))

    def test_invalid_forecast_dates_leave_saved_sample_usable(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "daily.json"
            daily_sample.save_sample(path, daily_sample.DEFAULT)
            original = path.read_bytes()
            for date in ("20261220", 2026122, 20260231, True):
                data = copy.deepcopy(daily_sample.DEFAULT)
                data["forecast"][0]["date"] = date
                with self.assertRaises(ValueError):
                    daily_sample.save_sample(path, data)
                self.assertEqual(path.read_bytes(), original)
                daily_sample.validate(json.loads(path.read_text(encoding="utf-8")))

    @unittest.skipUnless(DLL.exists(), "Build the native renderer with python simulator/build.py")
    def test_daily_refresh_passes_full_grayscale_image_to_tk(self):
        board = main.BoardSimulator.__new__(main.BoardSimulator)
        board.app = "Daily"
        board.lib = ctypes.CDLL(str(DLL))
        board.daily_data = copy.deepcopy(daily_sample.DEFAULT)
        board.daily_screen = 0
        board.transit_view = SimpleNamespace(get=lambda: "Fresh")
        board.daily_weather_view = SimpleNamespace(get=lambda: "Fresh")
        board.offline = SimpleNamespace(get=lambda: False)
        board.screen = Mock()
        expected = daily_sample.draw(board.lib, board.daily_data)
        with patch.object(main.tk, "PhotoImage") as image:
            board.refresh()
        actual = image.call_args.kwargs["data"]
        self.assertTrue(actual == b"P5\n960 540\n255\n" + expected,
                        "Tk must receive the full grayscale renderer output")

    def test_sample_validation(self):
        data = copy.deepcopy(daily_sample.DEFAULT)
        daily_sample.validate(data)
        data["departures"][1]["time"] = data["departures"][0]["time"]
        with self.assertRaises(ValueError):
            daily_sample.validate(data)
        data = copy.deepcopy(daily_sample.DEFAULT)
        data["departures"][0]["delta"] = True
        with self.assertRaises(ValueError):
            daily_sample.validate(data)
        data = copy.deepcopy(daily_sample.DEFAULT)
        data["forecast"][1]["date"] = data["forecast"][0]["date"]
        with self.assertRaises(ValueError):
            daily_sample.validate(data)

    @unittest.skipUnless(DLL.exists(), "Build the native renderer with python simulator/build.py")
    def test_forecast_uses_real_renderer_and_handles_missing_days(self):
        lib = ctypes.CDLL(str(DLL))
        data = copy.deepcopy(daily_sample.DEFAULT)
        main_page = daily_sample.draw(lib, data)
        forecast = daily_sample.draw(lib, data, screen=1)
        saved = daily_sample.draw(lib, data, weather_view="Saved", screen=1)
        data["forecast"] = data["forecast"][:6]
        partial = daily_sample.draw(lib, data, weather_view="Fresh", screen=1)
        missing = daily_sample.draw(lib, data, weather_view="Unavailable", screen=1)
        self.assertNotEqual(main_page, forecast)
        self.assertNotEqual(forecast, saved)
        self.assertNotEqual(saved, partial)
        self.assertNotEqual(partial, missing)
        for pixels in (forecast, saved, partial, missing):
            for y in range(540):
                self.assertEqual(pixels[y*960:y*960+15], b"\xff"*15)
                self.assertEqual(pixels[y*960+945:(y+1)*960], b"\xff"*15)
            self.assertEqual(pixels[520*960:], b"\xff"*(20*960))

    @unittest.skipUnless(DLL.exists(), "Build the native renderer with python simulator/build.py")
    def test_full_battery_has_space_after_icon(self):
        data = copy.deepcopy(daily_sample.DEFAULT)
        data["weather"]["battery"] = 100
        pixels = daily_sample.draw(ctypes.CDLL(str(DLL)), data, screen=1)
        for y in range(18, 40):
            self.assertEqual(pixels[y*960+880:y*960+885], b"\xff"*5)

    @unittest.skipUnless(DLL.exists(), "Build the native renderer with python simulator/build.py")
    def test_saved_views_are_unavailable_and_not_reused(self):
        lib = ctypes.CDLL(str(DLL))
        data = copy.deepcopy(daily_sample.DEFAULT)
        for screen in (0, 1):
            saved = daily_sample.draw(lib, data, "Saved", "Saved", screen=screen)
            unavailable = daily_sample.draw(lib, data, "Unavailable", "Unavailable", screen=screen)
            fresh = daily_sample.draw(lib, data, screen=screen)
            self.assertEqual(saved, unavailable)
            self.assertNotEqual(fresh, unavailable)
        forecast = daily_sample.draw(lib, data, "Fresh", "Fresh", screen=1)
        no_transit = daily_sample.draw(lib, data, "Unavailable", "Fresh", screen=1)
        self.assertEqual(forecast, no_transit)

    @unittest.skipUnless(DLL.exists(), "Build the native renderer with python simulator/build.py")
    def test_forecast_does_not_show_yesterdays_time_beside_today(self):
        lib = ctypes.CDLL(str(DLL))
        data = copy.deepcopy(daily_sample.DEFAULT)
        data["now"] += 17 * 3600 + 60
        fresh = daily_sample.draw(lib, data, "Fresh", "Fresh", screen=1)
        missing = daily_sample.draw(lib, data, "Unavailable", "Unavailable", screen=1)
        self.assertEqual(fresh, missing)

    @unittest.skipUnless(DLL.exists(), "Build the native renderer with python simulator/build.py")
    def test_weather_before_midnight_is_not_today_after_transit_finishes(self):
        lib = ctypes.CDLL(str(DLL))
        data = copy.deepcopy(daily_sample.DEFAULT)
        data["now"] += 17 * 3600 + 60
        data["transit_fetched"] = data["now"]
        late_weather = daily_sample.draw(lib, data, "Fresh", "Fresh")
        unavailable_weather = daily_sample.draw(lib, data, "Fresh", "Unavailable")
        no_transit = daily_sample.draw(lib, data, "Unavailable", "Unavailable")
        self.assertEqual(late_weather, unavailable_weather)
        self.assertNotEqual(late_weather, no_transit)

    @unittest.skipUnless(DLL.exists(), "Build the native renderer with python simulator/build.py")
    def test_independent_sources_and_edge_layouts(self):
        lib = ctypes.CDLL(str(DLL))
        data = copy.deepcopy(daily_sample.DEFAULT)
        data["transit_fetched"] = data["weather"]["fetched"]
        fresh = daily_sample.draw(lib, data)
        no_bus = daily_sample.draw(lib, data, "Unavailable", "Fresh")
        no_weather = daily_sample.draw(lib, data, "Fresh", "Unavailable")
        saved = daily_sample.draw(lib, data, "Saved", "Saved")
        for y in range(60, 520):
            self.assertEqual(fresh[y*960+433:y*960+935], no_bus[y*960+433:y*960+935])
            self.assertEqual(fresh[y*960+26:y*960+386], no_weather[y*960+26:y*960+386])
        self.assertNotEqual(fresh, saved)
        for count in (0, 3, 6):
            sample = copy.deepcopy(data)
            sample["departures"] = sample["departures"][:count]
            sample["stop"] = "Very long stop name near the city centre"
            sample["weather"]["location"] = "Very long location"
            sample["weather"]["current"].update(temperature=-120, apparent=-140, code=99)
            sample["weather"]["today"].update(high=100, low=-120, apparent_high=120, apparent_low=-140, rain=100)
            for hour in sample["weather"]["hours"]:
                hour.update(temperature=-120, rain=100, code=86)
            pixels = daily_sample.draw(lib, sample, "Fresh", "Fresh")
            self.assertEqual(len(pixels), 960*540)
            for y in range(540):
                self.assertEqual(pixels[y*960:y*960+15], b"\xff"*15)
                self.assertEqual(pixels[y*960+945:(y+1)*960], b"\xff"*15)
            self.assertEqual(pixels[530*960:], b"\xff"*(10*960))


if __name__ == "__main__":
    unittest.main()
