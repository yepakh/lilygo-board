#pragma once
#include <ArduinoJson.h>
#include "bus_policy.h"

constexpr size_t maxBusConfigBytes = 2048;
struct BusSettings {
  char id[2][21];
  char platform[2][33];
};

inline bool parseBusSettings(const char* record, BusSettings& out) {
  if (!record || !*record || strlen(record) > maxBusConfigBytes) return false;
  DynamicJsonDocument doc(3072);
  if (deserializeJson(doc, record) || !doc.is<JsonObject>()
      || strcmp(doc["app"] | "", "bus_scheduler")) return false;
  const char* a = doc["stop_1_id"].as<const char*>();
  const char* b = doc["stop_2_id"].as<const char*>();
  if ((doc.containsKey("stop_1_platform") && !doc["stop_1_platform"].is<const char*>())
      || (doc.containsKey("stop_2_platform") && !doc["stop_2_platform"].is<const char*>())) return false;
  const char* pa = doc["stop_1_platform"] | "";
  const char* pb = doc["stop_2_platform"] | "";
  if (!validBusFields(a, pa, b, pb)) return false;
  BusSettings next{};
  strcpy(next.id[0], a); strcpy(next.id[1], b);
  strcpy(next.platform[0], pa); strcpy(next.platform[1], pb);
  out = next;
  return true;
}
