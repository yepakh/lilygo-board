#pragma once
#include <DiagnosticsQueue.h>
#include "daily_clock.h"

inline DiagnosticDetail dailyClockDetail(DailyClockSource source) {
  if (source == DailyClockSource::Manager) return DiagnosticDetail::ClockManagerEnd;
  if (source == DailyClockSource::Rtc) return DiagnosticDetail::ClockRtc;
  return DiagnosticDetail::ClockNtpEnd;
}

// The first source marker carries the clock source and fetch mode. Three
// markers survive the legacy updater's FIFO eviction, like daily-1.2.
inline DiagnosticDetail dailySourceStartDetail(DailyClockSource source, bool parallel) {
  if (parallel) {
    if (source == DailyClockSource::Manager) return DiagnosticDetail::ParallelManagerStart;
    if (source == DailyClockSource::Rtc) return DiagnosticDetail::ParallelRtcStart;
    return DiagnosticDetail::ParallelNtpStart;
  }
  if (source == DailyClockSource::Manager) return DiagnosticDetail::SerialManagerStart;
  if (source == DailyClockSource::Rtc) return DiagnosticDetail::SerialRtcStart;
  return DiagnosticDetail::SerialNtpStart;
}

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
