#pragma once

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

// Unix seconds and Gregorian dates keep forecast slots unambiguous through DST.
constexpr int weatherUnknown = -32768;
constexpr int weatherHours = 12;
constexpr int weatherDays = 5;
constexpr int64_t daySeconds = 86400;

struct WeatherCondition { int16_t temperature, apparent, code, daylight; };
struct WeatherHour { int64_t time; int16_t temperature, precipitation, code, daylight; };
struct WeatherDay { int32_t date; int16_t high, low, precipitation, code; };
struct WeatherSnapshot {
  int64_t fetched;
  WeatherCondition current;
  int16_t high, low, apparentHigh, apparentLow, precipitation;
  WeatherHour hours[weatherHours];
  WeatherDay days[weatherDays];
};

struct WeatherLocation {
  char name[25];
  double latitude, longitude;
};

inline WeatherLocation defaultWeatherLocation() {
  WeatherLocation result{};
  strcpy(result.name, "Dresden");
  result.latitude = 51.05; result.longitude = 13.74;
  return result;
}

inline bool weatherLocationFromText(WeatherLocation& out, const char* name,
                                    const char* latitude, const char* longitude) {
  if (!name || !*name || strlen(name) >= sizeof out.name || !latitude || !*latitude || !longitude || !*longitude) return false;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(name); *p; ++p)
    if (*p < 32 || *p == 127) return false;
  char* end = nullptr;
  double lat = strtod(latitude, &end);
  if (end == latitude || *end || !isfinite(lat) || lat < -90 || lat > 90) return false;
  double lon = strtod(longitude, &end);
  if (end == longitude || *end || !isfinite(lon) || lon < -180 || lon > 180) return false;
  WeatherLocation result{};
  strcpy(result.name, name);
  result.latitude = lat; result.longitude = lon;
  out = result;
  return true;
}

inline bool sameWeatherLocation(const WeatherLocation& a, const WeatherLocation& b) {
  return memchr(a.name, 0, sizeof a.name) && memchr(b.name, 0, sizeof b.name)
    && !strcmp(a.name, b.name) && a.latitude == b.latitude && a.longitude == b.longitude;
}

// Days since Unix epoch. These conversions do not depend on the host's timezone.
inline int64_t weatherCivilDays(int year, unsigned month, unsigned day) {
  year -= month <= 2;
  int era = (year >= 0 ? year : year - 399) / 400;
  unsigned y = unsigned(year - era * 400);
  unsigned d = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  return int64_t(era) * 146097 + y * 365 + y / 4 - y / 100 + d - 719468;
}

struct WeatherDate { int year, month, day, hour, minute; };
inline WeatherDate weatherUtcDate(int64_t seconds) {
  int64_t days = seconds / daySeconds, rem = seconds % daySeconds;
  if (rem < 0) { rem += daySeconds; --days; }
  int64_t z = days + 719468;
  int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  unsigned doe = unsigned(z - era * 146097);
  unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int year = int(yoe) + int(era) * 400;
  unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  unsigned mp = (5 * doy + 2) / 153;
  unsigned day = doy - (153 * mp + 2) / 5 + 1;
  unsigned month = mp + (mp < 10 ? 3 : -9);
  year += month <= 2;
  return {year, int(month), int(day), int(rem / 3600), int(rem % 3600 / 60)};
}

inline int weatherWeekday(int64_t days) { return int((days + 4) % 7 + 7) % 7; } // Sunday = 0
inline int weatherBerlinOffset(int64_t utc) {
  int year = weatherUtcDate(utc).year;
  int64_t march31 = weatherCivilDays(year, 3, 31);
  int64_t oct31 = weatherCivilDays(year, 10, 31);
  int64_t start = (march31 - weatherWeekday(march31)) * daySeconds + 3600;
  int64_t end = (oct31 - weatherWeekday(oct31)) * daySeconds + 3600;
  return utc >= start && utc < end ? 7200 : 3600;
}
inline WeatherDate weatherLocalDate(int64_t utc) { return weatherUtcDate(utc + weatherBerlinOffset(utc)); }
inline int weatherDateKey(WeatherDate d) { return d.year * 10000 + d.month * 100 + d.day; }
inline int64_t weatherLocalDay(int64_t utc) {
  WeatherDate d = weatherLocalDate(utc);
  return weatherCivilDays(d.year, d.month, d.day);
}
inline int64_t weatherMorning(int64_t localDay) {
  int64_t local = localDay * daySeconds + 6 * 3600;
  int64_t guess = local - 3600;
  return local - weatherBerlinOffset(guess);
}

