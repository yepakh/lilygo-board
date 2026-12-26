# Daily Dashboard

The board shows six scheduled departures for one stop, platform and line,
compact Open-Meteo weather, and a built-in daily phrase. Nonzero signed
departure offsets are snapshots from the last VVO response. Facing the screen,
the left button (GPIO21) refreshes both sources. A short press of the middle
button (BOOT/GPIO0) switches between the main screen and the ten-day forecast
using saved data without a network request. Hold the middle button for two
seconds and release it to open Wi-Fi setup. The right button (RST) resets the board.
Manual and scheduled refreshes retain the selected screen.

The Firmware Manager template supplies the stop ID, platform, exact line,
weather label and coordinates, and a Berlin-local `HH:MM` refresh time.
Defaults are stop 33000736, platform 1, line 66, Dresden at 51.05 / 13.74,
and 07:00. Stop IDs contain 1–20 digits, platform is 1–32 bytes, line is
1–12 printable ASCII characters without spaces, and the weather label is
1–24 UTF-8 bytes. Latitude and longitude must be within their geographic
ranges. Invalid configuration leaves the last valid settings active. Wi-Fi
credentials remain in the board setup.

The two sources fail independently. Weather uses the last matching location
snapshot. Transit uses a matching snapshot from the same Berlin day only.
Saved data retains its original update time, including a valid empty transit
response. A failed clock sync retries after six hours. The first occurrence of a
repeated Berlin time is used in autumn. A skipped spring time runs at the first
available local minute.

The forecast shows today and the next nine Berlin dates in two rows of five.
Its top header follows the main screen's date and update layout, with the
location below it. The main header shows the latest same-day update time.
Mixed source states identify the cached source by name. Cached sources are marked Saved.
Older sources retain their dated stamps below the header. The adjacent update
time appears only for updates on the current Berlin day.
It uses the same location and update as the main weather view. Older five-day
weather caches remain readable. Dates absent from a saved cache appear as
Unavailable until a successful weather refresh. Saved forecasts are matched
to the current date as days pass. The new cache is written only after a
successful response.
After a successful refresh, older firmware cannot read the larger cache on
downgrade. Its offline weather remains unavailable until it refreshes online.
If display memory allocation fails, the board retries once after 30 seconds.
After a second failure it restores the last displayed screen and waits for a
button press or the normal scheduled wake. With an invalid clock, it uses the
clock recovery interval.

After connecting to Wi-Fi, the board requests UTC time from the configured
Firmware Manager with a 300 ms deadline for a valid RTC or 900 ms for an
invalid clock. Each deadline includes DNS and the complete HTTP response. The manager host clock
must be accurate and the LAN trusted. The board validates the response and
sets the system clock. If the manager is unavailable or invalid, a usable RTC
continues immediately while NTP starts in the background. Without a usable
RTC, the board waits up to ten seconds for the existing NTP fallback. Berlin
local time and daylight saving rules remain unchanged. The external weather and
transit requests continue to validate TLS certificates.

Diagnostics record separate transit and weather durations and the clock source.
Uploads run in a background task after Wi-Fi connects and never block the data
requests. Older managers accept the stored Stage records as generic events.
Three markers are saved together before sleep for the next upload. In parallel
mode both durations begin at dispatch, including task admission and scheduling.
In sequential mode transit completion marks weather dispatch. Each source
records its own completion. The updated manager decodes daily-1.3 markers
and continues to decode daily-1.2 records.
Daily uses the boot event as its start marker and retains `app_ready` for
startup timing. Clock and display start/end pairs are recorded normally.
The first source marker encodes clock source and fetch mode. The legacy
12-record FIFO can evict clock and display pairs after an intervening updater
and boot. The final three source markers survive that sequence, matching the
daily-1.2 retention behavior. Successful wake registration is omitted to leave
room for the source trace. Wake registration failures are still recorded.

Transit runs in a bounded 12 KiB FreeRTOS task while weather runs on the
Arduino task. The caller waits for both before using their results or disabling
Wi-Fi. The task is only started with at least 120 KiB of free internal heap,
a 48 KiB largest block and 48 KiB free PSRAM. Task creation failure also uses
sequential fetching. These admission limits are conservative starting values
and require physical validation. DNS is resolved separately for each provider
and TLS still verifies the original hostname and certificate.

For a physical comparison, build once with
`--build-property compiler.cpp.extra_flags=-DDAILY_PARALLEL_FETCH=0` and once
with the default setting. On the same board and network, compare repeated
button refreshes and cold starts. Record the mode, per-source and startup
durations, TLS heap and largest block, heap low-water mark, free PSRAM, task
stack high-water marks and any failures. The heap low-water mark is cumulative
since boot, so compare fresh boots as well. Serial readings and admission
checks do not by themselves establish peak overlap safety. Install the updated
manager to decode the new timing markers.

Build with `make DailyDashboard` using the root board and partition settings.
Run `make test-daily-dashboard` with C++11 and ArduinoJson 6.21.5. Set
`ARDUINOJSON_DIR` if needed. Run `python simulator/build.py` and
`python -m unittest discover -s simulator -p "test_*.py"` for renderer checks.
Regenerate the manifest preview with
`python simulator/export_daily.py apps/DailyDashboard/assets/preview.png`.
Use `--screen forecast` to export the ten-day screen.

The 366 phrases are embedded in firmware. The four attributed quotations
include their source links in `daily_phrases.h`. Selection uses the Berlin
calendar day, with a fixed fallback when the clock is unavailable.

Physical-board checks remain necessary for button wake and hold, display strobe
release, sleep current, Wi-Fi setup, TLS on the board and scheduled wake
across a clock change. The simulator cannot verify these behaviors.
