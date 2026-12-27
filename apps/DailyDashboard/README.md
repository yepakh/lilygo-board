# Daily Dashboard

The board shows six scheduled departures for one stop, platform and line,
compact Open-Meteo weather, and a built-in daily phrase. Nonzero signed
departure offsets are snapshots from the latest VVO response. Facing the screen,
the left button (GPIO21) refreshes the selected screen. A short press of the
middle button (BOOT/GPIO0) switches screens and fetches fresh data for the
destination. Hold the middle button for two seconds and release it to open
Wi-Fi setup. The right button (RST) resets the board. Scheduled refreshes retain
the selected screen.

The Firmware Manager template supplies the stop ID, platform, exact line,
weather label and coordinates, and a Berlin-local `HH:MM` refresh time.
Defaults are stop 33000736, platform 1, line 66, Dresden at 51.05 / 13.74,
and 07:00. Stop IDs contain 1–20 digits, platform is 1–32 bytes, line is
1–12 printable ASCII characters without spaces, and the weather label is
1–24 UTF-8 bytes. Latitude and longitude must be within their geographic
ranges. Invalid configuration leaves the last valid settings active. Wi-Fi
credentials remain in the board setup.

The main screen requests current conditions, 12 upcoming hourly slots and today's
summary alongside transit. The two sources fail independently. The forecast
screen requests only daily weather for today and the next nine Berlin dates in
two rows of five. It does not request transit, current conditions or hourly
weather. Each refresh uses only its new responses. Failed sources show
Unavailable, and the header shows the latest successful same-day update time.
The forecast works without first opening the main screen. Older weather caches
remain untouched and are not used to fill failed requests. A failed clock sync
retries after six hours. The first occurrence of a repeated Berlin time is used
in autumn. A skipped spring time runs at the first available local minute.

If display memory allocation fails, the board retries once after 30 seconds.
After a second failure the panel retains its last image. The selected screen
remains active for the next button press or scheduled wake. With an invalid
clock, the board uses the clock recovery interval.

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
Daily 1.4 retains the main-screen timing encoding from daily-1.3. Forecast uses
a distinct weather-start marker and the existing weather-end marker without a
transit marker. The updated manager decodes daily-1.4. Older managers retain these
records as generic stages.
The legacy 12-record FIFO can evict clock and display pairs after an intervening
updater and boot. Source markers are saved together before sleep. Successful
wake registration is omitted to leave room for the source trace. Wake
registration failures are still recorded.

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
checks do not by themselves establish peak overlap safety. Deploy the updated
manager to decode daily-1.4 timing markers.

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
