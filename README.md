# LilyGo dashboard

## Hardware

LILYGO T5-4.7-S3, ESP32-S3 with 16 MB flash, 8 MB OPI PSRAM and a 960 × 540 grayscale e-paper panel.

The physical GPIO21 button switches stops. Hold it for two seconds to open Wi-Fi setup. BOOT (GPIO0) wakes and refreshes the board. RST resets it. GPIO0 is also the display driver's shift-register strobe. The display routine switches it to output while drawing and back to input afterwards. Do not attach a BOOT interrupt while the display is active.

The board sleeps until a button is pressed and may disappear from Windows serial ports. It has no timed refresh. To enter upload mode, hold BOOT, press and release RST, then release BOOT.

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
- `apps/BusScheduler` is the original scheduler. Its private `secrets.h` was not present in the cloned repository.

The Dashboard and FirmwareUpdater share QR setup and Wi-Fi settings. The updater opens setup when connection settings are missing. Hold GPIO21 for two seconds during updater startup to edit them. Join the temporary LilyGo-Setup network using the displayed QR code or password, then scan the second QR code. Enter the firmware manager HTTP origin and save. Saved passwords are never displayed. Leaving the password blank preserves it for the same Wi-Fi name. Setup expires after five minutes without a request. Dashboard setup also retains its stop and weather fields.

The manager URL and Wi-Fi credentials persist in ESP32 Preferences across updates. To supply a local default URL at build time, copy `libraries/LilyGoSetup/src/LilyGoSetupLocal.example.h` to `LilyGoSetupLocal.h` in the same directory and edit it. The local file is ignored by Git. A saved URL takes precedence.

The dashboard uses VVO departures and Open-Meteo weather. It stores Wi-Fi and stop settings in ESP32 Preferences. The local setup page runs on the board's temporary Wi-Fi network. The setup screen displays QR codes and a temporary password. Stop 1 is Bannewitzer Straße, ID 33000736, platform 1. Stop 2 is Südhöhe, ID 33000733, platform 4. Saved settings can be edited in setup.

## Local build on this machine

The portable tools and LilyGo-EPD47 library are in the parent workspace's `.tools` directory. Arduino CLI uses the ESP32 core 2.0.17 and ArduinoJson 6.21.5. The LilyGo library's ESP32-S3 branch requires the ESP32 2.x core.

Windows path length limits affected compilation. The previous session mapped `X:` to the workspace `.tools` directory with `subst`. Check the mapping and recreate it if needed.

```powershell
subst X: 'C:UsersyegorDocumentsChatGPTLiLy Go Board.tools'
X:arduino-cliarduino-cli.exe compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi --library X:LilyGo-EPD47 --config-dir X:arduino-config --build-path X:live 'C:UsersyegorDocumentsChatGPTLiLy Go Boardlilygo-boardappsDashboard'
X:arduino-cliarduino-cli.exe upload --port COM3 --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi --config-dir X:arduino-config --input-dir X:live 'C:UsersyegorDocumentsChatGPTLiLy Go Boardlilygo-boardappsDashboard'
```

Check the actual port before uploading. Compilation and uploading may need access outside the sandbox. Never expose saved Wi-Fi credentials in logs or project files.


## Permanent firmware updater

See [bootloader installation and recovery](bootloader/README.md) for the one-time USB migration, compatible app requirements and physical-reset behavior.

## Building application binaries

From the repository root, run `make Dashboard`, `make DashboardPreview`, `make BusScheduler`, or `make FirmwareUpdater`. Run `make` to build all four. Each app's binaries are exported to `build/firmware/<App>/` and intermediate files go to `build/cache/<App>/`. Use the `<App>.ino.bin` application image for the firmware manager.

Install GNU Make, Arduino CLI, ESP32 Arduino core 2.0.17, ArduinoJson 6.21.5 and the LilyGo-EPD47 library. The ESP32 core provides the QR code encoder. The Makefile includes the shared LilyGoSetup library. BusScheduler requires its private `secrets.h` from `secrets.example.h`.

Override tool paths as needed, for example in PowerShell

```powershell
make Dashboard ARDUINO_CLI=arduino-cli ARDUINO_CONFIG_DIR=C:/tools/arduino-config EPD_LIBRARY=C:/tools/LilyGo-EPD47
```

`FQBN` can also be overridden. Windows may require a short drive mapping for the Arduino tools to avoid path length limits.

Run `make test-dashboard-config` to compile and run the host C++ validation test. A C++11 compiler is required.

Run `make test-wifi-setup` to test connection validation and credential compatibility with a host C++11 compiler.


Run `make test-updater-flow` to check updater screen transitions and HTTP diagnostics with a host C++ compiler and Python.

Run make test-deployment to check boot decisions, deployment selection and transaction recovery with a host C++ compiler.
