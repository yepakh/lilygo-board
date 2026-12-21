#pragma once
#include <ArduinoJson.h>
#include "daily_model.h"

inline bool completeDailyJson(const char* record) {
  if (!record) return false;
  auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
  while (space(*record)) ++record;
  if (*record != '{') return false;
  unsigned depth = 0;
  bool quoted = false;
  for (const char* p = record; *p; ++p) {
    if (quoted) {
      if (*p == '\\') {
        if (!*++p || (*p == 'u' && !strncmp(p + 1, "0000", 4))) return false;
      } else if (*p == '"') quoted = false;
    } else if (*p == '"') quoted = true;
    else if (*p == '{' || *p == '[') ++depth;
    else if (*p == '}' || *p == ']') {
      if (!depth) return false;
      if (--depth == 0) {
        while (space(*++p)) {}
        return !*p;
      }
    }
  }
  return false;
}

inline bool parseDailySettings(const char* record, DailySettings& out) {
  if (!record || strlen(record) > 2048 || !completeDailyJson(record)) return false;
  DynamicJsonDocument doc(2048);
  if (deserializeJson(doc, record) || strcmp(doc["app"] | "", "daily-dashboard")) return false;
  const char* id = doc["stop_id"].as<const char*>();
  const char* platform = doc["platform"].as<const char*>();
  const char* line = doc["line"].as<const char*>();
  const char* time = doc["refresh_time"].as<const char*>();
  if (!validBusId(id) || !validBusPlatform(platform) || !*platform
      || !line || !*line || strlen(line) >= sizeof out.line
      || !time || strlen(time) != 5 || time[2] != ':'
      || time[0] < '0' || time[0] > '9' || time[1] < '0' || time[1] > '9'
      || time[3] < '0' || time[3] > '9' || time[4] < '0' || time[4] > '9') return false;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(line); *p; ++p)
    if (*p < 33 || *p > 126) return false;
  int hour = (time[0]-'0')*10 + time[1]-'0', minute = (time[3]-'0')*10 + time[4]-'0';
  DailySettings next{};
  if (hour > 23 || minute > 59 || !weatherLocationFromText(next.location,
      doc["location"].as<const char*>(), doc["latitude"].as<const char*>(),
      doc["longitude"].as<const char*>())) return false;
  strcpy(next.stopId, id); strcpy(next.platform, platform); strcpy(next.line, line);
  next.refreshMinute = hour * 60 + minute;
  out = next;
  return true;
}

// Commit a validated incoming record only after the inactive slot is verified.
template<class Store>
void restoreDailySettings(Store& store, const char* saved, const char* incoming, DailySettings& settings) {
  DailySettings candidate{};
  if (parseDailySettings(saved, candidate)) settings = candidate;
  if (parseDailySettings(incoming, candidate)
      && ((saved && !strcmp(saved, incoming)) || stageBusSettings(store, incoming))) settings = candidate;
}

struct DailyPageResult { bool valid; int64_t latest; };
constexpr int dailyMaxPages = 8;
enum class DailyPageAction { Continue, Complete, Failed };
inline DailyPageAction dailyPageAction(DailyPageResult result, int count, size_t rows,
                                       int64_t cursor, int page) {
  if (!result.valid) return DailyPageAction::Failed;
  if (count == dailyDepartureCount || !rows) return DailyPageAction::Complete;
  if (result.latest < cursor) return DailyPageAction::Failed;
  if (page + 1 >= dailyMaxPages)
    return count > 0 ? DailyPageAction::Complete : DailyPageAction::Failed;
  return DailyPageAction::Continue;
}

// The cursor is advanced by every scheduled departure, including other lines
// and platforms. Only matching departures occupy one of the six slots.
inline DailyPageResult parseDailyPage(JsonObjectConst root, const DailySettings& settings,
                                     int64_t cursor, DailyTransit& output) {
  const char* name = root["Name"].as<const char*>();
  JsonArrayConst rows = root["Departures"].as<JsonArrayConst>();
  if (!name || !*name || rows.isNull()
      || (root.containsKey("Status") && root["Status"]["Code"] != "Ok")) return {false, 0};
  int64_t latest = 0;
  bool timestampSeen = false;
  for (JsonObjectConst row : rows) {
    int64_t scheduled = busTimestamp(row["ScheduledTime"].as<const char*>());
    if (!scheduled) continue;
    timestampSeen = true;
    if (scheduled < cursor) continue;
    if (scheduled > latest) latest = scheduled;
    const char* line = row["LineName"].as<const char*>();
    const char* platform = row["Platform"]["Name"].as<const char*>();
    if (!line || strcmp(line, settings.line) || !busPlatformMatches(settings.platform, platform)) continue;
    int index = 0;
    while (index < output.count && output.departures[index].scheduled < scheduled) ++index;
    if ((index < output.count && output.departures[index].scheduled == scheduled)
        || index >= dailyDepartureCount) continue;
    int64_t actual = busTimestamp(row["RealTime"].as<const char*>());
    int64_t delta = actual ? (actual - scheduled) / 60 : 0;
    DailyDeparture dep{scheduled, int16_t(delta >= -999 && delta <= 999 ? delta : 0),
                       actual != 0 && delta >= -999 && delta <= 999};
    int count = output.count < dailyDepartureCount ? output.count + 1 : dailyDepartureCount;
    for (int i = count - 1; i > index; --i) output.departures[i] = output.departures[i-1];
    output.departures[index] = dep;
    output.count = count;
  }
  if (rows.size() && !timestampSeen) return {false, 0};
  copyBusLabel(output.name, sizeof output.name, name);
  return {true, latest};
}

struct DailyTransitCache {
  uint32_t version;
  char stopId[21], platform[33], line[13];
  DailyTransit snapshot;
  uint32_t checksum;
};
constexpr uint32_t dailyTransitVersion = 0x44545231;

inline bool validDailyTransitCache(const DailyTransitCache& cache, const DailySettings& settings,
                                   int64_t now) {
  if (cache.version != dailyTransitVersion || !weatherClockValid(now)
      || !weatherClockValid(cache.snapshot.fetched) || cache.snapshot.fetched > now + 300
      || weatherLocalDay(cache.snapshot.fetched) != weatherLocalDay(now)
      || !memchr(cache.stopId, 0, sizeof cache.stopId) || !memchr(cache.platform, 0, sizeof cache.platform)
      || !memchr(cache.line, 0, sizeof cache.line) || !memchr(cache.snapshot.name, 0, sizeof cache.snapshot.name)
      || strcmp(cache.stopId, settings.stopId) || strcmp(cache.platform, settings.platform)
      || strcmp(cache.line, settings.line) || cache.snapshot.count < 0 || cache.snapshot.count > dailyDepartureCount
      || cache.checksum != weatherChecksum(&cache, offsetof(DailyTransitCache, checksum))) return false;
  for (int i = 0; i < cache.snapshot.count; ++i) {
    if (!weatherClockValid(cache.snapshot.departures[i].scheduled)
        || (i && cache.snapshot.departures[i-1].scheduled >= cache.snapshot.departures[i].scheduled)) return false;
  }
  return true;
}
