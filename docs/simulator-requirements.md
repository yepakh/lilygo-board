# Board simulator requirements

## Purpose

Support faster application and UI development for the LILYGO T5-4.7-S3 on the user's Windows PC. The first application to run is the existing Dashboard.

## Display and interaction

- Show a 960 × 540 e-paper display with 16 grayscale levels.
- Reuse the application's existing C++ rendering code and fonts so the preview reflects the firmware's layout.
- Provide controls for BOOT (GPIO0), GPIO21 and RST, including press and hold where the application uses it.
- Reflect application state changes after button presses, refreshes, resets and simulated sleep and wake.
- Preserve the displayed image during simulated deep sleep.

## Application behavior

- Run the existing Dashboard's application behavior with a desktop implementation of the board interfaces it needs.
- Support the dashboard's two stops, configuration, current time, weather and departure data. Provide controllable sample data and offline behavior for repeatable UI development.
- Where practical, support live network data and the existing setup flow. Identify any unsupported hardware or service behavior clearly.
- Keep simulator-specific code separate from hardware-specific code and make it practical to add other applications.
- Provide clear startup instructions and report errors when the simulator cannot build or start.

## Battery usage

- Estimate battery consumption if the application and simulated hardware behavior provide enough information.
- Let the user set battery capacity and initial charge, and show estimated charge consumed and remaining battery level over simulated time.
- Account for time spent in relevant states such as active processing, Wi-Fi, display refresh and deep sleep using configurable current assumptions.
- Show the assumptions and label the results as estimates. Calibrate them against physical measurements when available. A software simulator cannot directly measure the board's real current draw.
- Let the user reset the estimate and adjust assumptions without changing firmware code.

## Acceptance criteria

- The existing Dashboard builds and runs in the simulator, renders its UI and responds to the simulated buttons.
- A user can exercise both stops and offline behavior without a physical board.
- Battery estimates show their assumptions and change when simulated activity or elapsed time changes.

## Open decisions

- Which board interfaces and application paths can be simulated accurately in the first version, including Wi-Fi setup and live requests.
- The source of initial current estimates, battery voltage and capacity assumptions, and how to calibrate them against the real board.
- Whether elapsed time should run in real time, be accelerated, or support both.
- How to handle the e-paper panel's refresh duration and visual artifacts.
