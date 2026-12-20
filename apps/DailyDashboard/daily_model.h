#pragma once
#include <LilyGoBusPolicy.h>
#include <LilyGoWeatherModel.h>

constexpr int dailyDepartureCount = 6;
struct DailySettings {
  char stopId[21], platform[33], line[13];
  WeatherLocation location;
  int refreshMinute;
};
inline DailySettings defaultDailySettings() {
  DailySettings result{};
  strcpy(result.stopId, "33000736");
  strcpy(result.platform, "1");
  strcpy(result.line, "66");
  result.location = defaultWeatherLocation();
  result.refreshMinute = 7 * 60;
  return result;
}
struct DailyDeparture { int64_t scheduled; int16_t delta; bool hasDelta; };
struct DailyTransit {
  int64_t fetched;
  char name[64];
  int count;
  DailyDeparture departures[dailyDepartureCount];
};
enum class DailySource { Fresh, Saved, Unavailable };
constexpr int dailyScreenCount = 1;
inline int dailyNextScreen(int current) {
  return current >= 0 && current < dailyScreenCount ? (current + 1) % dailyScreenCount : 0;
}
