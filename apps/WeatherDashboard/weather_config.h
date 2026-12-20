#pragma once

#include <ArduinoJson.h>
#include "weather_model.h"

inline bool parseWeatherConfig(const char* record, WeatherLocation& location) {
  if (!record || strlen(record) > 2048) return false;
  StaticJsonDocument<512> doc;
  if (deserializeJson(doc, record) || strcmp(doc["app"] | "", "weather-dashboard")) return false;
  return weatherLocationFromText(location, doc["location"].as<const char*>(),
                                 doc["latitude"].as<const char*>(), doc["longitude"].as<const char*>());
}
