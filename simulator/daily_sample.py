"""Synthetic daily dashboard input for the shared native renderer."""
import copy
import ctypes
import json
from datetime import datetime, timedelta
from pathlib import Path

import weather_sample

DEFAULT_FILE = "daily-sample.json"
DEFAULT = {
    "stop": "Bannewitzer Straße", "line": "66", "now": 1797746400,
    "transit_fetched": 1797746400, "weather": copy.deepcopy(weather_sample.DEFAULT),
    "departures": [{"time": 1797746400 + m * 60, "delta": delta}
                   for m, delta in zip((4, 14, 24, 34, 44, 54), (2, -1, None, None, 3, None))],
}
VIEWS = ("Fresh", "Saved", "Unavailable")


def request_views(screen, transit, weather, offline):
    """Simulate the selected screen's requests and their independent results."""
    if offline:
        return ("Unavailable", "Unavailable")
    return (transit if screen == 0 else "Unavailable", weather)


def forecast_rows(data):
    """Use explicit forecast rows, or migrate an older five-day sample."""
    weather = data["weather"]
    if "forecast" in data:
        return data["forecast"]
    day = datetime.strptime(str(weather["days"][0]["date"]), "%Y%m%d").date() - timedelta(days=1)
    today = weather["today"]
    rows = [{"date": int(day.strftime("%Y%m%d")), "high": today["high"], "low": today["low"],
             "rain": today["rain"], "code": None}, *weather["days"]]
    return rows


DEFAULT["forecast"] = [
    {"date": int((datetime(2026, 12, 20) + timedelta(days=i)).strftime("%Y%m%d")),
     "high": hi, "low": lo, "rain": rain, "code": code}
    for i, (hi, lo, rain, code) in enumerate((
        (6, 1, 40, 2), (5, 2, 70, 61), (5, 1, 20, 3), (4, 0, 10, 2), (2, -2, 60, 73),
        (3, -1, 5, 0), (4, 0, 35, 3), (3, -2, 70, 61), (4, -1, 20, 2), (5, 1, 50, 61)))
]


def validate(data: dict) -> dict:
    if not isinstance(data, dict):
        raise ValueError("Daily sample must be an object")
    for key, limit in (("stop", 63), ("line", 12)):
        text = data.get(key)
        if not isinstance(text, str) or not text or len(text.encode("utf-8")) > limit or any(ord(c) < 32 for c in text):
            raise ValueError(f"{key} must contain 1 to {limit} UTF-8 bytes")
    for key in ("now", "transit_fetched"):
        value = data.get(key)
        if type(value) is not int or not 1577836800 <= value < 4133980800:
            raise ValueError(f"{key} must be a valid Unix timestamp")
    weather_sample.validate(data.get("weather"))
    forecast = forecast_rows(data)
    if not isinstance(forecast, list) or not 1 <= len(forecast) <= 10:
        raise ValueError("Forecast must contain one to ten days")
    previous_date = None
    for row in forecast:
        if not isinstance(row, dict) or any(k not in row for k in ("date", "high", "low", "rain", "code")):
            raise ValueError("Incomplete forecast day")
        if type(row["date"]) is not int or not 10000000 <= row["date"] <= 99999999:
            raise ValueError("Forecast date must be an eight-digit integer")
        try:
            day = datetime.strptime(str(row["date"]), "%Y%m%d").date()
        except (ValueError, TypeError) as exc:
            raise ValueError("Invalid forecast date") from exc
        if previous_date and day <= previous_date:
            raise ValueError("Forecast dates must increase")
        previous_date = day
        for key, low, high in (("high", -120, 100), ("low", -120, 100), ("rain", 0, 100), ("code", 0, 99)):
            value = row[key]
            if value is not None and (type(value) is not int or not low <= value <= high):
                raise ValueError(f"Invalid forecast {key}")
    rows = data.get("departures")
    if not isinstance(rows, list) or len(rows) > 6:
        raise ValueError("Departures must contain at most six entries")
    previous = 0
    for row in rows:
        if not isinstance(row, dict):
            raise ValueError("Invalid departure")
        stamp, delta = row.get("time"), row.get("delta")
        if type(stamp) is not int or not 1577836800 <= stamp < 4133980800 or stamp <= previous:
            raise ValueError("Departure times must be valid and increasing")
        if delta is not None and (type(delta) is not int or not -999 <= delta <= 999):
            raise ValueError("Departure delta must be null or a signed minute count")
        previous = stamp
    return data


def draw(lib, data, transit_view="Fresh", weather_view="Fresh", screen=0):
    validate(data)
    ip, lp = ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_longlong)
    fn = lib.draw_daily
    fn.argtypes = [ctypes.c_int]*3 + [ctypes.c_longlong]*3 + [ctypes.c_char_p]*3 + [ctypes.c_int, lp, ip, ip, ip, ip, lp, ip, ctypes.c_int, ip]
    fn.restype = ctypes.POINTER(ctypes.c_ubyte)
    ints = lambda values: (ctypes.c_int * len(values))(*values)
    longs = lambda values: (ctypes.c_longlong * len(values))(*values)
    current, today, times, hours, _, _ = weather_sample.renderer_values(data["weather"])
    forecast = []
    for row in forecast_rows(data):
        forecast.extend([row["date"], *(weather_sample.UNKNOWN if row[k] is None else row[k]
                                       for k in ("high", "low", "rain", "code"))])
    forecast.extend([0, weather_sample.UNKNOWN, weather_sample.UNKNOWN, weather_sample.UNKNOWN, weather_sample.UNKNOWN]
                    * (10 - len(forecast) // 5))
    rows = data["departures"]
    ptr = fn(data["weather"]["battery"], VIEWS.index(transit_view), VIEWS.index(weather_view),
             data["now"], data["transit_fetched"], data["weather"]["fetched"],
             data["stop"].encode(), data["weather"]["location"].encode(), data["line"].encode(), len(rows),
             longs([r["time"] for r in rows]), ints([r["delta"] or 0 for r in rows]),
             ints([r["delta"] is not None for r in rows]), ints(current), ints(today), longs(times), ints(hours),
             screen, ints(forecast))
    packed = ctypes.string_at(ptr, 960 * 540 // 2)
    pixels = bytearray(960 * 540)
    pixels[0::2] = bytes((x & 15) * 17 for x in packed)
    pixels[1::2] = bytes((x >> 4) * 17 for x in packed)
    return bytes(pixels)


def load():
    path = Path(__file__).parent / DEFAULT_FILE
    if path.exists():
        return validate(json.loads(path.read_text(encoding="utf-8")))
    return copy.deepcopy(DEFAULT)


def save_sample(path: Path, data: dict):
    """Validate the entire sample before replacing the editor's saved file."""
    validate(data)
    encoded = json.dumps(data, indent=2, ensure_ascii=False)
    path.write_text(encoded, encoding="utf-8")
