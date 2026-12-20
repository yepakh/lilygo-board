"""Synthetic daily dashboard input for the shared native renderer."""
import copy
import ctypes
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


def draw(lib, data, transit_view="Fresh", weather_view="Fresh"):
    validate(data)
    ip, lp = ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_longlong)
    fn = lib.draw_daily
    fn.argtypes = [ctypes.c_int]*3 + [ctypes.c_longlong]*3 + [ctypes.c_char_p]*3 + [ctypes.c_int, lp, ip, ip, ip, ip, lp, ip]
    fn.restype = ctypes.POINTER(ctypes.c_ubyte)
    ints = lambda values: (ctypes.c_int * len(values))(*values)
    longs = lambda values: (ctypes.c_longlong * len(values))(*values)
    current, today, times, hours, _, _ = weather_sample.renderer_values(data["weather"])
    rows = data["departures"]
    ptr = fn(data["weather"]["battery"], VIEWS.index(transit_view), VIEWS.index(weather_view),
             data["now"], data["transit_fetched"], data["weather"]["fetched"],
             data["stop"].encode(), data["weather"]["location"].encode(), data["line"].encode(), len(rows),
             longs([r["time"] for r in rows]), ints([r["delta"] or 0 for r in rows]),
             ints([r["delta"] is not None for r in rows]), ints(current), ints(today), longs(times), ints(hours))
    packed = ctypes.string_at(ptr, 960 * 540 // 2)
    pixels = bytearray(960 * 540)
    pixels[0::2] = bytes((x & 15) * 17 for x in packed)
    pixels[1::2] = bytes((x >> 4) * 17 for x in packed)
    return bytes(pixels)


def load():
    path = Path(__file__).parent / DEFAULT_FILE
    if path.exists():
        import json
        return validate(json.loads(path.read_text(encoding="utf-8")))
    return copy.deepcopy(DEFAULT)
