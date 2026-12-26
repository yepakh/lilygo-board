#include <cassert>
#include "../daily_wake.h"

int main() {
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
