#include <cassert>
#include <cstring>
#include "../daily_weather_request.h"

int main() {
  char request[768];
  WeatherLocation location = defaultWeatherLocation();
  assert(dailyWeatherRequest(request, sizeof request, location, 0));
  assert(strstr(request, "&current=") && strstr(request, "&hourly=") && strstr(request, "&daily="));
  assert(strstr(request, "forecast_hours=13") && strstr(request, "forecast_days=1 ") == nullptr);
  assert(!strstr(request, "forecast_days=10"));
  assert(dailyWeatherRequest(request, sizeof request, location, 1));
  assert(!strstr(request, "&current=") && !strstr(request, "&hourly="));
  assert(strstr(request, "&daily=") && strstr(request, "forecast_days=10"));
  assert(!strstr(request, "apparent_temperature"));
  assert(!dailyWeatherRequest(request, 8, location, 0));
  assert(!dailyWeatherRequest(request, sizeof request, location, 2));
}
