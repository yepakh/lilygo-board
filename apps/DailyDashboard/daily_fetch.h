#pragma once
#include "daily_transit.h"
#include "daily_weather_parse.h"
#include "daily_http.h"

inline bool fetchDailyWeather(const WeatherLocation& location, DailyWeather& result) {
  char request[768];
  int n = snprintf(request, sizeof request,
    "GET /v1/forecast?latitude=%.6f&longitude=%.6f"
    "&current=temperature_2m,apparent_temperature,weather_code,is_day"
    "&hourly=temperature_2m,precipitation_probability,weather_code,is_day"
    "&daily=temperature_2m_max,temperature_2m_min,apparent_temperature_max,apparent_temperature_min,precipitation_probability_max,weather_code"
    "&timezone=Europe%%2FBerlin&timeformat=unixtime&forecast_days=10 HTTP/1.1\r\n"
    "Host: api.open-meteo.com\r\nUser-Agent: LilyGo-DailyDashboard/1.0\r\nAccept: application/json\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",
    location.latitude, location.longitude);
  if (n <= 0 || size_t(n) >= sizeof request) return false;
  StaticJsonDocument<512> filter;
  filter["utc_offset_seconds"] = true;
  filter["current"] = true; filter["hourly"] = true; filter["daily"] = true;
  DynamicJsonDocument data(32768);
  return dailyRequest("api.open-meteo.com", request, WeatherHeaders::maxBody, data, filter)
    && parseDailyWeather(data.as<JsonObjectConst>(), time(nullptr), result);
}

inline bool fetchDailyTransit(const DailySettings& settings, DailyTransit& result) {
  int64_t cursor = time(nullptr);
  if (!weatherClockValid(cursor)) return false;
  DailyTransit next{};
  for (int page = 0; page < dailyMaxPages; ++page) {
    WeatherDate d = weatherLocalDate(cursor);
    char request[512];
    int n = snprintf(request, sizeof request,
      "GET /dm?stopid=%s&format=json&limit=8&time=%04d-%02d-%02dT%02d:%02d:%02d HTTP/1.1\r\n"
      "Host: webapi.vvo-online.de\r\nUser-Agent: LilyGo-DailyDashboard/1.0\r\nAccept: application/json\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",
      settings.stopId, d.year, d.month, d.day, d.hour, d.minute, int(cursor % 60));
    if (n <= 0 || size_t(n) >= sizeof request) return false;
    StaticJsonDocument<512> filter;
    filter["Name"] = true; filter["Status"]["Code"] = true;
    filter["Departures"][0]["LineName"] = true;
    filter["Departures"][0]["Platform"]["Name"] = true;
    filter["Departures"][0]["ScheduledTime"] = true;
    filter["Departures"][0]["RealTime"] = true;
    DynamicJsonDocument data(8192);
    if (!dailyRequest("webapi.vvo-online.de", request, 32768, data, filter)) return false;
    JsonObjectConst root = data.as<JsonObjectConst>();
    DailyPageResult parsed = parseDailyPage(root, settings, cursor, next);
    DailyPageAction action = dailyPageAction(parsed, next.count, root["Departures"].as<JsonArrayConst>().size(), cursor, page);
    if (action == DailyPageAction::Complete) {
      next.fetched = time(nullptr); result = next; return true;
    }
    // The provider may repeat a page or return only unrelated departures.
    // Do not loop indefinitely or claim an incomplete search is an empty result.
    if (action == DailyPageAction::Failed) return false;
    cursor = parsed.latest + 1;
  }
  return false;
}
