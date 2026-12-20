"""Synthetic weather scenarios for the shared board renderer."""
from datetime import date, datetime, timedelta, timezone

UNKNOWN = -32768
DEFAULT_FILE = "weather-sample.json"
DEFAULT = {
    "location": "Dresden", "battery": 82,
    "fetched": int(datetime(2026, 12, 20, 5, tzinfo=timezone.utc).timestamp()),
    "current": {"temperature": 3, "apparent": -1, "code": 2, "daylight": 1},
    "today": {"high": 6, "low": 1, "apparent_high": 3, "apparent_low": -4, "rain": 40},
    "hours": [
        {"time": int(datetime(2026, 12, 20, h, tzinfo=timezone.utc).timestamp()),
         "temperature": t, "rain": r, "code": c, "daylight": int(8 <= h + 1 <= 16)}
        for h, t, r, c in zip(range(6, 18), [3, 3, 4, 4, 5, 6, 6, 5, 5, 4, 3, 2],
                              [10, 10, 15, 15, 35, 40, 40, 25, 15, 10, 10, 5],
                              [3, 3, 2, 2, 61, 61, 61, 3, 3, 3, 2, 2])],
    "days": [
        {"date": int((date(2026, 12, 21) + timedelta(days=i)).strftime("%Y%m%d")),
         "high": hi, "low": lo, "rain": r, "code": c}
        for i, (hi, lo, r, c) in enumerate([(5, 2, 70, 61), (5, 1, 20, 3), (4, 0, 10, 2),
                                             (2, -2, 60, 73), (3, -1, 5, 0)])],
}


def validate(data: dict) -> dict:
    if not isinstance(data, dict):
        raise ValueError("Weather sample must be an object")
    name = data.get("location")
    if not isinstance(name, str) or not name or len(name.encode("utf-8")) > 24 or any(ord(c) < 32 for c in name):
        raise ValueError("Location must contain 1 to 24 UTF-8 bytes")

    def number(value, name, low, high, nullable=True):
        if value is None and nullable:
            return
        if isinstance(value, bool) or not isinstance(value, int) or not low <= value <= high:
            raise ValueError(f"{name} must be an integer from {low} to {high}")

    number(data.get("battery"), "Battery", -1, 100, False)
    number(data.get("fetched"), "Fetched time", 1577836800, 4133980799, False)
    for group, fields in (("current", {"temperature": (-120, 100), "apparent": (-140, 120),
                                      "code": (0, 99), "daylight": (0, 1)}),
                          ("today", {"high": (-120, 100), "low": (-120, 100), "apparent_high": (-140, 120),
                                     "apparent_low": (-140, 120), "rain": (0, 100)})):
        row = data.get(group)
        if not isinstance(row, dict):
            raise ValueError(f"{group} must be an object")
        for key, bounds in fields.items():
            if key not in row:
                raise ValueError(f"Missing {group}.{key}")
            number(row[key], key, *bounds)
    for group, count, fields in (("hours", 12, {"time": (1577836800, 4133980799), "temperature": (-120, 100),
                                               "rain": (0, 100), "code": (0, 99), "daylight": (0, 1)}),
                                 ("days", 5, {"date": (20200101, 21001231), "high": (-120, 100),
                                             "low": (-120, 100), "rain": (0, 100), "code": (0, 99)})):
        rows = data.get(group)
        if not isinstance(rows, list) or len(rows) != count:
            raise ValueError(f"{group} must contain exactly {count} entries")
        for row in rows:
            if not isinstance(row, dict) or any(key not in row for key in fields):
                raise ValueError(f"Incomplete {group} entry")
            for key, bounds in fields.items():
                number(row[key], key, *bounds, nullable=key not in ("time", "date"))
    times = [r["time"] for r in data["hours"]]
    if times[0] <= data["fetched"] or any(b - a != 3600 for a, b in zip(times, times[1:])):
        raise ValueError("Hours must be consecutive and follow the update")
    try:
        days = [datetime.strptime(str(r["date"]), "%Y%m%d").date() for r in data["days"]]
    except ValueError as exc:
        raise ValueError("Invalid forecast date") from exc
    if any(b - a != timedelta(days=1) for a, b in zip(days, days[1:])):
        raise ValueError("Forecast dates must be consecutive")
    return data


def renderer_values(data: dict):
    """Return flat values matching draw_weather's C interface."""
    def val(value):
        return UNKNOWN if value is None else value

    current = [val(data["current"][k]) for k in ("temperature", "apparent", "code", "daylight")]
    today = [val(data["today"][k]) for k in ("high", "low", "apparent_high", "apparent_low", "rain")]
    times = [r["time"] for r in data["hours"]]
    hours = [val(r[k]) for r in data["hours"] for k in ("temperature", "rain", "code", "daylight")]
    dates = [r["date"] for r in data["days"]]
    days = [val(r[k]) for r in data["days"] for k in ("high", "low", "rain", "code")]
    return current, today, times, hours, dates, days
