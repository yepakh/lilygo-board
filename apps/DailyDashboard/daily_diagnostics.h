#pragma once
#include <DiagnosticsQueue.h>
#include "daily_clock.h"

// Daily 1.3 stores the clock source on clock_end so the native timing pair
// and all four fetch markers fit in the existing NVS queue.
inline DiagnosticCode dailyClockCode(DailyClockSource source) {
  switch (source) {
    case DailyClockSource::Manager: return DiagnosticCode::Invalid;
    case DailyClockSource::Rtc: return DiagnosticCode::Storage;
    default: return DiagnosticCode::Timeout;
  }
}

// Capture the real boundaries in RAM and append the source trace at sleep.
// This also leaves it near the tail for older updaters using FIFO eviction.
struct DailyDetailBuffer {
  struct Entry { DiagnosticDetail detail; DiagnosticOutcome outcome; uint32_t elapsed, wall; };
  Entry entries[4]{};
  size_t count = 0;
  void add(DiagnosticDetail detail, DiagnosticOutcome outcome, uint32_t elapsed, uint32_t wall) {
    if (count < sizeof entries / sizeof entries[0]) entries[count++] = {detail, outcome, elapsed, wall};
  }
  template<class Append> void flush(Append append) {
    for (size_t i = 0; i < count; ++i) {
      const auto& e = entries[i];
      append(e.detail, e.outcome, e.elapsed, e.wall);
    }
    count = 0;
  }
};
