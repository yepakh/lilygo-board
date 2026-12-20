#pragma once
#include <ArduinoJson.h>
#include <time.h>
#include "bus_policy.h"

constexpr int maxBusDepartures = 6;
struct BusRow {
  char line[13];
  char direction[29];
  time_t scheduled;
  time_t actual;
};

inline void copyBusLabel(char* target, size_t capacity, const char* source) {
  if (!capacity) return;
  if (!source) source = "";
  size_t n = strlen(source);
  if (n >= capacity) {
    n = capacity - 1;
    while (n && (static_cast<unsigned char>(source[n]) & 0xC0) == 0x80) --n;
  }
  memcpy(target, source, n);
  target[n] = 0;
}

// Only accept complete responses. The caller owns the fixed-size output buffers.
inline bool parseBusDepartures(JsonDocument& data, const char* platform, time_t now,
                               char (&station)[29], BusRow (&rows)[maxBusDepartures], int& count) {
  if (data["Status"]["Code"] != "Ok" || !data["Name"].is<const char*>()
      || !data["Departures"].is<JsonArray>()) return false;
  copyBusLabel(station, sizeof station, data["Name"].as<const char*>());
  count = 0;
  for (JsonObject item : data["Departures"].as<JsonArray>()) {
    if (item["State"] == "Cancelled"
        || !busPlatformMatches(platform, item["Platform"]["Name"].as<const char*>())) continue;
    int64_t planned = busTimestamp(item["ScheduledTime"].as<const char*>());
    int64_t real = busTimestamp(item["RealTime"].as<const char*>());
    int64_t due = real ? real : planned;
    if (!planned || due < now || !item["LineName"].is<const char*>()
        || !item["Direction"].is<const char*>()) continue;
    int pos = 0;
    while (pos < count && (rows[pos].actual ? rows[pos].actual : rows[pos].scheduled) <= due) ++pos;
    if (pos == maxBusDepartures) continue;
    for (int j = count < maxBusDepartures ? count : maxBusDepartures - 1; j > pos; --j) rows[j] = rows[j-1];
    copyBusLabel(rows[pos].line, sizeof rows[pos].line, item["LineName"].as<const char*>());
    copyBusLabel(rows[pos].direction, sizeof rows[pos].direction, item["Direction"].as<const char*>());
    rows[pos].scheduled = static_cast<time_t>(planned);
    rows[pos].actual = static_cast<time_t>(real);
    if (count < maxBusDepartures) ++count;
  }
  return true;
}
