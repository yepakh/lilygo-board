#pragma once
#include <stddef.h>
#include <stdint.h>

enum class DailyRefreshStep { TransitStart, TransitEnd, WeatherStart, WeatherEnd };
struct DailyRefreshResult { bool transit, weather; };

// Conservative admission limits for two TLS clients and the transit task.
// Actual TLS allocations can still fail, so each source retains its own result.
inline bool dailyParallelMemoryAvailable(size_t internal, size_t largest, size_t psram) {
  return internal >= 120 * 1024 && largest >= 48 * 1024 && psram >= 48 * 1024;
}

// The runner either executes both jobs and joins them, or starts neither.
// Reports are delivered by the caller in time order after the join.
template<class Clock, class Transit, class Weather, class Runner, class Report>
DailyRefreshResult dailyRefreshSources(Clock now, Transit transit, Weather weather,
                                       Runner run, Report report) {
  struct Trace { uint32_t start, end; bool ok; } t{}, w{};
  uint32_t origin = now();
  auto fetchTransit = [&]() { t.start = now(); t.ok = transit(); t.end = now(); };
  auto fetchWeather = [&]() { w.start = now(); w.ok = weather(); w.end = now(); };
  bool parallel = run(fetchTransit, fetchWeather);
  if (!parallel) {
    fetchTransit();
    fetchWeather();
    // The transit end is the sequential weather dispatch boundary.
    w.start = t.end;
  } else {
    // Both requests share the dispatch boundary, including task scheduling.
    t.start = w.start = origin;
  }
  struct Mark { DailyRefreshStep step; uint32_t time; bool ok; };
  Mark marks[] = {
    {DailyRefreshStep::TransitStart, t.start, false}, {DailyRefreshStep::TransitEnd, t.end, t.ok},
    {DailyRefreshStep::WeatherStart, w.start, false}, {DailyRefreshStep::WeatherEnd, w.end, w.ok}
  };
  // Unsigned offsets also order marks correctly across millis() rollover.
  for (size_t i = 1; i < 4; ++i) {
    Mark mark = marks[i];
    size_t j = i;
    while (j && uint32_t(marks[j - 1].time - origin) > uint32_t(mark.time - origin)) {
      marks[j] = marks[j - 1]; --j;
    }
    marks[j] = mark;
  }
  for (const auto& mark : marks) report(mark.step, mark.ok, mark.time, parallel);
  return {t.ok, w.ok};
}

// Keep a matching saved snapshot when its source fails. Successful empty
// snapshots are still saved and displayed as fresh.
template<class Snapshot, class Save>
bool dailyUseSnapshot(bool saved, bool updated, Snapshot& current, const Snapshot& fresh, Save save) {
  if (!updated) return saved;
  save(fresh);
  current = fresh;
  return true;
}
