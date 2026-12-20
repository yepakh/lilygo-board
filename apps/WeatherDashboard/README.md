# Weather Dashboard

Weather Dashboard shows current conditions, today's ranges, 12 upcoming hours,
and the next five calendar days. It refreshes on startup, on a short BOOT or
GPIO21 press, and around 06:00 Europe/Berlin each day. Hold GPIO21 for two
seconds to open the existing Wi-Fi setup. The board sleeps between updates.

The Firmware Manager configuration supplies the location label and coordinates.
The default is Dresden. Dates and the morning schedule use Europe/Berlin time
even when another location is selected. Open-Meteo supplies the forecast.
The location label can contain up to 24 UTF-8 bytes. Latitude must be between
−90 and 90, and longitude between −180 and 180.
If an update fails, the last complete forecast for the same location is shown
with an Offline timestamp. With no matching forecast, the screen shows Weather
unavailable. A failed clock sync retries after six hours.

Build with `make WeatherDashboard` using the root Makefile settings. See
`simulator/README.md` for the desktop preview and its limitations.

Board diagnostics use the existing `other` application category and the
`weather-1.0` version label. Startup, Wi-Fi, clock, forecast, display and
readiness events are queued locally and sent when the manager is reachable.
Sleep registration uses the existing `stage` event with `other` and an `ok`
outcome on success, or `unavailable` and an `error` outcome on failure or
deferred retry. Forecast and storage events use different codes. This keeps
the events compatible with deployed Firmware Manager versions.
