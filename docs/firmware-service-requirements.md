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
- Keep the selected build available until the user selects another build.

## Board configuration

- Provide a setup screen showing the configured Wi-Fi network and a way to enter or change the firmware service address and port.
- Store the Wi-Fi and service settings across resets and firmware changes. Do not display the saved Wi-Fi password.
- The current dashboard already has a Wi-Fi setup page. How this setup is shared across applications remains to be designed.

## Update behavior

1. On a physical reset, connect to the configured Wi-Fi network and check the service for the selected firmware.
2. If the selected build is already installed, start the current application without downloading it again.
3. If a different build is selected, download and validate it, install it, and restart into the new application.
4. If Wi-Fi or the service is unavailable, or the download or installation fails, start the existing application.
5. Preserve a recovery path if a newly installed application fails to start. Validate the exact rollback behavior against the selected bootloader and firmware configuration.

The current partition scheme has two 3 MiB application slots. Firmware images must fit the applicable slot. A shared update component in each compatible application is one possible implementation and needs to be included by every application that should remain wirelessly updatable.

## Application and button support

- Distributed applications can use the BOOT and GPIO21 buttons for their own functions.
- GPIO0 is shared with the display driver on this board. Button handling must account for its use during display updates.
- Distinguish a physical reset from a deep-sleep wake when deciding whether to check for updates. Skipping checks on deep-sleep wake is a proposed battery-saving behavior.

## Open decisions

- How the board enters configuration and how service address changes are made on its e-paper display.
- Whether firmware selection is global or per board when more than one board exists.
- Build identification, compatibility metadata, integrity validation, and authentication for uploads and downloads.
- The CI system and how it reaches the local server. A hosted CI runner needs an explicitly configured route to the private network.
- How applications share setup, update checks, saved settings, and rollback confirmation.
- Whether selecting an older build should explicitly allow downgrades.
