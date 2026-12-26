# Dashboard simulator

On this PC, run `python simulator/main.py` from the repository root. The first run builds the renderer with MSYS2 GCC at `C:\msys64\ucrt64\bin` and the LilyGo library at `C:\Users\yegor\Documents\ChatGPT\LiLy Go Board\.tools\LilyGo-EPD47\src`. Override these paths using `LILYGO_GCC` and `LILYGO_EPD`. Python 3 with Tk is required. Delete `simulator/dashboard.dll` to rebuild after firmware changes, or run `python simulator/build.py`.

GPIO21 switches stops; hold it for two seconds to edit sample data. BOOT refreshes. RESET returns to stop 1. Offline shows the firmware's Wi-Fi-offline screen. Sample data is editable as JSON and saved in `simulator/sample.json`. The display remains unchanged between actions to model deep sleep.

The simulator compiles the Dashboard's `render` and `fitLabel` functions, `display.h`, and the LilyGo FiraSans font and font renderer. Its desktop controller approximates the application logic; it does not run the complete firmware, real Wi-Fi, web setup, live network requests, hardware timing, or e-paper ghosting. The settings editor is simulator-specific. Battery is a fixed sample value, not a consumption estimate. Sample departure offsets are recalculated on each refresh.

Run `python simulator/build.py` after changes to either renderer. Start weather
directly with `python simulator/main.py --weather`, or select Weather in the
application list. Select Fresh, Offline saved or No cache and press Refresh.
Edit sample data to try other conditions and extreme values. Weather samples
keep their original dates during offline simulation. The renderer is shared
with the board, while network, sleep and clock behavior require board tests.

Start Daily directly with `python simulator/main.py --daily`. Select Fresh or
Unavailable independently for transit and weather. Wi-Fi offline marks both
sources unavailable. Edit sample data to test fewer departures,
long names and extreme temperatures. GPIO21 refreshes Daily. A short BOOT
press switches between the main screen and the ten-day forecast and simulates
a new request for the destination. Forecast uses weather only.
Holding BOOT shows the Wi-Fi setup behavior in
the simulator. The desktop
does not perform network requests or enter deep sleep.

Generate the Daily preview with
`python simulator/export_daily.py apps/DailyDashboard/assets/preview.png`.
Use `--transit Unavailable` or `--weather Unavailable` to export other states.
Use `--screen forecast` to export the ten-day screen. The optional
`forecast` sample array supports missing dates and older sample files.

Generate the manifest preview from the same renderer with
`python simulator/export_weather.py apps/WeatherDashboard/assets/preview.png`.
