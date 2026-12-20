"""Dashboard rendering simulator; run with Python 3 on Windows."""
import ctypes
import json
import os
from pathlib import Path
import subprocess
import sys
import time
import tkinter as tk
from tkinter import ttk, messagebox
import weather_sample

HERE = Path(__file__).resolve().parent
DATA = HERE / "sample.json"
WEATHER_DATA = HERE / weather_sample.DEFAULT_FILE
DEFAULT = {"stops": [{"name": "Dresden Hauptbahnhof", "departures": [{"line": "66", "destination": "Mockritz", "minutes": 3, "delay": 0}, {"line": "11", "destination": "Buehlau", "minutes": 8, "delay": 2}]}, {"name": "Dresden Postplatz", "departures": [{"line": "4", "destination": "Weinboehla", "minutes": 5, "delay": 0}, {"line": "62", "destination": "Johannstadt", "minutes": 12, "delay": 1}]}], "temperature": 12, "rain": 35, "weather_code": 2, "battery": 75}


def renderer_needs_build():
    dll = HERE / "dashboard.dll"
    if not dll.exists():
        return True
    repo = Path(os.environ.get("LILYGO_REPO", HERE.parent))
    sources = (HERE / "adapter.cpp", HERE / "graphics.c", HERE / "build.py",
               repo / "apps/Dashboard/Dashboard.ino", repo / "apps/WeatherDashboard/weather_render.h",
               repo / "apps/WeatherDashboard/weather_model.h", repo / "libraries/LilyGoSetup/src/LilyGoDisplay.h")
    return any(path.exists() and path.stat().st_mtime > dll.stat().st_mtime for path in sources)


def validate_sample_data(data):
    """Validate the entire model before accepting it for either stop."""
    if not isinstance(data, dict):
        raise ValueError("Sample data must be an object")

    def integer(value, label, low, high):
        if isinstance(value, bool) or not isinstance(value, int) or not low <= value <= high:
            raise ValueError(f"{label} must be an integer from {low} to {high}")

    def text(value, label):
        if not isinstance(value, str) or "\0" in value:
            raise ValueError(f"{label} must be text without null characters")
        try:
            value.encode("utf-8")
        except UnicodeEncodeError as exc:
            raise ValueError(f"{label} must be valid UTF-8 text") from exc

    stops = data.get("stops")
    if not isinstance(stops, list) or len(stops) != 2:
        raise ValueError("Exactly two stops are required")
    for i, stop in enumerate(stops, 1):
        if not isinstance(stop, dict):
            raise ValueError(f"Stop {i} must be an object")
        text(stop.get("name"), f"Stop {i} name")
        rows = stop.get("departures")
        if not isinstance(rows, list):
            raise ValueError(f"Stop {i} departures must be a list")
        for j, row in enumerate(rows, 1):
            label = f"Stop {i}, departure {j}"
            if not isinstance(row, dict):
                raise ValueError(f"{label} must be an object")
            text(row.get("line"), f"{label} line")
            text(row.get("destination"), f"{label} destination")
            integer(row.get("minutes"), f"{label} minutes", 0, 525600)
            integer(row.get("delay", 0), f"{label} delay", -525600, 525600)
    integer(data.get("temperature"), "Temperature", -100, 100)
    integer(data.get("rain"), "Rain", 0, 100)
    integer(data.get("weather_code"), "Weather code", 0, 999)
    integer(data.get("battery"), "Battery", -1, 100)
    return data

