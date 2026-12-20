#include <assert.h>
#include <stdio.h>
#include "../weather_parse.h"
#include "../weather_config.h"

static int64_t utc(int y, int m, int d, int h = 0, int min = 0) {
  return weatherCivilDays(y, m, d) * daySeconds + h*3600 + min*60;
}

// The provider returns a fixed offset for daily timestamps, and UTC seconds
// for hourly slots. Build synthetic responses with the same shape.
static void fixture(JsonDocument& doc, int64_t now) {
  doc.clear();
  int offset = weatherBerlinOffset(now);
  doc["utc_offset_seconds"] = offset;
  JsonObject c = doc.createNestedObject("current");
  c["temperature_2m"] = -12.6; c["apparent_temperature"] = -18.3;
  c["weather_code"] = 73; c["is_day"] = 1;
  JsonObject h = doc.createNestedObject("hourly");
  JsonArray ht=h.createNestedArray("time"), temp=h.createNestedArray("temperature_2m");
  JsonArray rain=h.createNestedArray("precipitation_probability"), code=h.createNestedArray("weather_code");
  JsonArray day=h.createNestedArray("is_day");
  int64_t first = now / 3600 * 3600 - 3600;
  for (int i=0; i<168; ++i) {
    ht.add(first+i*3600); temp.add(i%10-5); rain.add(i%101); code.add(2); day.add(1);
  }
  JsonObject d = doc.createNestedObject("daily");
  JsonArray dt=d.createNestedArray("time"), hi=d.createNestedArray("temperature_2m_max");
  JsonArray lo=d.createNestedArray("temperature_2m_min"), ah=d.createNestedArray("apparent_temperature_max");
  JsonArray al=d.createNestedArray("apparent_temperature_min"), pr=d.createNestedArray("precipitation_probability_max");
  JsonArray co=d.createNestedArray("weather_code");
  for (int i=0; i<7; ++i) {
    dt.add((weatherLocalDay(now)+i)*daySeconds-offset);
    hi.add(10+i); lo.add(-10-i); ah.add(5+i); al.add(-20-i); pr.add(100-i); co.add(71);
  }
}

static void parsing() {
  DynamicJsonDocument doc(50000);
  WeatherSnapshot result{};
  int64_t now = utc(2026,12,20,22,40); // 23:40 Berlin, crosses midnight
  fixture(doc, now);
  assert(parseWeather(doc.as<JsonObjectConst>(), now, result));
  assert(result.fetched == now && result.current.temperature == -13 && result.current.apparent == -18);
  assert(result.high == 10 && result.low == -10 && result.apparentHigh == 5 && result.apparentLow == -20);
  assert(result.precipitation == 100 && result.days[0].date == 20261221 && result.days[4].date == 20261225);
  assert(result.hours[0].time == utc(2026,12,20,23) && result.hours[11].time == utc(2026,12,21,10));

  doc["current"]["temperature_2m"] = nullptr;
  doc["hourly"]["temperature_2m"][2] = nullptr;
  assert(parseWeather(doc.as<JsonObjectConst>(), now, result));
  assert(result.current.temperature == weatherUnknown && result.hours[0].temperature == weatherUnknown);
  WeatherSnapshot previous = result;
  doc["hourly"]["is_day"].as<JsonArray>().remove(0);
  assert(!parseWeather(doc.as<JsonObjectConst>(), now, result));
  assert(!memcmp(&previous, &result, sizeof result));
  fixture(doc, now); doc["current"].as<JsonObject>().remove("apparent_temperature");
  assert(!parseWeather(doc.as<JsonObjectConst>(), now, result));
  fixture(doc, now); doc["current"]["temperature_2m"] = "cold";
  assert(!parseWeather(doc.as<JsonObjectConst>(), now, result));
  fixture(doc, now); doc["daily"]["precipitation_probability_max"][1] = 101;
  assert(!parseWeather(doc.as<JsonObjectConst>(), now, result));
  fixture(doc, now); doc["hourly"]["time"][3] = now;
  assert(!parseWeather(doc.as<JsonObjectConst>(), now, result));
  fixture(doc, now); doc["daily"]["time"][1] = utc(2026,12,25);
  assert(!parseWeather(doc.as<JsonObjectConst>(), now, result));
  fixture(doc, now); doc["current"]["temperature_2m"] = -120; doc["current"]["apparent_temperature"] = 120;
  assert(parseWeather(doc.as<JsonObjectConst>(), now, result));
  assert(result.current.temperature == -120 && result.current.apparent == 120);

  // Both 02:00 slots on the autumn transition remain distinct UTC instants.
  now = utc(2026,10,24,22,30);
  fixture(doc, now);
  assert(parseWeather(doc.as<JsonObjectConst>(), now, result));
  assert(weatherLocalDate(result.hours[1].time).hour == 2);
  assert(weatherLocalDate(result.hours[2].time).hour == 2);
  assert(result.hours[2].time - result.hours[1].time == 3600);
  assert(result.days[0].date == 20261026 && result.days[4].date == 20261030);
}

