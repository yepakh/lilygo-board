# Firmware delivery

## Base firmware releases

Upload the `FirmwareUpdater.ino.bin` application image through `/manage` with a unique version label. Uploading does not select it. On `/`, apply or clear the base firmware selection independently of the application deployment. Applying again creates a new selection, allowing a rejected trial to be retried. Older releases can be selected for downgrade. The board shows its running version on the QR setup screen.

See [installation and recovery](../bootloader/README.md) for the required one-time USB migration and physical verification checklist.

The base API provides `GET /api/base/releases`, `POST /api/base/releases` with `version` and base64 `image`, and `GET /api/base/releases/<version>/firmware.bin`. A version is immutable. An identical upload succeeds, and conflicting content returns HTTP 409. Labels contain 1–47 ASCII letters, digits, dots, underscores, plus or minus signs and begin with a letter or digit.

`GET /api/base/status` returns the selection or null. `GET /api/base/selection` returns its ID, version, size, SHA-256, compatibility and chip, or HTTP 404 when cleared. `POST /api/base/selection` accepts `version` and creates a new selection even when reapplied. `DELETE /api/base/selection` clears it. These endpoints do not change application deployments.

The manager stores firmware binaries, previews, descriptions and configuration templates. Its selection page is for choosing and applying firmware; `/manage` is for adding, editing and deleting entries. The API can also be used by scripts or agents.

`GET /api/time` returns `{"unix_seconds": <UTC Unix seconds>}` from the
manager host clock, with `Cache-Control: no-store`. It does not use the
database. Keep the host clock synchronized. The service uses unauthenticated
HTTP on the trusted LAN, so devices must trust that network and manager.

## Run locally

Install Node.js 22 and Python 3.8 or newer. Build the frontend once, then start the service from the repository root:

```powershell
npm ci --prefix frontend
npm run build --prefix frontend
python service/server.py --data firmware-data.sqlite3 --host 127.0.0.1 --port 8081
```

Open `http://localhost:8081` for the selection page and `http://localhost:8081/manage` for management. Python 3.8 or newer is required. Binding to `127.0.0.1` is local to this computer; a phone or board needs a reachable LAN address and an appropriate host binding.

## Board diagnostics

Open `/diagnostics` to select a board, filter its timeline, inspect retained
timing samples and clear that board's history. Last received time is server
receipt time and does not indicate that a board is online. Durations use
events from the same boot session. Missing pairs remain unknown. Startup is
the elapsed time at a successful `app_ready` event. Trial duration is available
when trial start and confirmation share a session. A rollback after a reboot
has no comparable elapsed-time origin.

Transit and weather durations use separate start and end events from the same
session and application. Clock source events distinguish manager, RTC and NTP
success, and NTP failure. An RTC or NTP result indicates the manager could not
provide time. Older events remain valid and missing pairs have no duration.
Daily 1.2 stores these as Stage events with reserved outcome and code pairs.
Daily 1.3 uses three Stage events for source timing and the clock source.
The manager decodes them only for the `other` app with those versions.
This keeps the NVS record format and enum values compatible with older updaters.
The marker pairs are defined in `DiagnosticsQueue.h` and `diagnostics.py`.
In 1.2 the clock result marks transit start and transit completion marks weather
start. In 1.3 the first marker encodes clock source and fetch mode. Parallel
durations start at shared dispatch, including task scheduling. Sequential
weather timing starts at transit completion. The other markers record each
source's completion. An unavailable clock is recorded separately.
Native clock and display start/end pairs can be evicted by the legacy FIFO
updater. The three source markers are appended last to preserve source timing
through the supported updater and next boot.
The timestamps are appended together before sleep to preserve the trace
through a failed upload and the next boot.

The board posts up to 8 events to `POST /api/diagnostics/events`. The body has
`board` and `events`. Each event has `session`, `seq`, `app`, `type`,
`elapsed_ms`, `outcome`, `code`, `base_version`, `app_version`, `wall_time`,
`lost`, `reset` and `wake`. Allowed values are defined in
`service/diagnostics.py`. Wall time is optional Unix seconds. Receipt time is
server Unix milliseconds. Boards send events in sequence order and retry
unchanged batches. An accepted response acknowledges every event in the batch.
No configuration values, URLs or credentials are diagnostic fields.

