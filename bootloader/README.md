# Permanent updater boot arrangement

Target LILYGO T5-4.7-S3, 16 MiB flash, OPI PSRAM. The ESP-IDF 4.4.7 second-stage bootloader override starts the factory updater after a physical reset. Application deep-sleep wake starts the selected OTA app directly. Updater setup sleep carries a separate ticket and wakes the factory updater to reopen setup or recover a pending deployment. The updater sets a one-use RTC slow-memory ticket before restarting into the selected app. Other software resets return to the updater. The ticket uses the final 32-bit word of ESP32-S3 RTC slow memory at 0x50001FFC. Apps must leave this word unused. Deep-sleep wake does not modify it.

The two OTA slots remain 3 MiB each at their original offsets. NVS stays at 0x9000 and is preserved during migration. The factory updater occupies 0x610000–0x90FFFF, formerly part of FFat. The remaining FFat partition starts at 0x910000. Back up any FFat data before migration and recreate the filesystem afterwards if needed. The existing partition table cannot preserve its filesystem when its offset and size change.

## Build

Activate ESP-IDF 4.4.7 using its normal installation instructions, including its Python dependencies and ESP32-S3 toolchain. From the repository root run `python bootloader/build.py`. The output is in `build/bootloader-custom`. Build the updater with `make FirmwareUpdater` using Arduino ESP32 core 2.0.17 and the documented board settings. Use its application image `build/firmware/FirmwareUpdater/FirmwareUpdater.ino.bin`.

Compatible apps must be ESP32-S3 Arduino/ESP-IDF application images for this board, use the provided 3 MiB OTA slots, and use the same flash/PSRAM settings. Upload the application image alone. Leave the ticket word unused and avoid changing boot selection or the partition table. Wi-Fi compatibility keys are copied to the legacy dashboard namespace. The applied UTF-8 configuration is placed in Preferences namespace `fwconfig`, key `config`, for apps that understand it. An independent app can run without reading this key or including updater code.

## One-time USB migration

1. Back up the full flash securely before changing partitions. The backup contains credentials. Record the current partition layout and any FFat contents.
2. Enter ROM download mode by holding BOOT, pressing and releasing RST, then releasing BOOT. Identify the actual serial port.
3. With the ESP-IDF esptool installed, write the custom bootloader at 0x0, the new partition table at 0x8000, and the updater application at 0x610000. Substitute the actual port below.

```powershell
python -m esptool --chip esp32s3 --port COM3 write_flash --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0 build/bootloader-custom/bootloader/bootloader.bin 0x8000 build/bootloader-custom/partition_table/partition-table.bin 0x610000 build/firmware/FirmwareUpdater/FirmwareUpdater.ino.bin
```

This command preserves NVS, OTA data and existing OTA images. Do not use a full flash erase if you need saved settings. The first updater run records the existing selected OTA image as a fallback where available. If settings are missing, hold GPIO21 during updater startup to configure Wi-Fi and the manager URL.

## Operation and recovery

Physical reset checks the manager. An unchanged deployment starts without downloading. A different image is written to the inactive OTA slot and validated before configuration and boot selection are committed. A pending record allows an interrupted commit to resume. If the manager or download fails, the previously installed image is started when available. With no installed image, the updater displays an error and retries.

The image timestamp comes from the server and is stored as a 64-bit value. Deployment IDs also distinguish configuration changes and selection of older images. A legacy timestamp of zero requires a fresh download for a new deployment.

The manager uses unauthenticated HTTP on a trusted LAN. Image format validation does not establish application health or authenticity. Arbitrary apps can hang, alter settings, or fail after boot. Press RST to return to the updater and select another deployment. If the bootloader, partition table, or updater is damaged, use ROM download mode and restore the backup or reinstall these files. Physical switching, retained Wi-Fi and offline fallback were exercised on the project board. Power interruption during an update and all reset/sleep edge cases have not been verified on hardware.
