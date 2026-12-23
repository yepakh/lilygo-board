#pragma once

enum class DailyRefreshStep { TransitStart, TransitEnd, WeatherStart, WeatherEnd };
struct DailyRefreshResult { bool transit, weather; };

// Fetch both sources independently, even if the first request fails.
template<class Transit, class Weather, class Report>
DailyRefreshResult dailyRefreshSources(Transit transit, Weather weather, Report report) {
  report(DailyRefreshStep::TransitStart, false);
  bool t = transit();
  report(DailyRefreshStep::TransitEnd, t);
  report(DailyRefreshStep::WeatherStart, false);
  bool w = weather();
  report(DailyRefreshStep::WeatherEnd, w);
  return {t, w};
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
