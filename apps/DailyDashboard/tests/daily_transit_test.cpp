#include <cassert>
#include <cstring>
#include <string>
#include <cstdio>
#include "../daily_transit.h"

struct Store {
  int active = 0;
  bool fail = false;
  std::string slots[2];
  unsigned char activeSlot() { return active; }
  bool writeSlot(unsigned char slot, const char* value) { slots[slot] = value; return !fail; }
  bool slotMatches(unsigned char slot, const char* value) { return slots[slot] == value; }
  bool setActive(unsigned char slot) { active = slot; return true; }
};

static void boundedSearch() {
  for (int matches : {0, 2}) {
    DailyTransit transit{};
    int64_t cursor = 1800000000;
    for (int page = 0; page < dailyMaxPages; ++page) {
      char json[512];
      // Only the first two pages contain a matching departure in this scenario.
      const char* line = page < matches ? "66" : "9";
      snprintf(json, sizeof json,
        R"({"Name":"Stop","Departures":[{"LineName":"%s","Platform":{"Name":"1"},"ScheduledTime":"/Date(%lld000)/"}]})",
        line, (long long)cursor);
      DynamicJsonDocument doc(1024);
      assert(!deserializeJson(doc, json));
      DailyPageResult parsed = parseDailyPage(doc.as<JsonObjectConst>(), defaultDailySettings(), cursor, transit);
      DailyPageAction action = dailyPageAction(parsed, transit.count, 1, cursor, page);
      if (page + 1 == dailyMaxPages)
        assert(action == (matches ? DailyPageAction::Complete : DailyPageAction::Failed));
      else assert(action == DailyPageAction::Continue);
      cursor = parsed.latest + 1;
    }
    assert(transit.count == matches);
    assert(dailyPageAction({false, 0}, transit.count, 1, cursor, 7) == DailyPageAction::Failed);
  }
}

