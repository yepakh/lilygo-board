#include <cassert>
#include <cstring>
#include "../daily_weather_parse.h"

static void forecastParsing() {
  int64_t now = 1797746400;
  DynamicJsonDocument doc(50000);
  doc["utc_offset_seconds"] = 3600;
  JsonObject current = doc.createNestedObject("current");
  current["temperature_2m"] = 3; current["apparent_temperature"] = 1;
  current["weather_code"] = 2; current["is_day"] = 1;
  JsonObject hourly = doc.createNestedObject("hourly");
  JsonArray time = hourly.createNestedArray("time"), temp = hourly.createNestedArray("temperature_2m");
  JsonArray rain = hourly.createNestedArray("precipitation_probability");
  JsonArray code = hourly.createNestedArray("weather_code"), day = hourly.createNestedArray("is_day");
  for (int i = 0; i < 13; ++i) {
    time.add(now + i * 3600); temp.add(3); rain.add(20); code.add(2); day.add(1);
  }
  JsonObject daily = doc.createNestedObject("daily");
  JsonArray dates = daily.createNestedArray("time"), hi = daily.createNestedArray("temperature_2m_max");
  JsonArray lo = daily.createNestedArray("temperature_2m_min");
  JsonArray ah = daily.createNestedArray("apparent_temperature_max"), al = daily.createNestedArray("apparent_temperature_min");
  JsonArray pr = daily.createNestedArray("precipitation_probability_max"), co = daily.createNestedArray("weather_code");
  for (int i = 0; i < 10; ++i) {
    dates.add((weatherLocalDay(now) + i) * daySeconds - 3600);
    hi.add(10 + i); lo.add(-i); ah.add(8); al.add(-3); pr.add(i * 10); co.add(61);
  }
  DailyWeather result{};
  assert(parseDailyWeather(doc.as<JsonObjectConst>(), now, result));
  assert(result.forecast[0].date == 20261220 && result.forecast[9].date == 20261229);
  assert(result.forecast[9].high == 19 && result.forecast[9].precipitation == 90);
  DynamicJsonDocument mainDoc(doc);
  JsonObject mainDaily = mainDoc["daily"].as<JsonObject>();
  mainDaily.remove("weather_code");
  for (const char* name : {"time", "temperature_2m_max", "temperature_2m_min", "apparent_temperature_max",
                           "apparent_temperature_min", "precipitation_probability_max"}) {
    JsonArray values = mainDaily[name].as<JsonArray>();
    while (values.size() > 1) values.remove(1);
  }
  DailyWeather mainResult{};
  assert(parseDailyMainWeather(mainDoc.as<JsonObjectConst>(), now, mainResult));
  assert(mainResult.snapshot.high == 10 && mainResult.snapshot.hours[0].temperature == 3);
  // A response generated before the hour changes still has twelve future slots.
  JsonObject mainHourly = mainDoc["hourly"].as<JsonObject>();
  assert(mainHourly["time"].as<JsonArray>().add(now + 13 * 3600));
  for (const char* name : {"temperature_2m", "precipitation_probability", "weather_code", "is_day"})
    assert(mainHourly[name].as<JsonArray>().add(!strcmp(name, "is_day") ? 1 : 2));
  assert(parseDailyMainWeather(mainDoc.as<JsonObjectConst>(), now + 3601, mainResult));
  assert(mainResult.snapshot.hours[0].time == now + 7200);
  assert(mainResult.snapshot.hours[11].time == now + 13 * 3600);
  // Both Berlin DST transitions retain twelve future UTC-hour slots.
  for (int64_t start : {weatherCivilDays(2026, 3, 29) * daySeconds,
                        weatherCivilDays(2026, 10, 25) * daySeconds}) {
    DynamicJsonDocument dst(mainDoc);
    int offset = weatherBerlinOffset(start);
    dst["utc_offset_seconds"] = offset;
    JsonArray hours = dst["hourly"]["time"].as<JsonArray>();
    for (size_t i = 0; i < hours.size(); ++i) hours[i] = start + int64_t(i) * 3600;
    dst["daily"]["time"][0] = weatherLocalDay(start) * daySeconds - offset;
    assert(parseDailyMainWeather(dst.as<JsonObjectConst>(), start + 3601, mainResult));
    assert(mainResult.snapshot.hours[0].time == start + 7200);
    assert(mainResult.snapshot.hours[11].time == start + 13 * 3600);
  }
  assert(!parseDailyWeather(mainDoc.as<JsonObjectConst>(), now, mainResult));
  doc.remove("current"); doc.remove("hourly");
  assert(parseDailyWeather(doc.as<JsonObjectConst>(), now, result));
  assert(!parseDailyMainWeather(doc.as<JsonObjectConst>(), now, result));
  DailyWeather previous = result;
  dates.remove(9);
  assert(!parseDailyWeather(doc.as<JsonObjectConst>(), now, result));
  assert(!memcmp(&result, &previous, sizeof result));
}

int main() {
  forecastParsing();
  const int64_t now = 1797746400;
  const int64_t midnight = weatherLocalDay(now) * daySeconds - weatherBerlinOffset(now);
  assert(dailyFreshOnDay(midnight - 2, midnight - 1));
  assert(!dailyFreshOnDay(midnight - 1, midnight + 1));
  assert(!dailyFreshOnDay(midnight + 1, midnight - 1));
  assert(!dailyFreshOnDay(0, now));
  WeatherLocation location = defaultWeatherLocation();
  WeatherCache old{};
  old.version = weatherCacheVersion;
  old.location = location;
  old.snapshot.fetched = now;
  old.snapshot.high = 6; old.snapshot.low = -2; old.snapshot.precipitation = 30;
  old.snapshot.days[0] = {20261221, 4, -1, 60, 61};
  old.checksum = weatherChecksum(&old, offsetof(WeatherCache, checksum));
  DailyWeather result{};
  assert(decodeDailyWeather(&old, sizeof old, location, now, result));
  assert(result.forecast[0].date == 20261220);
  assert(result.forecast[0].code == weatherUnknown);
  assert(result.forecast[1].date == 20261221);
  assert(result.forecast[2].date == 0);
  assert(!dailyForecastFor(result, 20261226));
  assert(dailyForecastFor(result, 20261221)->high == 4);
  old.snapshot.high = 9;
  assert(!decodeDailyWeather(&old, sizeof old, location, now, result));
  DailyWeatherCache current{};
  current.version = dailyWeatherVersion;
  current.location = location;
  current.weather = result;
  current.checksum = weatherChecksum(&current, offsetof(DailyWeatherCache, checksum));
  DailyWeather restored{};
  assert(decodeDailyWeather(&current, sizeof current, location, now, restored));
  assert(dailyForecastFor(restored, 20261221)->high == 4);
  assert(!decodeDailyWeather(&current, sizeof current, location, now - 301, restored));
  WeatherLocation other = location;
  strcpy(other.name, "Berlin");
  assert(!decodeDailyWeather(&current, sizeof current, other, now, restored));
  current.weather.forecast[0].high++;
  assert(!decodeDailyWeather(&current, sizeof current, location, now, restored));
  assert(dailyNextScreen(0) == 1 && dailyNextScreen(1) == 0);
}
