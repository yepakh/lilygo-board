#pragma once
#include "daily_model.h"

constexpr int dailyForecastDays = 10;

// A response can finish before another source crosses Berlin midnight.
inline bool dailyFreshOnDay(int64_t fetched, int64_t now) {
  return weatherClockValid(fetched) && weatherClockValid(now) && fetched <= now
      && weatherLocalDay(fetched) == weatherLocalDay(now);
}

// Keep the existing hourly and current weather representation for the main
// screen. Forecast dates include today and are independent of its hourly slots.
struct DailyWeather {
  WeatherSnapshot snapshot;
  WeatherDay forecast[dailyForecastDays];
};
struct DailyWeatherCache {
  uint32_t version;
  WeatherLocation location;
  DailyWeather weather;
  uint32_t checksum;
};
constexpr uint32_t dailyWeatherVersion = 0x44574532;

inline const WeatherDay* dailyForecastFor(const DailyWeather& weather, int date) {
  if (!date) return nullptr;
  for (const auto& day : weather.forecast) if (day.date == date) return &day;
  return nullptr;
}

inline int dailyDateKey(int64_t localDay) {
  return weatherDateKey(weatherUtcDate(localDay * daySeconds));
}

// Decode only complete, checksummed values. Old caches contain five days
// after today, plus today's temperatures and precipitation. Their daily
// weather code was never stored, so leave it unknown.
inline bool decodeDailyWeather(const void* bytes, size_t size, const WeatherLocation& location,
                               int64_t now, DailyWeather& out) {
  if (size == sizeof(DailyWeatherCache)) {
    DailyWeatherCache cache;
    memcpy(&cache, bytes, sizeof cache);
    if (cache.version != dailyWeatherVersion || !sameWeatherLocation(cache.location, location)
        || !weatherClockValid(cache.weather.snapshot.fetched)
        || (weatherClockValid(now) && cache.weather.snapshot.fetched > now + 300)
        || cache.checksum != weatherChecksum(&cache, offsetof(DailyWeatherCache, checksum))) return false;
    out = cache.weather;
    return true;
  }
  if (size != sizeof(WeatherCache)) return false;
  WeatherCache old;
  memcpy(&old, bytes, sizeof old);
  if (!validWeatherCache(old, location, now)) return false;
  DailyWeather migrated{};
  migrated.snapshot = old.snapshot;
  int64_t day = weatherLocalDay(old.snapshot.fetched);
  migrated.forecast[0] = {dailyDateKey(day), old.snapshot.high, old.snapshot.low,
                          old.snapshot.precipitation, weatherUnknown};
  for (int i = 0; i < weatherDays; ++i) {
    if (old.snapshot.days[i].date == dailyDateKey(day + i + 1))
      migrated.forecast[i + 1] = old.snapshot.days[i];
  }
  out = migrated;
  return true;
}
