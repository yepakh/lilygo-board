#include <cassert>
#include "../daily_wake.h"
#include <LilyGoWeatherFlow.h>

static void allocationFailures(bool cached) {
  const int64_t target = dailyRefreshTarget(weatherCivilDays(2026, 12, 21), 7 * 60);
  const int64_t lastDay = weatherCivilDays(2026, 12, 20);
  int64_t now = target - 3600;
  int selected = 1, shown = cached ? 0 : 1;
  bool retried = false;
  DailyWakeKind kind = WakeNone;
  auto sleep = [&](bool retry) {
    uint64_t seconds = 0;
    bool slept = false;
    weatherEnterSleep(1ULL | (1ULL << 21), uint64_t(target - now), retry, true,
      [](uint64_t pins) { return pins == (1ULL | (1ULL << 21)); },
      [&](uint64_t delay) { seconds = delay; return true; },
      [&](const WeatherWakeRegistration& registration) {
        kind = dailySleepWakeKind(registration.timer, retry, cached, registration.retry, true);
      }, [&]() { slept = true; }, []() { assert(false); });
    assert(slept);
    return seconds;
  };
  assert(dailyRetryAllocation(retried, selected, shown));
  assert(sleep(true) == 30);
  now += 30;
  assert(dailyWakePlan(true, kind, now, target, lastDay)
         == (cached ? DailyWakePlan::CachedRedraw : DailyWakePlan::Refresh));
  assert(!dailyRetryAllocation(retried, selected, shown));
  assert(selected == shown);
  assert(sleep(false) == uint64_t(target - now));
  // Released buttons and a healthy timer must not produce another short wake.
  for (int i = 0; i < 100; ++i) {
    now += 30;
    if (now >= target) break;
    assert(dailyWakePlan(true, kind, now, target, lastDay) == DailyWakePlan::Sleep);
    assert(sleep(false) == uint64_t(target - now));
  }
  assert(dailyWakePlan(true, kind, target, target, lastDay) == DailyWakePlan::Scheduled);
  assert(dailyWakePlan(false, kind, now, target, lastDay) == DailyWakePlan::Refresh);
}

int main() {
  allocationFailures(false);
  allocationFailures(true);
  int64_t target = dailyRefreshTarget(weatherCivilDays(2026, 12, 21), 7 * 60);
  int64_t lastDay = weatherCivilDays(2026, 12, 20);
  // A failed cached draw or allocation retries without fetching.
  DailyWakeKind retry = dailySleepWakeKind(true, true, true, false, true);
  assert(retry == WakeCachedRedraw);
  assert(dailyWakePlan(true, retry, target - 60, target, lastDay) == DailyWakePlan::CachedRedraw);
  assert(dailySleepWakeKind(true, true, true, true, true) == WakeCachedRedraw);
  // A scheduled refresh due during the retry takes precedence.
  assert(dailyWakePlan(true, retry, target, target, lastDay) == DailyWakePlan::Scheduled);
  assert(dailyWakePlan(true, retry, target, target, weatherLocalDay(target)) == DailyWakePlan::CachedRedraw);
  assert(dailyWakePlan(false, retry, target, target, lastDay) == DailyWakePlan::Refresh);
  assert(dailySleepWakeKind(true, true, false, false, true) == WakeRefresh);
  assert(dailySleepWakeKind(true, false, true, true, true) == WakeRelease);
  assert(dailyWakePlan(true, WakeRelease, target - 60, target, lastDay) == DailyWakePlan::Sleep);
}
