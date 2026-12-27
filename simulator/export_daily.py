"""Export the shared daily renderer as a grayscale PNG."""
import argparse
import ctypes
from pathlib import Path

import daily_sample
from export_weather import png

HERE = Path(__file__).resolve().parent

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("--transit", choices=daily_sample.VIEWS, default="Fresh")
    parser.add_argument("--weather", choices=daily_sample.VIEWS, default="Fresh")
    parser.add_argument("--screen", choices=("main", "forecast"), default="main")
    args = parser.parse_args()
    image = daily_sample.draw(ctypes.CDLL(str(HERE / "dashboard.dll")), daily_sample.load(),
                              args.transit, args.weather, int(args.screen == "forecast"))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(png(image))
