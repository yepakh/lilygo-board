# LilyGo e-paper board

Want to create your own dashboard with Codex? Start with the [dashboard factory guide](docs/dashboard-factory.md).

## Hardware

LILYGO T5-4.7-S3, ESP32-S3 with 16 MB flash, 8 MB OPI PSRAM and a 960 × 540 grayscale e-paper panel.

In Dashboard and BusScheduler, GPIO21 switches stops and BOOT (GPIO0) wakes and refreshes the board. Hold GPIO21 for two seconds in Dashboard or Weather Dashboard to open Wi-Fi setup, or hold it during updater startup. In Daily Dashboard, the left button (GPIO21) refreshes and the middle button (BOOT/GPIO0) selects the screen. Hold the middle button for two seconds and release it to open Wi-Fi setup. RST resets the board. GPIO0 is also the display driver's shift-register strobe. The display routine switches it to output while drawing and back to input afterwards. Do not attach a BOOT interrupt while the display is active.

The board sleeps between updates and may disappear from Windows serial ports. Weather Dashboard also wakes around 06:00 Europe/Berlin. Daily Dashboard wakes at its configured Berlin time. To enter upload mode, hold BOOT, press and release RST, then release BOOT.

## Battery checks

The dashboard uses button-only EXT1 wake. The T5 S3 v2.3 and v2.4 schematics show external pull-ups R8 and R46 on GPIO21 and GPIO0. The firmware lets the ESP32 shut down RTC peripherals during sleep. It checks the optional GT911 touch controller at both I²C addresses before sending its sleep command. Setup closes after five minutes without a page request or save. Hold the station button for two seconds to reopen it.

Compare against the previous firmware on the same board.

1. With USB disconnected, measure current in series with the battery after the screen settles. Watch for unexpected wakeups over several minutes. A battery percentage change alone is inconclusive because the display estimates charge from voltage.
2. Check BOOT refresh, GPIO21 station switching, and long-press setup after sleep. Let setup time out and check both buttons again. If a button is held low at sleep entry it can be excluded until the other button or RST wakes the board.
3. For active time, use 115200 baud serial logs. Compare repeated refreshes with the same Wi-Fi and weather cache state. The first connection learns the channel. Repeat after changing the router channel to verify recovery. USB changes the power conditions, so measure energy separately on battery power.

Reference hardware files are in the [LilyGo-EPD47 schematics](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/tree/esp32s3/schematic). The [vendor demo](https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/blob/esp32s3/examples/demo/demo.ino) also puts the touch controller to sleep.

## Project

- `apps/Dashboard` is the current dashboard.
- `apps/DashboardPreview` is the static layout preview.
- `apps/BusScheduler` is the two-stop scheduler configured through the firmware manager.
- `apps/WeatherDashboard` shows current weather, 12 hours and five days.
- `apps/DailyDashboard` combines six prioritized departures, compact weather and a daily phrase.
- `simulator` previews the transit, weather and daily renderers and sample data; see the [simulator guide](simulator/README.md). It does not simulate the updater or BusScheduler.

The Dashboard and FirmwareUpdater share QR setup and Wi-Fi settings. The updater opens setup when connection settings are missing. Hold GPIO21 for two seconds during updater startup to edit them. Join the temporary LilyGo-Setup network using the displayed QR code or password, then scan the second QR code. Enter the firmware manager HTTP origin and save. Saved passwords are never displayed. Leaving the password blank preserves it for the same Wi-Fi name. Setup expires after five minutes without a request. Dashboard setup also retains its stop and weather fields.

The manager URL and Wi-Fi credentials persist in ESP32 Preferences across updates. To supply a local default URL at build time, copy `libraries/LilyGoSetup/src/LilyGoSetupLocal.example.h` to `LilyGoSetupLocal.h` in the same directory and edit it. The local file is ignored by Git. A saved URL takes precedence.

