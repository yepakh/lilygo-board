#pragma once

#include <ArduinoJson.h>
#include <LilyGoWeatherModel.h>

// Null measurements remain explicitly unknown. Missing fields or invalid types
// reject the entire response, leaving the previous snapshot untouched.
inline bool weatherNumber(JsonVariantConst value, int low, int high, int16_t& out) {
  if (value.isNull()) { out = weatherUnknown; return true; }
  if (!value.is<double>() && !value.is<long>()) return false;
  double number = value.as<double>();
  if (!isfinite(number) || number < low || number > high) return false;
  out = int16_t(round(number));
  return true;
}
inline bool weatherField(JsonObjectConst object, const char* name, int low, int high, int16_t& out) {
  return object.containsKey(name) && weatherNumber(object[name], low, high, out);
}
inline bool weatherArrayField(JsonArrayConst array, size_t i, int low, int high, int16_t& out) {
  return i < array.size() && weatherNumber(array[i], low, high, out);
}
inline bool weatherTimestamp(JsonVariantConst value, int64_t& out) {
  if (!value.is<int64_t>()) return false;
  out = value.as<int64_t>();
  return weatherClockValid(out);
}

inline bool parseWeather(JsonObjectConst root, int64_t now, WeatherSnapshot& output, bool todayOnly = false) {
  if (!weatherClockValid(now) || !root["utc_offset_seconds"].is<int>()) return false;
  int offset = root["utc_offset_seconds"].as<int>();
  if (offset != 3600 && offset != 7200) return false;
  JsonObjectConst current = root["current"].as<JsonObjectConst>();
  JsonObjectConst hourly = root["hourly"].as<JsonObjectConst>();
  JsonObjectConst daily = root["daily"].as<JsonObjectConst>();
  if (current.isNull() || hourly.isNull() || daily.isNull()) return false;
  WeatherSnapshot result{};
  result.fetched = now;
  if (!weatherField(current, "temperature_2m", -120, 100, result.current.temperature)
      || !weatherField(current, "apparent_temperature", -140, 120, result.current.apparent)
      || !weatherField(current, "weather_code", 0, 99, result.current.code)
      || !weatherField(current, "is_day", 0, 1, result.current.daylight)) return false;
  if (result.current.temperature == weatherUnknown && result.current.apparent == weatherUnknown
      && result.current.code == weatherUnknown) return false;

  const char* hourNames[] = {"time", "temperature_2m", "precipitation_probability", "weather_code", "is_day"};
  JsonArrayConst ha[5];
  for (int i = 0; i < 5; ++i) {
    ha[i] = hourly[hourNames[i]].as<JsonArrayConst>();
    if (ha[i].isNull() || ha[i].size() != ha[0].size()) return false;
  }
  int count = 0;
  int64_t previous = 0;
  for (size_t i = 0; i < ha[0].size(); ++i) {
    int64_t stamp;
    if (!weatherTimestamp(ha[0][i], stamp) || (previous && stamp - previous != 3600)) return false;
    previous = stamp;
    if (stamp <= now || count == weatherHours) continue;
    if (!count && stamp - now > 3600) return false;
    WeatherHour& h = result.hours[count++];
    h.time = stamp;
    if (!weatherArrayField(ha[1], i, -120, 100, h.temperature)
        || !weatherArrayField(ha[2], i, 0, 100, h.precipitation)
        || !weatherArrayField(ha[3], i, 0, 99, h.code)
        || !weatherArrayField(ha[4], i, 0, 1, h.daylight)) return false;
    if (h.temperature == weatherUnknown && h.precipitation == weatherUnknown && h.code == weatherUnknown) return false;
  }
  if (count != weatherHours) return false;

  const char* dayNames[] = {"time", "temperature_2m_max", "temperature_2m_min",
    "apparent_temperature_max", "apparent_temperature_min", "precipitation_probability_max", "weather_code"};
  JsonArrayConst da[7];
  for (int i = 0; i < 7; ++i) {
    da[i] = daily[dayNames[i]].as<JsonArrayConst>();
    if (todayOnly && i == 6) continue;
    if (da[i].isNull() || da[i].size() != da[0].size()) return false;
  }
  if (da[0].size() < size_t(todayOnly ? 1 : weatherDays + 1)) return false;
  int64_t today = weatherLocalDay(now);
  for (int i = 0; i <= (todayOnly ? 0 : weatherDays); ++i) {
    int64_t stamp;
    if (!weatherTimestamp(da[0][i], stamp)) return false;
    // Open-Meteo uses the request's fixed UTC offset for daily timestamps.
    WeatherDate d = weatherUtcDate(stamp + offset);
    if (weatherCivilDays(d.year, d.month, d.day) != today + i) return false;
    int16_t hi, lo, ahi, alo, rain, code = weatherUnknown;
    if (!weatherArrayField(da[1], i, -120, 100, hi) || !weatherArrayField(da[2], i, -120, 100, lo)
        || !weatherArrayField(da[3], i, -140, 120, ahi) || !weatherArrayField(da[4], i, -140, 120, alo)
        || !weatherArrayField(da[5], i, 0, 100, rain)
        || (!todayOnly && !weatherArrayField(da[6], i, 0, 99, code))) return false;
    if (hi == weatherUnknown && lo == weatherUnknown && rain == weatherUnknown && code == weatherUnknown) return false;
    if (i == 0) {
      result.high = hi; result.low = lo; result.apparentHigh = ahi;
      result.apparentLow = alo; result.precipitation = rain;
    } else result.days[i - 1] = {weatherDateKey(d), hi, lo, rain, code};
  }
  output = result;
  return true;
}
