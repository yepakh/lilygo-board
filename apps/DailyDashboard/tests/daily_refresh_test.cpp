#include <cassert>
#include <utility>
#include <vector>
#include "../daily_refresh.h"

int main() {
  for (int mask = 0; mask < 4; ++mask) {
    int now = 0, calls = 0;
    std::vector<std::pair<DailyRefreshStep, int>> events;
    auto result = dailyRefreshSources(
      [&]() { ++calls; now += 100; return bool(mask & 1); },
      [&]() { ++calls; now += 250; return bool(mask & 2); },
      [&](DailyRefreshStep step, bool) { events.emplace_back(step, now); });
    assert(calls == 2 && result.transit == bool(mask & 1) && result.weather == bool(mask & 2));
    assert(events.size() == 4 && events[0].first == DailyRefreshStep::TransitStart
           && events[1].first == DailyRefreshStep::TransitEnd
           && events[2].first == DailyRefreshStep::WeatherStart
           && events[3].first == DailyRefreshStep::WeatherEnd);
    assert(events[1].second - events[0].second == 100);
    assert(events[3].second - events[2].second == 250);
    int transit = 7, weather = 8, freshTransit = 0, freshWeather = 9, saves = 0;
    auto save = [&](int) { ++saves; };
    assert(dailyUseSnapshot(true, result.transit, transit, freshTransit, save));
    assert(dailyUseSnapshot(true, result.weather, weather, freshWeather, save));
    assert(transit == (result.transit ? 0 : 7));
    assert(weather == (result.weather ? 9 : 8));
    assert(saves == int(result.transit) + int(result.weather));
    assert(!dailyUseSnapshot(false, false, transit, freshTransit, save));
  }
}