class BoardSimulator:
    def __init__(self, root):
        self.root = root
        self.stop = 0
        self.held = False
        self.app = "Weather" if "--weather" in sys.argv else "Transit"
        self.data = json.loads(DATA.read_text(encoding="utf-8")) if DATA.exists() else DEFAULT
        self.weather_data = json.loads(WEATHER_DATA.read_text(encoding="utf-8")) if WEATHER_DATA.exists() else weather_sample.DEFAULT
        weather_sample.validate(self.weather_data)
        self.offline = tk.BooleanVar(value=False)
        self.weather_view = tk.StringVar(value="Fresh")
        self.app_choice = tk.StringVar(value=self.app)
        self.lib = ctypes.CDLL(str(HERE / "dashboard.dll"))
        self.draw = self.lib.draw_dashboard
        self.draw.argtypes = [ctypes.c_int]*6 + [ctypes.c_longlong, ctypes.c_char_p, ctypes.c_char_p, ctypes.c_char_p, ctypes.POINTER(ctypes.c_int), ctypes.POINTER(ctypes.c_int), ctypes.c_int]
        self.draw.restype = ctypes.POINTER(ctypes.c_ubyte)
        self.draw_weather = self.lib.draw_weather
        ip = ctypes.POINTER(ctypes.c_int)
        self.draw_weather.argtypes = [ctypes.c_int, ctypes.c_int, ctypes.c_longlong, ctypes.c_char_p,
                                      ip, ip, ctypes.POINTER(ctypes.c_longlong), ip, ip, ip]
        self.draw_weather.restype = ctypes.POINTER(ctypes.c_ubyte)
        root.title("LilyGo T5-4.7-S3 simulator")
        self.screen = tk.Label(root)
        self.screen.pack(padx=12, pady=12)
        controls = ttk.Frame(root); controls.pack()
        choice = ttk.Combobox(controls, textvariable=self.app_choice, values=("Transit", "Weather"), state="readonly", width=9)
        choice.pack(side="left", padx=5)
        choice.bind("<<ComboboxSelected>>", self.select_app)
        for name in ("BOOT", "GPIO21", "RESET"):
            b = ttk.Button(controls, text=name); b.pack(side="left", padx=5)
            b.bind("<ButtonPress-1>", lambda e,n=name: self.press(n))
            b.bind("<ButtonRelease-1>", lambda e,n=name: self.release(n))
        ttk.Checkbutton(controls, text="Wi-Fi offline", variable=self.offline, command=self.refresh).pack(side="left", padx=8)
        weather_controls = ttk.Frame(root); weather_controls.pack(pady=5)
        for value in ("Fresh", "Offline saved", "No cache"):
            ttk.Radiobutton(weather_controls, text=value, value=value, variable=self.weather_view,
                            command=self.refresh).pack(side="left", padx=5)
        ttk.Button(weather_controls, text="Refresh", command=self.refresh).pack(side="left", padx=5)
        ttk.Button(controls, text="Edit sample data", command=self.edit).pack(side="left")
        self.status = tk.StringVar(value="Deep sleep — image retained. Hold GPIO21 for settings.")
        ttk.Label(root, textvariable=self.status).pack(pady=8)
        self.refresh()

    def select_app(self, event=None):
        self.app = self.app_choice.get()
        self.refresh()

    def show_pixels(self, ptr):
        packed = ctypes.string_at(ptr, 960*540//2)
        pixels = bytearray(960*540)
        pixels[0::2] = bytes((x & 15)*17 for x in packed)
        pixels[1::2] = bytes((x >> 4)*17 for x in packed)
        self.image = tk.PhotoImage(data=b"P5\n960 540\n255\n" + bytes(pixels), format="PPM")
        self.screen.configure(image=self.image)

    def refresh_weather(self):
        d = self.weather_data
        current, today, times, hours, dates, days = weather_sample.renderer_values(d)
        ints = lambda values: (ctypes.c_int * len(values))(*values)
        view = ("Fresh", "Offline saved", "No cache").index(self.weather_view.get())
        ptr = self.draw_weather(d["battery"], view, d["fetched"], d["location"].encode(),
                                ints(current), ints(today), (ctypes.c_longlong * len(times))(*times),
                                ints(hours), ints(dates), ints(days))
        self.show_pixels(ptr)

    def refresh(self):
        try:
            if self.app == "Weather":
                self.refresh_weather()
                return
            d = self.data; stop = d["stops"][self.stop]; rows = stop["departures"][:6]
            names = b"".join(r["destination"].encode()+b"\0" for r in rows)
            lines = b"".join(r["line"].encode()+b"\0" for r in rows)
            offsets = (ctypes.c_int*len(rows))(*(int(r["minutes"]) for r in rows))
            delays = (ctypes.c_int*len(rows))(*(int(r.get("delay",0)) for r in rows))
            ptr = self.draw(self.stop, self.offline.get(), int(d["temperature"]), int(d["rain"]), int(d["weather_code"]), int(d["battery"]), int(time.time()), stop["name"].encode(), names, lines, offsets, delays, len(rows))
            self.show_pixels(ptr)
        except Exception as exc:
            messagebox.showerror("Simulator error", str(exc)); raise

    def press(self, name):
        if name == "GPIO21":
            self.held = False
            self.timer = self.root.after(2000, self.hold)
    def hold(self):
        self.held = True
        self.edit()
    def release(self, name):
        if name == "GPIO21":
            self.root.after_cancel(self.timer)
            if self.held: return
            if self.app == "Transit": self.stop ^= 1
        elif name == "RESET": self.stop = 0
        self.refresh()
        self.status.set("Deep sleep — image retained. Hold GPIO21 for settings.")
    def edit(self):
        dialog = tk.Toplevel(self.root); dialog.title("Sample data (JSON)")
        text = tk.Text(dialog, width=80, height=28); text.pack(fill="both", expand=True)
        weather = getattr(self, "app", "Transit") == "Weather"
        text.insert("1.0", json.dumps(self.weather_data if weather else self.data, indent=2, ensure_ascii=False))
        def save():
            try:
                value=json.loads(text.get("1.0", "end"))
                if weather:
                    weather_sample.validate(value)
                else:
                    validate_sample_data(value)
                (WEATHER_DATA if weather else DATA).write_text(json.dumps(value, indent=2, ensure_ascii=False), encoding="utf-8")
                if weather: self.weather_data = value
                else: self.data = value
                self.refresh(); dialog.destroy()
            except Exception as exc: messagebox.showerror("Invalid data", str(exc), parent=dialog)
        ttk.Button(dialog, text="Save and refresh", command=save).pack(pady=6)

if __name__ == "__main__":
    if renderer_needs_build():
        try: subprocess.run([sys.executable, str(HERE / "build.py")], check=True)
        except Exception as exc:
            root=tk.Tk(); root.withdraw(); messagebox.showerror("Build failed", str(exc)); raise
    root=tk.Tk(); BoardSimulator(root); root.mainloop()


