# Dashboard simulator

On this PC, run `python simulator/main.py` from the repository root. The first run builds the renderer with MSYS2 GCC at `C:\msys64\ucrt64\bin` and the LilyGo library at `C:\Users\yegor\Documents\ChatGPT\LiLy Go Board\.tools\LilyGo-EPD47\src`. Override these paths using `LILYGO_GCC` and `LILYGO_EPD`. Python 3 with Tk is required. Delete `simulator/dashboard.dll` to rebuild after firmware changes, or run `python simulator/build.py`.

GPIO21 switches stops; hold it for two seconds to edit sample data. BOOT refreshes. RESET returns to stop 1. Offline shows the firmware's Wi-Fi-offline screen. Sample data is editable as JSON and saved in `simulator/sample.json`. The display remains unchanged between actions to model deep sleep.

The simulator compiles the Dashboard's `render` and `fitLabel` functions, `display.h`, and the LilyGo FiraSans font and font renderer. Its desktop controller approximates the application logic; it does not run the complete firmware, real Wi-Fi, web setup, live network requests, hardware timing, or e-paper ghosting. The settings editor is simulator-specific. Battery is a fixed sample value, not a consumption estimate. Sample departure offsets are recalculated on each refresh.
