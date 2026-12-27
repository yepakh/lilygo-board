#pragma once
#include "daily_weather.h"
#include <LilyGoWeatherParse.h>

inline bool parseDailyMainWeather(JsonObjectConst root, int64_t now, DailyWeather& output) {
  DailyWeather result{};
  if (!parseWeather(root, now, result.snapshot, true)) return false;
  output = result;
  return true;
}

inline bool parseDailyWeather(JsonObjectConst root, int64_t now, DailyWeather& output) {
  if (!weatherClockValid(now) || !root["utc_offset_seconds"].is<int>()) return false;
  int offset = root["utc_offset_seconds"].as<int>();
  if (offset != 3600 && offset != 7200) return false;
  DailyWeather result{};
  result.snapshot.fetched = now;
  JsonObjectConst daily = root["daily"].as<JsonObjectConst>();
  const char* names[] = {"time", "temperature_2m_max", "temperature_2m_min",
                        "precipitation_probability_max", "weather_code"};
  JsonArrayConst arrays[5];
  for (int i = 0; i < 5; ++i) {
    arrays[i] = daily[names[i]].as<JsonArrayConst>();
    if (arrays[i].isNull() || arrays[i].size() != arrays[0].size()
        || arrays[i].size() < dailyForecastDays) return false;
  }
  int64_t today = weatherLocalDay(now);
  for (int i = 0; i < dailyForecastDays; ++i) {
    int64_t stamp;
    int16_t high, low, rain, code;
    if (!weatherTimestamp(arrays[0][i], stamp)) return false;
    WeatherDate date = weatherUtcDate(stamp + offset);
    if (weatherCivilDays(date.year, date.month, date.day) != today + i
        || !weatherArrayField(arrays[1], i, -120, 100, high)
        || !weatherArrayField(arrays[2], i, -120, 100, low)
        || !weatherArrayField(arrays[3], i, 0, 100, rain)
        || !weatherArrayField(arrays[4], i, 0, 99, code)
        || (high == weatherUnknown && low == weatherUnknown && rain == weatherUnknown && code == weatherUnknown)) return false;
    result.forecast[i] = {dailyDateKey(today + i), high, low, rain, code};
  }
  output = result;
  return true;
}
