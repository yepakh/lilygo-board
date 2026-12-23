# Daily Dashboard

The board shows six scheduled departures for one stop, platform and line,
compact Open-Meteo weather, and a built-in daily phrase. Nonzero signed
departure offsets are snapshots from the last VVO response. Facing the screen,
the left button (GPIO21) refreshes both sources. A short press of the middle
button (BOOT/GPIO0) cycles the screen index without refreshing. There is one
screen today, so the image stays unchanged. Hold the middle button for two
seconds and release it to open Wi-Fi setup. The right button (RST) resets the board.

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
The clock result marks transit start, and transit completion marks weather
start. These timestamps are saved together before sleep for the next upload.
Daily uses the boot event as its start marker and retains `app_ready` for
startup timing. It omits the redundant `app_start` event to leave room for
the previous refresh's source timestamps in the bounded queue.
The serial log reports free internal heap, largest block, heap low-water mark
and free PSRAM while each TLS connection is alive. Compare these readings with
the separate request durations on a physical board before considering
concurrent requests. These readings do not establish peak overlap safety alone.

Build with `make DailyDashboard` using the root board and partition settings.
Run `make test-daily-dashboard` with C++11 and ArduinoJson 6.21.5. Set
`ARDUINOJSON_DIR` if needed. Run `python simulator/build.py` and
`python -m unittest discover -s simulator -p "test_*.py"` for renderer checks.
Regenerate the manifest preview with
`python simulator/export_daily.py apps/DailyDashboard/assets/preview.png`.

The 366 phrases are embedded in firmware. The four attributed quotations
include their source links in `daily_phrases.h`. Selection uses the Berlin
calendar day, with a fixed fallback when the clock is unavailable.

Physical-board checks remain necessary for button wake and hold, display strobe
release, sleep current, Wi-Fi setup, TLS on the board and scheduled wake
across a clock change. The simulator cannot verify these behaviors.