enum class WeatherWake { Startup, Manual, Scheduled, Recovery };
struct WeatherSchedule { bool clockValid; int64_t target; int64_t seconds; bool recovery; };
constexpr int64_t weatherClockRetrySeconds = 6 * 3600;
inline bool weatherClockValid(int64_t now) { return now >= 1577836800LL && now < 4133980800LL; }
inline WeatherSchedule weatherSchedule(int64_t now, int64_t lastScheduledDay) {
  if (!weatherClockValid(now)) return {false, 0, weatherClockRetrySeconds, true};
  int64_t day = weatherLocalDay(now);
  int64_t target = weatherMorning(day);
  if (now >= target || day == lastScheduledDay) target = weatherMorning(day + 1);
  return {true, target, target - now, false};
}
// A slightly early timer wake is accepted once. Manual refresh never consumes the morning attempt.
inline bool weatherScheduledAttempt(WeatherWake wake, int64_t now, int64_t target, int64_t lastDay) {
  if (wake != WeatherWake::Scheduled || !weatherClockValid(now) || !weatherClockValid(target)) return false;
  return now >= target - 120 && now <= target + 3600
    && weatherLocalDay(target) != lastDay;
}

enum class WeatherKind { Clear, MostlyClear, PartlyCloudy, Cloud, Fog, Drizzle, Rain, Snow, Storm, Unknown };
inline WeatherKind weatherKind(int code) {
  switch (code) {
    case 0: return WeatherKind::Clear;
    case 1: return WeatherKind::MostlyClear;
    case 2: return WeatherKind::PartlyCloudy;
    case 3: return WeatherKind::Cloud;
    case 45: case 48: return WeatherKind::Fog;
    case 51: case 53: case 55: case 56: case 57: return WeatherKind::Drizzle;
    case 61: case 63: case 65: case 66: case 67: case 80: case 81: case 82: return WeatherKind::Rain;
    case 71: case 73: case 75: case 77: case 85: case 86: return WeatherKind::Snow;
    case 95: case 96: case 97: case 99: return WeatherKind::Storm;
    default: return WeatherKind::Unknown;
  }
}
inline const char* weatherDescription(int code) {
  switch (code) {
  case 48: return "Depositing rime fog";
  case 56: return "Light freezing drizzle";
  case 57: return "Dense freezing drizzle";
  case 66: return "Light freezing rain";
  case 67: return "Heavy freezing rain";
  case 96: return "Thunderstorm with slight hail";
  case 99: return "Thunderstorm with heavy hail";
  }
  switch (weatherKind(code)) {
    case WeatherKind::Clear: return "Clear sky";
    case WeatherKind::MostlyClear: return "Mainly clear";
    case WeatherKind::PartlyCloudy: return "Partly cloudy";
    case WeatherKind::Cloud: return "Overcast";
    case WeatherKind::Fog: return "Fog";
    case WeatherKind::Drizzle: return "Drizzle";
    case WeatherKind::Rain: return "Rain";
    case WeatherKind::Snow: return "Snow";
    case WeatherKind::Storm: return "Thunderstorm";
    default: return "Unknown conditions";
  }
}

// Store a version and checksum with a complete snapshot in one NVS value.
struct WeatherCache { uint32_t version; WeatherLocation location; WeatherSnapshot snapshot; uint32_t checksum; };
constexpr uint32_t weatherCacheVersion = 0x57454131;
inline uint32_t weatherChecksum(const void* bytes, size_t size) {
  const uint8_t* p = static_cast<const uint8_t*>(bytes);
  uint32_t hash = 2166136261U;
  for (size_t i = 0; i < size; ++i) hash = (hash ^ p[i]) * 16777619U;
  return hash;
}
inline bool validWeatherCache(const WeatherCache& cache, const WeatherLocation& location, int64_t now = 0) {
  return cache.version == weatherCacheVersion && sameWeatherLocation(cache.location, location)
    && weatherClockValid(cache.snapshot.fetched)
    && (!weatherClockValid(now) || cache.snapshot.fetched <= now + 300)
    && cache.checksum == weatherChecksum(&cache, offsetof(WeatherCache, checksum));
}
