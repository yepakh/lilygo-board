#pragma once
#include <LilyGoWeatherModel.h>
#include "daily_phrases.h"

struct DailySchedule {
  bool clockValid;
  int64_t target;
  int64_t seconds;
};

// Choose the first occurrence of a repeated local time. If the requested
// minute is skipped in spring, use the first available local minute.
inline int64_t dailyRefreshTarget(int64_t day, int minute) {
  if (minute < 0 || minute >= 1440) return 0;
  for (int m = minute; m < 1440 && m <= minute + 120; ++m) {
    int64_t wall = day * daySeconds + m * 60;
    int64_t first = wall - 7200, second = wall - 3600;
    if (weatherBerlinOffset(first) == 7200) return first;
    if (weatherBerlinOffset(second) == 3600) return second;
  }
  return 0;
}

inline DailySchedule dailySchedule(int64_t now, int minute, int64_t lastDay) {
  if (!weatherClockValid(now) || minute < 0 || minute >= 1440)
    return {false, 0, weatherClockRetrySeconds};
  int64_t day = weatherLocalDay(now);
  int64_t target = dailyRefreshTarget(day, minute);
  if (!target || target <= now || day == lastDay) target = dailyRefreshTarget(day + 1, minute);
  if (!target) return {false, 0, weatherClockRetrySeconds};
  return {true, target, target - now};
}

inline bool dailyScheduledWake(int64_t now, int64_t target, int64_t lastDay) {
  return weatherClockValid(now) && weatherClockValid(target) && now >= target
      && weatherLocalDay(target) != lastDay;
}

inline size_t dailyPhraseIndex(int64_t now) {
  if (!weatherClockValid(now)) return 0;
  int64_t day = weatherLocalDay(now);
  int64_t index = day % int64_t(dailyPhraseCount);
  return size_t(index < 0 ? index + dailyPhraseCount : index);
}
