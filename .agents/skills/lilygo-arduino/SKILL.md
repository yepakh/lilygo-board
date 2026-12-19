---
name: lilygo-arduino
description: Use for LilyGo Arduino C++ sketches in apps/ and native simulator rendering, including Dashboard, power management and OTA.
---

# Arduino C++

- Keep pin access, networking, Preferences, display I/O and sleep transitions
  at the edges. Extract parsing, scheduling and layout decisions into ordinary
  C++ functions that host tests can call without an ESP32.
- Use typed constants with units, explicit ownership and scoped cleanup. Bound
  buffers and check lengths, allocations, parse results and I/O return values.
  Avoid repeated heap allocation in hot paths. Keep large frame buffers off the stack.
- Bound waits and retries per attempt. Use unsigned elapsed time
  (`millis() - start >= timeoutMs`) for rollover safety. Keep input responsive
  during refresh and shutdown. Defer blocking work out of interrupt handlers.
- Preserve board, PSRAM and partition settings across updater and target builds.
  Check failure paths before reboot or deep sleep. Account for the updater writing
  Preferences (`fwconfig` / `config`) before OTA can fail.
- Keep the dashboard renderer shared with the simulator. Rebuild the native
  renderer after changing shared code so tests do not use a stale DLL.

## Tests and builds

- Unit test scheduling, timer rollover, parsing and station selection in a host
  C++ executable. Inject clock values and hardware responses.
- For rendering changes, run `python simulator/build.py` from the repository root
  when available. Exercise the real renderer with typical and empty departures
  and check clipping at display boundaries.
- With the root Makefile, run `make Dashboard`, `make DashboardPreview`,
  `make BusScheduler` or `make FirmwareUpdater` for affected sketches. Build all
  consumers of shared code. Otherwise use the checkout's README and sketch profile.
- On authorized hardware, verify affected physical behavior such as e-paper
  refresh, button wake, sleep current or recovery after interrupted OTA.
  Record board, setup, expected and observed results.

## References

[C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines) ·
[Arduino timing](https://docs.arduino.cc/built-in-examples/digital/BlinkWithoutDelay/)
