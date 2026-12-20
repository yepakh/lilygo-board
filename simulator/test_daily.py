import copy
import ctypes
from pathlib import Path
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

import daily_sample
import main

DLL = Path(__file__).resolve().parent / "dashboard.dll"


class DailyTests(unittest.TestCase):
    def test_physical_buttons_do_not_refresh_on_middle_press(self):
        board = main.BoardSimulator.__new__(main.BoardSimulator)
        board.app = "Daily"
        board.root = Mock()
        board.status = Mock()
        board.refresh = Mock()
        board.press("BOOT")
        board.release("BOOT")
        board.refresh.assert_not_called()
        board.root.after.assert_called_once()
        board.root.after_cancel.assert_called_once()
        board.press("GPIO21")
        board.release("GPIO21")
        board.refresh.assert_called_once()

    @unittest.skipUnless(DLL.exists(), "Build the native renderer with python simulator/build.py")
    def test_daily_refresh_passes_full_grayscale_image_to_tk(self):
        board = main.BoardSimulator.__new__(main.BoardSimulator)
        board.app = "Daily"
        board.lib = ctypes.CDLL(str(DLL))
        board.daily_data = copy.deepcopy(daily_sample.DEFAULT)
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

    @unittest.skipUnless(DLL.exists(), "Build the native renderer with python simulator/build.py")
    def test_independent_sources_and_edge_layouts(self):
        lib = ctypes.CDLL(str(DLL))
        data = copy.deepcopy(daily_sample.DEFAULT)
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
