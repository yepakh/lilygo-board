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
    def test_middle_switches_cached_screen_and_left_keeps_selection(self):
        board = main.BoardSimulator.__new__(main.BoardSimulator)
        board.app = "Daily"
        board.root = Mock()
        board.status = Mock()
        board.refresh = Mock()
        board.daily_screen = 0
        board.press("BOOT")
        board.release("BOOT")
        self.assertEqual(board.daily_screen, 1)
        board.refresh.assert_called_once_with(cached_only=True)
        board.root.after.assert_called_once()
        board.root.after_cancel.assert_called_once()
        board.press("GPIO21")
        board.release("GPIO21")
        self.assertEqual(board.daily_screen, 1)
        self.assertEqual(board.refresh.call_count, 2)
        board.press("BOOT")
        board.hold = Mock()
        board.held = True
        board.release("BOOT")
        self.assertEqual(board.daily_screen, 1)
        self.assertEqual(board.refresh.call_count, 2)

    def test_boot_uses_saved_views_until_a_normal_refresh(self):
        board = main.BoardSimulator.__new__(main.BoardSimulator)
        board.app, board.daily_screen = "Daily", 0
        board.root, board.status, board.show_grayscale = Mock(), Mock(), Mock()
        board.lib, board.daily_data = None, daily_sample.DEFAULT
        board.transit_view = SimpleNamespace(get=lambda: "Fresh")
        board.daily_weather_view = SimpleNamespace(get=lambda: "Fresh")
        board.offline = SimpleNamespace(get=lambda: False)
        with patch.object(daily_sample, "draw", return_value=b"") as draw:
            for screen in (1, 0):
                board.press("BOOT")
                board.release("BOOT")
                self.assertEqual(draw.call_args.args[2:4], ("Saved", "Saved"))
                self.assertEqual(draw.call_args.kwargs["screen"], screen)
            board.release("GPIO21")
            self.assertEqual(draw.call_args.args[2:4], ("Fresh", "Fresh"))
            board.daily_weather_view = SimpleNamespace(get=lambda: "Unavailable")
            board.press("BOOT")
            board.release("BOOT")
            self.assertEqual(draw.call_args.args[2:4], ("Saved", "Unavailable"))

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
        partial = daily_sample.draw(lib, data, weather_view="Saved", screen=1)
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
    def test_forecast_header_matches_daily_date_and_update(self):
        lib = ctypes.CDLL(str(DLL))
        data = copy.deepcopy(daily_sample.DEFAULT)
        data["transit_fetched"] = data["weather"]["fetched"]
        main_page = daily_sample.draw(lib, data)
        main_cached = daily_sample.draw(lib, data, "Saved", "Saved")
        forecast = daily_sample.draw(lib, data, screen=1)
        cached = daily_sample.draw(lib, data, "Saved", "Saved", screen=1)
        no_sources = daily_sample.draw(lib, data, "Unavailable", "Unavailable", screen=1)
        for y in range(48):
            start = y * 960
            self.assertEqual(main_page[start:start+840], forecast[start:start+840])
            self.assertEqual(main_cached[start:start+840], cached[start:start+840])
        self.assertNotEqual(forecast[:48*960], no_sources[:48*960])
        self.assertNotEqual(main_page[:48*960], main_cached[:48*960])
        # A same-minute saved source is represented in the header alone.
        self.assertEqual(main_page[48*960:], main_cached[48*960:])
        self.assertEqual(forecast[48*960:], cached[48*960:])

    @unittest.skipUnless(DLL.exists(), "Build the native renderer with python simulator/build.py")
    def test_distinct_source_ages_remain_visible(self):
        lib = ctypes.CDLL(str(DLL))
        data = copy.deepcopy(daily_sample.DEFAULT)
        separate = daily_sample.draw(lib, data, "Saved", "Saved")
        same = copy.deepcopy(data)
        same["transit_fetched"] = same["weather"]["fetched"]
        together = daily_sample.draw(lib, same, "Saved", "Saved")
        # The default has transit at 07:00 and weather at 06:00.
        # Moving the older source earlier leaves the latest header time unchanged.
        older_weather = copy.deepcopy(data)
        older_weather["weather"]["fetched"] -= 3600
        older = daily_sample.draw(lib, older_weather, "Saved", "Saved")
        self.assertEqual(separate[:48*960], older[:48*960])
        self.assertNotEqual(separate[:48*960], together[:48*960])
        self.assertEqual(separate[48*960:], together[48*960:])
        # Yesterday's weather keeps a dated Saved stamp below the header.
        same["weather"]["fetched"] -= 86400
        stale = daily_sample.draw(lib, same, "Saved", "Saved")
        self.assertNotEqual(stale[78*960:105*960], together[78*960:105*960])
        mixed = daily_sample.draw(lib, data, "Fresh", "Saved")
        fresh = daily_sample.draw(lib, data, "Fresh", "Fresh")
        self.assertNotEqual(mixed[:48*960], separate[:48*960])
        self.assertNotEqual(mixed[:48*960], fresh[:48*960])
        self.assertEqual(mixed[48*960:], fresh[48*960:])

    @unittest.skipUnless(DLL.exists(), "Build the native renderer with python simulator/build.py")
    def test_same_minute_partial_refresh_identifies_saved_source(self):
        lib = ctypes.CDLL(str(DLL))
        data = copy.deepcopy(daily_sample.DEFAULT)
        data["transit_fetched"] = data["weather"]["fetched"] + 5
        frames = [daily_sample.draw(lib, data, transit, weather)
                  for transit, weather in (("Fresh", "Fresh"), ("Fresh", "Saved"),
                                           ("Saved", "Fresh"), ("Saved", "Saved"))]
        self.assertEqual(len({frame[:48*960] for frame in frames}), 4)
        for frame in frames[1:]:
            self.assertEqual(frame[48*960:], frames[0][48*960:])

    @unittest.skipUnless(DLL.exists(), "Build the native renderer with python simulator/build.py")
    def test_forecast_does_not_show_yesterdays_time_beside_today(self):
        lib = ctypes.CDLL(str(DLL))
        data = copy.deepcopy(daily_sample.DEFAULT)
        data["transit_fetched"] = data["weather"]["fetched"]
        # 07:00 Berlin on 20 December to 00:01 Berlin on 21 December.
        data["now"] += 17 * 3600 + 60
        missing = daily_sample.draw(lib, data, "Unavailable", "Unavailable", screen=1)
        for view in ("Saved", "Fresh"):
            pixels = daily_sample.draw(lib, data, "Unavailable", view, screen=1)
            for y in range(48):
                start = y * 960
                self.assertEqual(pixels[start:start+840], missing[start:start+840])
        # A newer transit update must not make yesterday's weather look fresh.
        with_transit = daily_sample.draw(lib, data, "Fresh", "Saved", screen=1)
        for y in range(48):
            start = y * 960
            self.assertEqual(with_transit[start:start+840], missing[start:start+840])
        saved = daily_sample.draw(lib, data, "Unavailable", "Saved", screen=1)
        self.assertNotEqual(saved[48*960:88*960], missing[48*960:88*960])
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
            pixels = daily_sample.draw(lib, sample, "Saved", "Saved")
            self.assertEqual(len(pixels), 960*540)
            for y in range(540):
                self.assertEqual(pixels[y*960:y*960+15], b"\xff"*15)
                self.assertEqual(pixels[y*960+945:(y+1)*960], b"\xff"*15)
            self.assertEqual(pixels[530*960:], b"\xff"*(10*960))


if __name__ == "__main__":
    unittest.main()
