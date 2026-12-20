# Base firmware installation and recovery

Target LILYGO T5-4.7-S3, 16 MiB flash, OPI PSRAM, Arduino ESP32 core 2.0.17 and ESP-IDF 4.4.7. The custom bootloader starts a base updater on physical reset. Application deep-sleep wake continues directly into the selected application. A one-use RTC slow-memory ticket at `0x50001FFC` distinguishes updater handoff and setup sleep. Compatible applications must leave that word unused.

The application OTA slots remain at `0x10000` and `0x310000`, each 3 MiB. The base slots are factory at `0x610000` and test at `0x910000`. Using the test subtype keeps the ESP-IDF 4.4.7 application OTA count and sequence interpretation unchanged. Two 4 KiB sectors at `0xC10000` hold the independent base journal. FFat begins at `0xC12000` and has reduced capacity. NVS and application OTA data retain their offsets.

The bootloader and partition table require USB installation. Flash encryption and secure boot are unsupported by this migration. Wireless updates change only the inactive base slot and its journal.

## Build

Activate ESP-IDF 4.4.7 with its Python dependencies and ESP32-S3 toolchain. From the repository root run `python bootloader/build.py`. Build `make FirmwareUpdater` with the documented Arduino board settings. Use `build/firmware/FirmwareUpdater/FirmwareUpdater.ino.bin` for the base image. Upload that image through `/manage` with a unique version label. The initial USB-installed updater is displayed as `bootstrap` until a versioned release is confirmed.

## One-time USB migration

1. Securely back up the entire flash before changing anything. It contains credentials. Record the current partition layout and back up any FFat files separately. The new FFat offset and size require recreating the filesystem and restoring its files as needed.
2. Enter ROM download mode by holding BOOT, pressing and releasing RST, then releasing BOOT. Identify the actual serial port. These commands use COM3 as an example.
3. Back up the full flash with the installed ESP-IDF esptool. Keep the backup private and verify it before continuing.

```powershell
python -m esptool --chip esp32s3 --port COM3 --after no_reset read_flash 0x0 0x1000000 full-flash-backup.bin
Get-FileHash full-flash-backup.bin -Algorithm SHA256
```

4. Erase only the new base journal sectors so old FFat data cannot be interpreted as a journal. Install the bootloader, partition table and bootstrap updater. Do not erase the full flash if retaining settings and application images.

```powershell
python -m esptool --chip esp32s3 --port COM3 --after no_reset erase_region 0xC10000 0x2000
python -m esptool --chip esp32s3 --port COM3 write_flash --flash_mode dio --flash_freq 80m --flash_size 16MB 0x0 build/bootloader-custom/bootloader/bootloader.bin 0x8000 build/bootloader-custom/partition_table/partition-table.bin 0x610000 build/firmware/FirmwareUpdater/FirmwareUpdater.ino.bin
```

The updater retains NVS, application OTA data and both application images. Existing selected application firmware is recorded as a fallback. If connection settings are missing, hold GPIO21 during updater startup to configure Wi-Fi and the manager URL. Recreate FFat only after backing up its contents.

If migration fails, re-enter ROM download mode and restore the verified full-flash backup using esptool. Restoring it also restores the backed-up credentials and previous layout.

## Operation and recovery

On reset the updater checks the selected base release before the application deployment. It verifies the compatibility marker, ESP32-S3 image, size and SHA-256, then stages a trial in the inactive base slot. The bootloader records the trial before starting it. The updater confirms after local storage checks and application journal recovery. Manager or Wi-Fi unavailability does not reject the updater. Success or rollback is shown for about two seconds before normal application startup.

Reset an unconfirmed candidate to return to the last confirmed updater. The startup task watchdog also provides recovery where it can run. A rejected selection is skipped until explicitly applied again. A failed download leaves the confirmed updater intact and may be retried on the next reset. Clearing the manager selection leaves the installed updater unchanged. An older release may be selected for downgrade.

Application images must use the same flash and PSRAM settings and the 3 MiB OTA slots. Upload the application image alone. The shared `fwconfig` Preferences namespace stores the rendered configuration under `config`. Existing application deployment APIs and configuration remain independent of the base selection.

The service uses unauthenticated HTTP on a trusted LAN. Compatibility and digest checks detect mistakes and corruption, and provide no authenticity guarantee. A failed boot before the startup watchdog is active may require physical RST. Damage to the bootloader, partition table or both base slots requires USB recovery.

The application deployment timestamp is stored as a 64-bit value. Deployment IDs distinguish configuration changes and selection of older images. A legacy timestamp of zero requires a fresh download for a new deployment.

## Physical verification checklist

These checks require separate authorization and a board. They have not been performed by the automated tests.

- [ ] Back up flash, migrate, verify NVS, Wi-Fi, application selection and configuration survive, and restore FFat files if used.
- [ ] Upload and apply a release, press RST, verify success, QR version and automatic application startup.
- [ ] Repeat upgrades and downgrades across both base slots. Verify an unchanged release does not download again.
- [ ] Change application deployment independently. Verify reset and application deep-sleep wake retain existing behavior.
- [ ] Interrupt a download and journal writes with power loss. Verify the confirmed updater remains available.
- [ ] Start a candidate that fails or hangs before confirmation. Verify watchdog or RST rollback, notice and version, and no retry until reapplication.
- [ ] Disconnect Wi-Fi or the manager during a trial. Verify local confirmation and existing application fallback.
