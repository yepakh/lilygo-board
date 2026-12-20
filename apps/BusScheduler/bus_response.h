#pragma once
#include <ArduinoJson.h>
#include <time.h>
#include "bus_policy.h"

constexpr int maxBusDepartures = 6;
struct BusRow {
  char line[32];
  char direction[128];
  time_t scheduled;
  time_t actual;
  int displayLine;
};

inline void copyBusLabel(char* target, size_t capacity, const char* source) {
  if (!capacity) return;
  if (!source) source = "";
  size_t written = 0;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(source);
  while (*p && written + 1 < capacity) {
    unsigned char lead = *p;
    size_t bytes = lead < 0x80 ? 1 : lead >= 0xC2 && lead <= 0xDF ? 2
      : lead >= 0xE0 && lead <= 0xEF ? 3 : lead >= 0xF0 && lead <= 0xF4 ? 4 : 0;
    bool valid = bytes != 0;
    for (size_t i = 1; valid && i < bytes; ++i)
      valid = p[i] >= 0x80 && p[i] <= 0xBF;
    if (valid && bytes >= 3)
      valid = !(lead == 0xE0 && p[1] < 0xA0) && !(lead == 0xED && p[1] >= 0xA0)
        && !(lead == 0xF0 && p[1] < 0x90) && !(lead == 0xF4 && p[1] >= 0x90);
    if (!valid || (bytes == 1 && (lead < 32 || lead == 127))) {
      target[written++] = '?';
      ++p;
      continue;
    }
    if (written + bytes >= capacity) break;
    memcpy(target + written, p, bytes);
    written += bytes;
    p += bytes;
  }
  target[written] = 0;
}

// Only accept complete responses. The caller owns the fixed-size output buffers.
inline bool parseBusDepartures(JsonDocument& data, const char* platform, time_t now,
                               char (&title)[128], BusRow (&rows)[maxBusDepartures], int& count, time_t* lastTime = nullptr) {
  if (data["Status"]["Code"] != "Ok" || !data["Name"].is<const char*>()
      || !data["Departures"].is<JsonArray>()) return false;
  char name[128], place[128], combined[260];
  copyBusLabel(name, sizeof name, data["Name"].as<const char*>());
  copyBusLabel(place, sizeof place, data["Place"].as<const char*>());
  snprintf(combined, sizeof combined, "%s - %s", place, name);
  copyBusLabel(title, sizeof title, combined);
  if (lastTime) *lastTime = 0;
  count = 0;
  for (JsonObject item : data["Departures"].as<JsonArray>()) {
    int64_t planned = busTimestamp(item["ScheduledTime"].as<const char*>());
    if (lastTime && planned > *lastTime) *lastTime = static_cast<time_t>(planned);
    if (!busPlatformMatches(platform, item["Platform"]["Name"].as<const char*>())) continue;
    int64_t real = busTimestamp(item["RealTime"].as<const char*>());
    int64_t due = real ? real : planned;
    if (!planned || due < now || !item["LineName"].is<const char*>()
        || !item["Direction"].is<const char*>()) continue;
    if (count >= maxBusDepartures) continue;
    int pos = count;
    copyBusLabel(rows[pos].line, sizeof rows[pos].line, item["LineName"].as<const char*>());
    copyBusLabel(rows[pos].direction, sizeof rows[pos].direction, item["Direction"].as<const char*>());
    rows[pos].scheduled = static_cast<time_t>(planned);
    rows[pos].actual = static_cast<time_t>(real);
    ++count;
  }
  return true;
}
