#pragma once
#include <DiagnosticsQueue.h>

// Capture the real boundaries in RAM and append the source trace at sleep.
// This also leaves it near the tail for older updaters using FIFO eviction.
struct DailyDetailBuffer {
  struct Entry { DiagnosticDetail detail; DiagnosticOutcome outcome; uint32_t elapsed, wall; };
  Entry entries[3]{};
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