`GET /api/diagnostics/boards` lists boards with retained events.
`GET /api/diagnostics/boards/<board>` returns events, summary and receipt range.
Optional `type`, `app`, `before` and `limit` parameters filter and paginate the
timeline. `DELETE /api/diagnostics/boards/<board>` clears that board's events.
The newest 10,000 events per board are retained. The trusted LAN restriction
applies to these endpoints as well.

To opt in a new app, include `LilyGoDiagnostics.h`, call
`diagnosticBegin(DiagnosticApp::Other, nullptr, "1.0")` at startup, and use
`diagnosticRecord` with the enums in `DiagnosticsQueue.h`. Call
`diagnosticFlush` with the manager address while Wi-Fi is connected. The send
task never delays startup or sleep waiting for the manager. Existing apps
can continue to run without the header. Update the app version when releasing
new firmware. See [the storage decision](../docs/adr/0002-board-diagnostic-storage.md).
Weather Dashboard uses `other` with the `weather-1.0` app version label.

Run `make test-diagnostics`, `python -m unittest discover -s service/tests`
and `npm test --prefix frontend`. Build the frontend and the three affected
sketches before release. Physical checks still require an authorized board.
Disconnect Wi-Fi during startup, reconnect and verify the early events arrive
once. Exercise reset and deep sleep, interrupt an OTA download and trial,
and compare displayed timings with observed startup and refresh. Check NVS
space and long-run wear on the target board. Do not flash or deploy without
authorization.

The SQLite database contains firmware and configuration values, potentially including secrets. Keep it private and back it up securely. The service uses unauthenticated HTTP: anyone on its network can read configuration or change firmware. Keep it on a trusted LAN; do not expose it to the internet.

## Run with Docker Compose

From the repository root, build and start the manager:

```sh
docker compose up --build -d
docker compose ps
docker compose logs --tail 30
```

The default is `http://127.0.0.1:8081`, reachable only on the Docker host. Data is stored in the `firmware-data` named volume so it survives container replacement. Do not remove the volume if you need the saved firmware and configuration.

To let a phone and board on the trusted LAN connect, create a local `.env` file next to `compose.yaml` with the Docker host's LAN address and desired port. Replace the placeholder with your own address; never commit this file:

```text
LILYGO_BIND_IP=YOUR_DOCKER_HOST_LAN_IP
LILYGO_PORT=8081
```

Run `docker compose up -d` again after changing the file. The `.env` file is Git-ignored and excluded from the Docker build context. Bind only to a trusted LAN interface and do not forward the port to the internet. When using a remote Docker context, the bind address belongs to the remote host, while Compose reads `.env` from the local project directory. Verify the resulting service from that network.

## Install and switch firmware

1. Install the permanent updater once using the [bootloader guide](../bootloader/README.md), then configure the board's Wi-Fi and the manager address with its QR setup screen.
2. Add a compatible ESP32-S3 application image and its template on `/manage`, or upload a manifest as described below. Images are limited to 3 MiB; templates and rendered configuration are each limited to 2048 UTF-8 bytes.
3. On the selection page, choose the app, enter its configuration and select **Apply firmware**. Each `{{variable}}` in a template produces an input. An empty template is supported.
4. Press and release RST on the board. The updater checks the manager, installs a changed deployment if needed, and starts the application. An unchanged deployment starts without another download. Application deep-sleep wakes resume the app rather than checking the manager.

There is one shared selection for every board using the service. Applying changes the selection; it does not itself restart a board. The status identifies what is selected on the service, not what a board has installed. If Wi-Fi, the service or the download fails, the updater starts the previous app when possible. A compatible independently built app does not need updater code, but must follow the board and partition constraints in the bootloader guide.

Uploading a replacement binary for the selected firmware automatically creates a new active deployment using the previously applied configuration. It is installed on the next board reset. Metadata-only edits do not create an active deployment. Historical deployment snapshots remain available to in-progress downloads.

## Application configuration

The updater delivers rendered UTF-8 configuration in ESP32 Preferences namespace `fwconfig`, key `config`. Apps must explicitly read and interpret it. Dashboard consumes its weather and stop fields; BusScheduler consumes its two stop IDs and optional platforms. Neither app needs Wi-Fi credentials in its manager template: those are saved by board setup. Apps retain their last valid settings if an incoming configuration is invalid.

