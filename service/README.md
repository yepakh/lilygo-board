# Firmware delivery

The server serves an ESP32-S3 **application** binary at `/firmware.bin`. Run Python 3.8 or newer on a machine on the board's LAN:

```powershell
python service/server.py --image C:\path\to\Dashboard.ino.bin --host 0.0.0.0 --port 8080
```

Allow the port through the host firewall and use the host's LAN IP in the updater configuration. Replace the image by an atomic rename while the service is running; do not overwrite it in place during a download. A missing image returns HTTP 503.

## Flash the initial updater

1. Copy `apps/FirmwareUpdater/config.example.h` to `config.h` in the same folder and set Wi-Fi credentials and the server URL. Keep `config.h` private.
2. Compile and upload the updater over USB with ESP32 Arduino core 2.0.17, board `esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi`. This partition scheme provides two 3 MB OTA application slots. Hold BOOT, tap RST and release BOOT if upload mode is needed.
3. Compile the target application using **the same board and partition scheme**. Serve its `.ino.bin` application image, not its bootloader, partition table, or merged image. The binary must fit in an OTA slot. Open the serial monitor at 115200 baud to see progress/errors. The updater retries every 30 seconds and reboots into the downloaded application after a successful flash.

The first USB upload installs the bootloader and partition table as well as the updater. OTA replaces the updater with the downloaded application; that application must implement OTA itself to receive further updates. Changing partition layouts requires another USB installation. Downloads that fail leave the updater bootable.

**Security:** this initial implementation uses unauthenticated HTTP. Run it only on a trusted, isolated LAN: anyone able to alter the server or network traffic can install arbitrary firmware. Do not expose it to the internet. TLS with verified certificates and authenticated/signed releases are needed before use on untrusted networks.
