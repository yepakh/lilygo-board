# Firmware distribution service requirements

## Purpose

Distribute firmware wirelessly to the LILYGO T5-4.7-S3 from a service running on the local Linux server. The service stores multiple firmware builds and lets the user choose which build the board should run.

## Service

- Run in a Docker container on the user's local Linux server and be reachable by the board and the user's phone on the local network.
- Persist uploaded firmware and the active selection outside the container so they survive container replacement and restarts.
- Provide an API for uploading firmware builds from the project workflow, including builds associated with pull requests.
- Store uploaded builds with enough identifying information to distinguish applications and versions.
- Provide an API through which the board can discover the selected build and download its firmware image.
- Provide a phone-friendly web UI that lists available builds and allows the user to select the active build.
- Keep the selected firmware active until the user selects another. Uploading a replacement image for the selected entry activates a new snapshot with the last applied configuration.

## Board configuration

- Provide a setup screen showing the configured Wi-Fi network and a way to enter or change the firmware service address and port.
- Store the Wi-Fi and service settings across resets and firmware changes. Do not display the saved Wi-Fi password.
- Dashboard and the permanent updater share QR-based Wi-Fi setup. BusScheduler uses the saved connection settings.

## Update behavior

1. On a physical reset, connect to the configured Wi-Fi network and check the service for the selected firmware.
2. If the selected build is already installed, start the current application without downloading it again.
3. If a different build is selected, download and validate it, install it, and restart into the new application.
4. If Wi-Fi or the service is unavailable, or the download or installation fails, start the existing application.
5. Preserve a recovery path if a newly installed application fails to start. Validate the exact rollback behavior against the selected bootloader and firmware configuration.

The permanent updater layout has two 3 MiB OTA application slots and a separate updater partition. Compatible applications do not need an updater component; they must meet the board and partition constraints in the [bootloader guide](../bootloader/README.md).

## Application and button support

- Distributed applications can use the BOOT and GPIO21 buttons for their own functions.
- GPIO0 is shared with the display driver on this board. Button handling must account for its use during display updates.
- Physical reset checks the manager. Application deep-sleep wake resumes the selected app without an updater check.

## Open decisions

- Whether to add per-board selections in addition to the current shared selection.
- Build identification, compatibility metadata, integrity validation, and authentication for uploads and downloads.
- The CI system and how it reaches the local server. A hosted CI runner needs an explicitly configured route to the private network.
- How arbitrary applications can confirm healthy startup and support automatic rollback.
- Whether selecting an older build should explicitly allow downgrades.