The dashboard uses VVO departures and Open-Meteo weather. It stores Wi-Fi and stop settings in ESP32 Preferences. The local setup page runs on the board's temporary Wi-Fi network. The setup screen displays QR codes and a temporary password. Stop 1 is Bannewitzer Straße, ID 33000736, platform 1. Stop 2 is Südhöhe, ID 33000733, platform 4. Saved settings can be edited in setup.

## Quick start

1. Start the firmware manager and open its selection page on your home network. See [service setup](service/README.md).
2. Build an app with `make Dashboard`, `make BusScheduler`, `make WeatherDashboard` or `make DailyDashboard`, then upload its manifest as described in the [upload guide](service/README.md#upload-a-manifest).
3. If the board has not yet been migrated, install the permanent updater once over USB using the [bootloader guide](bootloader/README.md). Changing the partition layout overwrites part of the old FFat area; read that guide first.
4. On first setup, join the board's temporary Wi-Fi using the first QR code and open the setup page with the second. Enter the home Wi-Fi details and the manager's HTTP address, including its port. The credentials and address are saved on the board.
5. On the manager selection page, choose a firmware, fill in its settings and select **Apply firmware**. Press and release RST on the board. The updater checks the selected deployment, installs it if needed, and starts the app.

The manager shows the selected deployment; it does not confirm what a board has installed. Reset can take several seconds while the updater connects. If the service is unreachable, the updater starts the previously installed app when possible; this can take longer. The board and manager must be on the same reachable trusted network.

## Building on Windows

Install GNU Make, Arduino CLI, ESP32 Arduino core 2.0.17, ArduinoJson 6.21.5 and the ESP32-S3 branch of LilyGo-EPD47. The Makefile's default board settings use ESP32-S3, 16 MiB flash, 8 MiB OPI PSRAM and 3 MiB app slots. Keep these settings compatible with the [permanent updater layout](bootloader/README.md).

On this machine, the portable tools can be mapped to a short path to avoid Windows path-length problems. From PowerShell, check that `X:` is free before creating the mapping; adjust the path if the tools are installed elsewhere:

```powershell
subst X: "$env:USERPROFILE\Documents\ChatGPT\LiLy Go Board\.tools"
make Dashboard ARDUINO_CLI=X:/arduino-cli/arduino-cli.exe ARDUINO_CONFIG_DIR=X:/arduino-config EPD_LIBRARY=X:/LilyGo-EPD47
```

Run the command from the repository root. Replace `Dashboard` with `WeatherDashboard`, `DailyDashboard`, `BusScheduler`, `DashboardPreview` or `FirmwareUpdater`, or use `make` for all six. For the manager, upload the application image `build/firmware/<App>/<App>.ino.bin`, not its bootloader or partition table. Building does not flash the board.

## Permanent firmware updater

See [bootloader installation and recovery](bootloader/README.md) for the one-time USB migration, compatible app requirements and physical-reset behavior.

## Tests

Run `make test-dashboard-config` to compile and run the host C++ validation test. A C++11 compiler is required.

Run `make test-wifi-setup` to test connection validation and credential compatibility with a host C++11 compiler.


Run `make test-updater-flow` to check updater screen transitions and HTTP diagnostics with a host C++ compiler and Python.

Run `make test-deployment` to check boot decisions, deployment selection and transaction recovery with a host C++ compiler.

Run `make test-bus-scheduler` to check BusScheduler configuration and departure parsing. Set `ARDUINOJSON_DIR` to the ArduinoJson `src` directory if needed.

Run `make test-weather-dashboard` to check weather parsing, scheduling, cache
validation and the manager manifest. Rebuild the simulator with
`python simulator/build.py` and run `python -m unittest discover -s simulator -p "test_*.py"`.

Run `make test-daily-dashboard` for Daily Dashboard configuration, transit,
HTTP framing, schedule, cache and phrase tests. See
[Daily Dashboard](apps/DailyDashboard/README.md) for its settings and behavior.