```cpp
#include <Preferences.h>
Preferences prefs;
prefs.begin("fwconfig", true);
String config = prefs.getString("config", "");
prefs.end();
// Parse config according to this application's template.
```

Firmware names are case-sensitive and unique. Saving an existing name replaces its image and template; use Delete firmware to remove an entry. The database persists across service restarts when the same `--data` path or persistent volume is used.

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

After building, run `python service/upload_manifest.py apps/Dashboard/firmware.json --server http://localhost:8081` for Dashboard, or use `apps/BusScheduler/firmware.json` or `apps/WeatherDashboard/firmware.json`. Replace the server address when uploading to another machine. Each JSON manifest contains `name`, `binary`, `config_template` and `preview` paths relative to the manifest. Preview images are PNG files up to 1 MiB. The simulator supports Dashboard and Weather Dashboard. Dashboard reads latitude, longitude, and both stop IDs and platforms from the manager configuration at startup. Weather Dashboard reads the location label and coordinates. Wi-Fi credentials remain in the board setup. BusScheduler reads both stop IDs and optional platforms from manager configuration and uses the board Wi-Fi saved by the updater. Replacing the image of the currently active firmware automatically activates the new image with its previous configuration. Use a unique manifest name to upload without changing the active deployment.

## Frontend

Run `npm install` and `npm run build` in `frontend/` before starting the Python service. The build is served by the service at `/` and `/manage`. For development, run `npm run dev` in `frontend/` with the service running on localhost port 8081. The development server proxies API requests to it.

## Descriptions and settings

Manifests can include a `description` string and `default_values`, an object mapping template variable names to strings. Defaults may omit variables, which start empty. The management page can also edit both fields. The selection page loads the last successfully applied values for each firmware, falling back to defaults for missing values. Reset to defaults changes the form; apply the firmware to save those values as the last used configuration. Editing a firmware entry preserves its last-used values for variables still present in the template. Saved configuration can contain sensitive data and is stored unencrypted in the database.

## Tests

Run `python -m unittest discover -s service/tests -p "test_*.py"` for the service and manifest uploader. Run `npm test --prefix frontend` for the frontend tests. The tests use temporary databases and mocked frontend requests.

For the end-to-end test, run `npm run build --prefix frontend` then `npm run test:e2e --prefix frontend`. Install Playwright Chromium with `npx playwright install chromium` from `frontend/`, or set `PLAYWRIGHT_BROWSER_PATH` to an installed Chromium-compatible browser. The test starts its own loopback service with a temporary database and synthetic firmware.

Firmware manifests and `POST /api/firmware` accept `config_format` as `text` (default) or `json`. JSON templates must be valid JSON and placeholders may appear only in string values. Values are substituted as strings and serialized safely. Existing Dashboard JSON templates are migrated to JSON mode; other legacy templates remain in text mode. Firmware replacement assigns a new revision, preventing an old selection from deploying a different image. Existing API clients that create deployments must include the current revision.

Dashboard and BusScheduler validate incoming settings before switching their stored active settings. The updater journals configuration and boot selection around installation; recovery from power interruption has not been verified on physical hardware.

## Troubleshooting

- **The phone cannot reach the manager:** use the computer or server's LAN address and correct port, and ensure the service is bound to an address reachable on that network. `localhost` on a phone refers to the phone itself.
- **The board shows setup QR codes:** join `LilyGo-Setup` using the first code, then open the page with the second. Enter the manager's full HTTP address and port; Wi-Fi must be 2.4 GHz. After saving, the e-paper image can take time to change.
- **The board starts the previous app:** check Wi-Fi, the manager address, the active selection and the 3 MiB image limit. The updater may fall back when a check or installation fails. The selection status alone cannot confirm the installed app.
- **Reset takes several seconds:** the updater connects and checks the manager before starting the selected app. When the manager is unavailable, the fallback can take longer.
- **Departure data is missing:** check the configured stop IDs and platform values, Wi-Fi access and the transit service. For BusScheduler, leave a platform empty to match any platform.
- **An app cannot recover after migration:** see [operation and recovery](../bootloader/README.md#operation-and-recovery). Do not erase flash if saved settings are needed.
