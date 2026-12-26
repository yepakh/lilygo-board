#pragma once
#include "daily_schedule.h"

// Keep the original values across deep sleep for existing wake registrations.
enum DailyWakeKind {
  WakeNone = 0, WakeScheduled = 1, WakeRecovery = 2, WakeRelease = 3,
  WakeRefresh = 4, WakeCachedRedraw = 5
};
enum class DailyWakePlan { Sleep, CachedRedraw, Refresh, Scheduled };

inline DailyWakeKind dailySleepWakeKind(bool timer, bool retryDisplay, bool cachedOnly,
                                        bool retryRegistration, bool clockValid) {
  if (!timer) return WakeNone;
  if (retryDisplay) return cachedOnly ? WakeCachedRedraw : WakeRefresh;
  if (retryRegistration) return WakeRelease;
  return clockValid ? WakeScheduled : WakeRecovery;
}

inline DailyWakePlan dailyWakePlan(bool timer, int kind, int64_t now, int64_t target, int64_t lastDay) {
  if (!timer) return DailyWakePlan::Refresh;
  if ((kind == WakeScheduled || kind == WakeRelease || kind == WakeRefresh || kind == WakeCachedRedraw)
      && dailyScheduledWake(now, target, lastDay)) return DailyWakePlan::Scheduled;
  if (kind == WakeCachedRedraw) return DailyWakePlan::CachedRedraw;
  if (kind == WakeRelease || (kind == WakeScheduled && weatherClockValid(now) && target > now))
    return DailyWakePlan::Sleep;
  return DailyWakePlan::Refresh;
}
