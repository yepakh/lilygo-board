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
  // A retry after switching must fetch the selected screen again.
  if (kind == WakeCachedRedraw) return DailyWakePlan::Refresh;
  if (kind == WakeRelease || (kind == WakeScheduled && weatherClockValid(now) && target > now))
    return DailyWakePlan::Sleep;
  return DailyWakePlan::Refresh;
}

// After one short retry, keep the selected screen for the next user action
// or scheduled wake. The panel retains its last image until memory is available.
inline bool dailyRetryAllocation(bool& retried) {
  if (!retried) {
    retried = true;
    return true;
  }
  return false;
}