int main() {
  boundedSearch();
  DailySettings settings = defaultDailySettings();
  DailySettings original = settings;
  assert(parseDailySettings(R"({"app":"daily-dashboard","stop_id":"123","platform":"2","line":"66","location":"Berlin","latitude":"52.5","longitude":"13.4","refresh_time":"23:59"})", settings));
  assert(settings.refreshMinute == 1439 && !strcmp(settings.stopId, "123"));
  assert(!parseDailySettings(R"({"app":"daily-dashboard","stop_id":"123","platform":"2","line":"66","location":"Berlin","latitude":"52.5","longitude":"13.4","refresh_time":"24:00"})", settings));
  assert(settings.refreshMinute == 1439 && !strcmp(settings.stopId, "123"));
  assert(!parseDailySettings(R"({"app":"daily-dashboard","stop_id":"123","platform":"2","line":"66","location":"Berlin","latitude":"91","longitude":"13.4","refresh_time":"07:00"})", settings));
  assert(!parseDailySettings(R"({"app":"daily-dashboard","stop_id":"123","platform":"2","line":"66","location":"Berlin","latitude":"52.5","longitude":"13.4","refresh_time":"07:00"}junk)", settings));
  assert(!strcmp(original.stopId, "33000736"));
  settings = original;
  DailyTransit transit{};
  DynamicJsonDocument page(8192);
  assert(!deserializeJson(page, R"({"Name":"Bannewitzer Straße","Departures":[
    {"LineName":"1","Platform":{"Name":"1"},"ScheduledTime":"/Date(1800000000000)/"},
    {"LineName":"66","Platform":{"Name":"2"},"ScheduledTime":"/Date(1800000060000)/"},
    {"LineName":"66","Platform":{"Name":"1"},"ScheduledTime":"/Date(1800000300000)/","RealTime":"/Date(1800000420000)/"},
    {"LineName":"66","Platform":{"Name":"1"},"ScheduledTime":"/Date(1800000120000)/","RealTime":"/Date(1800000060000)/"},
    {"LineName":"66","Platform":{"Name":"1"},"ScheduledTime":"/Date(1800000120000)/","RealTime":"/Date(1800000060000)/"},
    {"LineName":"66","Platform":{"Name":"1"},"ScheduledTime":"/Date(1800000240000)/"}
  ]})"));
  DailyPageResult result = parseDailyPage(page.as<JsonObjectConst>(), settings, 1800000000, transit);
  assert(result.valid && result.latest == 1800000300 && transit.count == 3);
  assert(transit.departures[0].scheduled == 1800000120 && transit.departures[0].delta == -1);
  assert(!transit.departures[1].hasDelta && transit.departures[2].delta == 2);
  assert(parseDailyPage(page.as<JsonObjectConst>(), settings, 1800000301, transit).latest == 0);
  assert(!deserializeJson(page, R"({"Name":"Stop","Departures":[]})"));
  assert(parseDailyPage(page.as<JsonObjectConst>(), settings, 1800000000, transit).valid);
  assert(!deserializeJson(page, R"({"Name":"Stop","Departures":[{"LineName":"66"}]})"));
  assert(!parseDailyPage(page.as<JsonObjectConst>(), settings, 1800000000, transit).valid);
  assert(dailyPageAction({true, 1800000001}, 2, 8, 1800000000, 0) == DailyPageAction::Continue);
  assert(dailyPageAction({true, 1800000000}, 6, 8, 1800000000, 0) == DailyPageAction::Complete);
  assert(dailyPageAction({true, 0}, 0, 0, 1800000000, 0) == DailyPageAction::Complete);
  assert(dailyPageAction({true, 0}, 2, 8, 1800000000, 0) == DailyPageAction::Failed);
  assert(dailyPageAction({true, 1800000001}, 2, 8, 1800000000, 7) == DailyPageAction::Complete);
  assert(dailyPageAction({true, 1800000001}, 0, 8, 1800000000, 7) == DailyPageAction::Failed);
  assert(dailyPageAction({false, 0}, 0, 0, 1800000000, 0) == DailyPageAction::Failed);

  const char* saved = R"({"app":"daily-dashboard","stop_id":"123","platform":"2","line":"66","location":"Berlin","latitude":"52.5","longitude":"13.4","refresh_time":"23:59"})";
  const char* incoming = R"({"app":"daily-dashboard","stop_id":"456","platform":"1","line":"9","location":"Dresden","latitude":"51.05","longitude":"13.74","refresh_time":"07:00"})";
  Store store;
  restoreDailySettings(store, saved, "invalid", settings);
  assert(!strcmp(settings.stopId, "123") && !store.active);
  store.fail = true;
  restoreDailySettings(store, saved, incoming, settings);
  assert(!strcmp(settings.stopId, "123") && !store.active);
  store.fail = false;
  restoreDailySettings(store, saved, incoming, settings);
  assert(!strcmp(settings.stopId, "456") && store.active == 1);

  DailyTransitCache cache{};
  cache.version = dailyTransitVersion;
  strcpy(cache.stopId, settings.stopId); strcpy(cache.platform, settings.platform); strcpy(cache.line, settings.line);
  cache.snapshot.fetched = 1800000000;
  strcpy(cache.snapshot.name, "Stop");
  cache.snapshot.count = 1;
  cache.snapshot.departures[0] = {1800000120, -1, true};
  cache.checksum = weatherChecksum(&cache, offsetof(DailyTransitCache, checksum));
  assert(validDailyTransitCache(cache, settings, 1800000300));
  DailySettings other = settings; strcpy(other.line, "66");
  assert(!validDailyTransitCache(cache, other, 1800000300));
  assert(!validDailyTransitCache(cache, settings, 1800100000));
  cache.snapshot.count = 0;
  assert(!validDailyTransitCache(cache, settings, 1800000300));
  cache.checksum = weatherChecksum(&cache, offsetof(DailyTransitCache, checksum));
  assert(validDailyTransitCache(cache, settings, 1800000300)); // An empty result is valid.
}
