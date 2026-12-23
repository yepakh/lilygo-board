#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>
#include "../daily_refresh.h"

// Host equivalent of the board's start-or-fall-back runner.
struct ThreadRunner {
  bool available;
  template<class Transit, class Weather>
  bool operator()(Transit& transit, Weather& weather) {
    if (!available) return false;
    std::thread worker(transit);
    weather();
    worker.join();
    return true;
  }
};

int main() {
  assert(!dailyParallelMemoryAvailable(119 * 1024, 48 * 1024, 64 * 1024));
  assert(!dailyParallelMemoryAvailable(120 * 1024, 47 * 1024, 64 * 1024));
  assert(!dailyParallelMemoryAvailable(120 * 1024, 48 * 1024, 47 * 1024));
  assert(dailyParallelMemoryAvailable(120 * 1024, 48 * 1024, 48 * 1024));
  {
    uint32_t clock = UINT32_MAX - 2;
    std::vector<uint32_t> times;
    auto result = dailyRefreshSources([&]() { return clock++; }, []() { return false; },
      []() { return true; }, ThreadRunner{false},
      [&](DailyRefreshStep, bool, uint32_t time, bool parallel) { assert(!parallel); times.push_back(time); });
    assert(!result.transit && result.weather);
    assert(times.size() == 4 && times[0] == UINT32_MAX - 1 && times[1] == UINT32_MAX
           && times[2] == UINT32_MAX && times[3] == 1);
  }
  for (int mask = 0; mask < 4; ++mask) {
    for (bool parallel : {false, true}) {
      std::atomic<uint32_t> clock(0);
      std::atomic<int> calls(0);
      std::mutex mutex;
      std::condition_variable changed;
      auto fetch = [&](int bit) {
        std::unique_lock<std::mutex> lock(mutex);
        ++calls;
        changed.notify_all();
        if (parallel) {
          // Both requests must enter before either can finish.
          assert(changed.wait_for(lock, std::chrono::seconds(3), [&]() { return calls == 2; }));
        }
        return bool(mask & bit);
      };
      std::vector<std::pair<DailyRefreshStep, uint32_t>> events;
      auto result = dailyRefreshSources(
        [&]() { return clock.fetch_add(1); },
        [&]() { return fetch(1); }, [&]() { return fetch(2); }, ThreadRunner{parallel},
        [&](DailyRefreshStep step, bool, uint32_t elapsed, bool ranParallel) {
          assert(ranParallel == parallel); events.emplace_back(step, elapsed);
        });
      assert(calls == 2 && result.transit == bool(mask & 1) && result.weather == bool(mask & 2));
      assert(events.size() == 4);
      for (size_t i = 1; i < events.size(); ++i) assert(events[i - 1].second <= events[i].second);
      assert(events[0].first == DailyRefreshStep::TransitStart ||
             events[0].first == DailyRefreshStep::WeatherStart);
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
}
