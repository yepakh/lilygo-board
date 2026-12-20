#pragma once
#include <ArduinoJson.h>
#include "bus_policy.h"

inline bool validBusResponse(const JsonDocument& doc) {
  return doc.is<JsonObjectConst>() && doc["Name"].is<const char*>()
    && *doc["Name"].as<const char*>() && doc["Departures"].is<JsonArrayConst>()
    && (!doc.containsKey("Status") || doc["Status"]["Code"] == "Ok");
}

struct BusDepartureFields {
  const char* line;
  const char* direction;
  const char* platform;
  int64_t scheduled;
  int64_t actual;
};

inline bool parseBusDeparture(JsonObject item, const char* filter, BusDepartureFields& out) {
  const char* line = item["LineName"].as<const char*>();
  const char* direction = item["Direction"].as<const char*>();
  const char* platform = item["Platform"]["Name"].as<const char*>();
  int64_t scheduled = busTimestamp(item["ScheduledTime"].as<const char*>());
  if (!line || !*line || !direction || !*direction || !scheduled || !busPlatformMatches(filter, platform)) return false;
  out = {line, direction, platform, scheduled, busTimestamp(item["RealTime"].as<const char*>())};
  return true;
}
