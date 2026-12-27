#pragma once
#include <LilyGoWeatherModel.h>
#include <stdio.h>

inline bool dailyWeatherRequest(char* request, size_t size, const WeatherLocation& location, int screen) {
  if (screen != 0 && screen != 1) return false;
  const char* mainFields = "&current=temperature_2m,apparent_temperature,weather_code,is_day"
    "&hourly=temperature_2m,precipitation_probability,weather_code,is_day"
    "&daily=temperature_2m_max,temperature_2m_min,apparent_temperature_max,apparent_temperature_min,precipitation_probability_max"
    // Include one spare slot if the request crosses the hour boundary.
    "&forecast_days=1&forecast_hours=14";
  const char* forecastFields = "&daily=temperature_2m_max,temperature_2m_min,precipitation_probability_max,weather_code&forecast_days=10";
  int n = snprintf(request, size, "GET /v1/forecast?latitude=%.6f&longitude=%.6f%s"
    "&timezone=Europe%%2FBerlin&timeformat=unixtime HTTP/1.1\r\n"
    "Host: api.open-meteo.com\r\nUser-Agent: LilyGo-DailyDashboard/1.0\r\nAccept: application/json\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",
    location.latitude, location.longitude, screen == 0 ? mainFields : forecastFields);
  return n > 0 && size_t(n) < size;
}
