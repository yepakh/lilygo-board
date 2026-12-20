# Firmware delivery

## Base firmware releases

Upload the `FirmwareUpdater.ino.bin` application image through `/manage` with a unique version label. Uploading does not select it. On `/`, apply or clear the base firmware selection independently of the application deployment. Applying again creates a new selection, allowing a rejected trial to be retried. Older releases can be selected for downgrade. The board shows its running version on the QR setup screen.

See [installation and recovery](../bootloader/README.md) for the required one-time USB migration and physical verification checklist.

The base API provides `GET /api/base/releases`, `POST /api/base/releases` with `version` and base64 `image`, and `GET /api/base/releases/<version>/firmware.bin`. A version is immutable. An identical upload succeeds, and conflicting content returns HTTP 409. Labels contain 1–47 ASCII letters, digits, dots, underscores, plus or minus signs and begin with a letter or digit.

`GET /api/base/status` returns the selection or null. `GET /api/base/selection` returns its ID, version, size, SHA-256, compatibility and chip, or HTTP 404 when cleared. `POST /api/base/selection` accepts `version` and creates a new selection even when reapplied. `DELETE /api/base/selection` clears it. These endpoints do not change application deployments.

A local web interface stores firmware binaries and their plain-text configuration templates. Run Python 3.8 or newer:

```powershell
python service/server.py --data firmware-data.sqlite3 --host 0.0.0.0 --port 8080
```

Open `http://<server-lan-ip>:8080` to select and apply firmware. Open `/manage` to add, edit or delete firmware. Save an ESP32-S3 application `.bin` and an optional text template. A placeholder such as `{{stop_id}}` creates a field when the firmware is selected. Fill in the fields and choose **Apply firmware**. The resulting text and image are saved together as a deployment, ready for the board. Templates and rendered configuration are limited to 2048 UTF-8 bytes; firmware is limited to 3 MiB. An empty template is supported.

The SQLite database contains firmware and configuration values, potentially including secrets. Keep it private, back it up securely, and set appropriate filesystem permissions. The database is plaintext. This service is for one shared active deployment; it does not target individual boards. Every board using it receives the same deployment. Applying a deployment makes it available; the initial updater polls every 30 seconds until it can install one. Historical deployments are retained so an in-progress download always receives the matching image.

## Flash the initial updater

1. Copy `apps/FirmwareUpdater/config.example.h` to `config.h` in the same folder and set Wi-Fi credentials and `SERVICE_URL` to the server's LAN address. Keep `config.h` private. Install ArduinoJson 6.21.5 and ESP32 Arduino core 2.0.17.
2. Compile and upload the updater over USB using board `esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi`. This layout provides two 3 MiB OTA application slots. Hold BOOT, tap RST and release BOOT if upload mode is needed.
3. Compile target applications with the same board and partition scheme. Upload the `.ino.bin` application image, not the bootloader, partition table, or merged image. Open the serial monitor at 115200 baud for status. Failed downloads retry; a successful download reboots into the new application.

Before installing the image, the updater saves its rendered configuration as a UTF-8 string in ESP32 Preferences namespace `fwconfig`, key `config`. A target application must explicitly read and interpret this text; arbitrary existing firmware cannot automatically consume it. For example:

```cpp
#include <Preferences.h>
Preferences prefs;
prefs.begin("fwconfig", true);
String config = prefs.getString("config", "");
prefs.end();
// Parse config according to this application's template.
```

The updater is replaced by the downloaded application. Further updates require OTA support in that application; changing partition layouts requires another USB installation. The configuration is stored before the update and can remain on the device if the download fails.

**Security:** the UI, firmware, and configuration use unauthenticated HTTP and are stored unencrypted. Anyone with LAN access can read configuration or change the firmware. Use only on a trusted, isolated network, never expose the service to the internet, and do not use sensitive credentials until authenticated transport and protected storage are implemented.

Firmware names are case-sensitive and unique. Saving an existing name replaces its image and template. Use Delete firmware to remove the selected entry. Existing deployments remain available. The database persists across restarts when the same `--data` path is used. Use a persistent volume when running in Docker. Existing duplicate names are migrated by keeping the newest entry under its original name and renaming older entries. Images and IDs are preserved.

## HTTP API

