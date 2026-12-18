# LilyGo dashboard

## Hardware

LILYGO T5-4.7-S3, ESP32-S3 with 16 MB flash, 8 MB OPI PSRAM and a 960 × 540 grayscale e-paper panel.

The physical GPIO21 button switches stops. Hold it for two seconds to open Wi-Fi setup. BOOT (GPIO0) wakes and refreshes the board. RST resets it. GPIO0 is also the display driver's shift-register strobe. The display routine switches it to output while drawing and back to input afterwards. Do not attach a BOOT interrupt while the display is active.

The board sleeps until a button is pressed and may disappear from Windows serial ports. It has no timed refresh. To enter upload mode, hold BOOT, press and release RST, then release BOOT.

## Project

- `apps/Dashboard` is the current dashboard.
- `apps/DashboardPreview` is the static layout preview.
- `apps/BusScheduler` is the original scheduler. Its private `secrets.h` was not present in the cloned repository.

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

