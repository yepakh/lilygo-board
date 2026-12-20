# BusScheduler

The two-stop departure board uses the firmware manager JSON configuration and the Wi-Fi saved by the permanent updater. GPIO21 switches stops and BOOT refreshes. The app sleeps after each refresh. Press RST to return to the updater.

The manager template uses `app: bus_scheduler`, required string fields `stop_1_id` and `stop_2_id`, and optional string fields `stop_1_platform` and `stop_2_platform`. Stop IDs contain 1–20 digits. An empty or omitted platform matches all platforms. Defaults match Dashboard Dresden stops. Valid settings are stored in the separate `busscheduler` Preferences namespace. Missing, invalid or differently named configurations leave the last valid settings unchanged. The application does not change Dashboard or Wi-Fi settings.

Build with `make BusScheduler` using the root Makefile and permanent-updater board settings. Run `make test-bus-scheduler` with a C++11 compiler and ArduinoJson 6.21.5 installed. Set `ARDUINOJSON_DIR` to the ArduinoJson `src` directory if it is installed elsewhere. The user reported that BusScheduler looks good and works on the project board. The full range of offline, malformed-response and wake recovery cases has not been verified on hardware.