- `GET /api/firmware` lists firmware IDs, names and templates.
- `POST /api/firmware` accepts JSON with `name`, `template` and a base64-encoded `image`. An existing name replaces its image and template. Set `image` to `null` to retain the existing binary while updating its template.
- `DELETE /api/firmware/<id>` accepts a JSON body containing the selected `revision` from `GET /api/firmware`. A missing or stale revision returns HTTP 409 and requires refreshing the list. Existing deployments are retained.
- `POST /api/deployment` accepts JSON with `firmware_id`, the `revision` returned by `GET /api/firmware`, and a `values` object mapping template variable names to strings. A missing or stale revision returns HTTP 409 without changing the active deployment. Refresh the firmware list before retrying.
- `GET /api/deployment` returns the active deployment ID and configuration, or HTTP 404 when none is active. `GET /api/deployments/<id>/firmware.bin` returns its image.
- `GET /api/deployment/status` returns `id`, `firmware_name` and `firmware_name_source`. All are null when no deployment is active. New deployments save the name with source `confirmed`, so it survives library replacement or deletion. For legacy active deployments, a unique current image match is marked `inferred` and shown as a possible match. Missing or ambiguous matches have null names and sources. Names saved before provenance was recorded are also marked `inferred`. The status identifies the deployment selected on the service and does not confirm installation on a board.

Firmware listings and `GET /api/deployment` include `image_uploaded_at`, a
server-issued Unix timestamp in milliseconds. Each binary upload advances the
persisted timestamp, even if the server clock moves backwards. Metadata-only
updates retain it. Legacy images have timestamp 0 when their upload time is
unknown. Deployment IDs identify immutable snapshots and change when a
configuration is applied or the selected entry receives a binary upload.

Uploading a binary to the selected library entry immediately creates a new
active snapshot with the new image and the exact previously applied rendered
configuration. Editing its template, defaults or description alone leaves the
active deployment unchanged. Uploading another entry leaves it unchanged too.
Deleting and recreating an entry does not reconnect it to an old deployment.
Legacy snapshots are linked to an entry only when their confirmed name and
image match during migration; inferred or unmatched snapshots remain usable
until an entry is explicitly applied.

## Upload a manifest

Run `python service/upload_manifest.py apps/Dashboard/firmware.json --server http://localhost:8081` after building the application. Each JSON manifest contains `name`, `binary`, `config_template` and `preview` paths relative to the manifest. Preview images are PNG files up to 1 MiB. The BusScheduler preview is illustrative because the simulator currently supports only Dashboard. Dashboard reads latitude, longitude, and both stop IDs and platforms from the manager configuration once at startup. Wi-Fi credentials remain in the board setup. BusScheduler reads both stop IDs and optional platforms from manager configuration and uses the board Wi-Fi saved by the updater. Replacing the image of the currently active firmware automatically activates the new image with its previous configuration. Use a unique manifest name to upload without changing the active deployment.

## Frontend

Run `npm install` and `npm run build` in `frontend/` before starting the Python service. The build is served by the service at `/` and `/manage`. For development, run `npm run dev` in `frontend/` with the service running on localhost port 8081. The development server proxies API requests to it.

## Descriptions and settings

Manifests can include a `description` string and `default_values`, an object mapping template variable names to strings. Defaults may omit variables, which start empty. The management page can also edit both fields. The selection page loads the last successfully applied values for each firmware, falling back to defaults for missing values. Reset to defaults changes the form; apply the firmware to save those values as the last used configuration. Editing a firmware entry preserves its last-used values for variables still present in the template. Saved configuration can contain sensitive data and is stored unencrypted in the database.

## Tests

Run `python -m unittest discover -s service/tests -p "test_*.py"` for the service and manifest uploader. Run `npm test --prefix frontend` for the frontend tests. The tests use temporary databases and mocked frontend requests.

For the end-to-end test, run `npm run build --prefix frontend` then `npm run test:e2e --prefix frontend`. Install Playwright Chromium with `npx playwright install chromium` from `frontend/`, or set `PLAYWRIGHT_BROWSER_PATH` to an installed Chromium-compatible browser. The test starts its own loopback service with a temporary database and synthetic firmware.

Firmware manifests and `POST /api/firmware` accept `config_format` as `text` (default) or `json`. JSON templates must be valid JSON and placeholders may appear only in string values. Values are substituted as strings and serialized safely. Existing Dashboard JSON templates are migrated to JSON mode; other legacy templates remain in text mode. Firmware replacement assigns a new revision, preventing an old selection from deploying a different image. Existing API clients that create deployments must include the current revision.

Dashboard stores settings as a staged record and switches the active slot only after writing and verifying it. The updater still writes incoming configuration before OTA completes, so interrupted OTA and recovery must be verified on hardware.