static void scheduling() {
  int64_t morning = utc(2026,12,20,5);
  WeatherSchedule p = weatherSchedule(morning-60, -1);
  assert(p.clockValid && p.target == morning && p.seconds == 60);
  p = weatherSchedule(morning+60, -1);
  assert(p.target == morning+daySeconds && !p.recovery);
  // A manual refresh cannot consume today's automatic attempt.
  assert(!weatherScheduledAttempt(WeatherWake::Manual, morning-1, morning, -1));
  assert(weatherScheduledAttempt(WeatherWake::Scheduled, morning-60, morning, -1));
  assert(!weatherScheduledAttempt(WeatherWake::Scheduled, morning, morning, weatherLocalDay(morning)));
  assert(!weatherScheduledAttempt(WeatherWake::Scheduled, morning-121, morning, -1));
  assert(weatherSchedule(morning-60, weatherLocalDay(morning)).target == morning+daySeconds);
  // Consecutive 06:00 local wakes straddle the spring and autumn transitions.
  int64_t spring = weatherCivilDays(2026,3,28), autumn = weatherCivilDays(2026,10,24);
  assert(weatherMorning(spring+1)-weatherMorning(spring) == 23*3600);
  assert(weatherMorning(autumn+1)-weatherMorning(autumn) == 25*3600);
  assert(weatherBerlinOffset(utc(2026,3,29,0,59)) == 3600);
  assert(weatherBerlinOffset(utc(2026,3,29,1)) == 7200);
  assert(weatherBerlinOffset(utc(2026,10,25,0,59)) == 7200);
  assert(weatherBerlinOffset(utc(2026,10,25,1)) == 3600);
  p = weatherSchedule(0, -1);
  assert(!p.clockValid && p.recovery && p.seconds == weatherClockRetrySeconds);
  assert(!weatherScheduledAttempt(WeatherWake::Recovery, morning, morning, -1));
  assert(!weatherScheduledAttempt(WeatherWake::Scheduled, 0, morning, -1));
}

static void storageAndConfig() {
  WeatherLocation location = defaultWeatherLocation(), other = location;
  assert(!parseWeatherConfig("{\"app\":\"weather-dashboard\",\"location\":\"Berlin\",\"latitude\":\"91\",\"longitude\":\"13\"}", location));
  assert(sameWeatherLocation(location, other));
  assert(!parseWeatherConfig("{\"app\":\"dashboard\",\"location\":\"Berlin\",\"latitude\":\"52\",\"longitude\":\"13\"}", location));
  assert(!weatherLocationFromText(location, "Dresden", "nan", "13"));
  assert(!weatherLocationFromText(location, "Dresden", "51abc", "13"));
  assert(!weatherLocationFromText(location, "\n", "51", "13"));
  assert(parseWeatherConfig("{\"app\":\"weather-dashboard\",\"location\":\"Berlin\",\"latitude\":\"52.5\",\"longitude\":\"13.4\"}", location));
  WeatherCache cache{};
  cache.version = weatherCacheVersion; cache.location = other; cache.snapshot.fetched = utc(2026,12,20,5);
  cache.checksum = weatherChecksum(&cache, offsetof(WeatherCache, checksum));
  assert(validWeatherCache(cache, other) && !validWeatherCache(cache, location));
  assert(validWeatherCache(cache, other, cache.snapshot.fetched + 10*daySeconds));
  assert(!validWeatherCache(cache, other, cache.snapshot.fetched - 301));
  cache.snapshot.high = 42;
  assert(!validWeatherCache(cache, other));
  assert(weatherKind(0) == WeatherKind::Clear && weatherKind(48) == WeatherKind::Fog);
  assert(weatherKind(56) == WeatherKind::Drizzle && weatherKind(82) == WeatherKind::Rain);
  assert(weatherKind(86) == WeatherKind::Snow && weatherKind(99) == WeatherKind::Storm);
  assert(weatherKind(4) == WeatherKind::Unknown);
}

int main() {
  parsing(); scheduling(); storageAndConfig();
  puts("Weather parsing, scheduling, cache and configuration tests passed");
}
