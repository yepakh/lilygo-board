#include "../bus_config.h"
#include "../bus_response.h"
#include <cassert>
#include <cstring>

int main() {
  BusSettings settings{};
  assert(parseBusSettings(R"({"app":"bus_scheduler","stop_1_id":"123","stop_2_id":"456"})", settings));
  assert(!strcmp(settings.id[0], "123") && !strcmp(settings.platform[0], ""));
  assert(!parseBusSettings(R"({"app":"dashboard","stop_1_id":"7","stop_2_id":"8"})", settings));
  assert(!parseBusSettings(R"({"app":"bus_scheduler","stop_1_id":123,"stop_2_id":"456"})", settings));
  assert(!parseBusSettings(R"({"app":"bus_scheduler","stop_1_id":"123","stop_2_id":"456","stop_1_platform":null})", settings));
  assert(!parseBusSettings("{bad", settings));
  assert(!parseBusSettings(R"({"app":"bus_scheduler","stop_1_id":"123","stop_2_id":"456"}garbage)", settings));
  assert(parseBusSettings("{\"app\":\"bus_scheduler\",\"stop_1_id\":\"123\",\"stop_2_id\":\"456\"} \r\n\t", settings));
  assert(!parseBusSettings(R"({"app":"bus_scheduler","stop_1_id":"123\u0000bad","stop_2_id":"456"})", settings));
  assert(!strcmp(settings.id[0], "123"));

  char clipped[29]{};
  const char malformed[] = "abcdefghijklmnopqrstuvwxyzq\xF0";
  copyBusLabel(clipped, sizeof clipped, malformed);
  assert(!strcmp(clipped, "abcdefghijklmnopqrstuvwxyzq?"));
  copyBusLabel(clipped, sizeof clipped, "abcdefghijklmnopqrstuvwxyz\xC3\xA4");
  assert(!strcmp(clipped, "abcdefghijklmnopqrstuvwxyz\xC3\xA4"));
  copyBusLabel(clipped, sizeof clipped, "abcdefghijklmnopqrstuvwxyzq\xC3\xA4");
  assert(!strcmp(clipped, "abcdefghijklmnopqrstuvwxyzq"));
  DynamicJsonDocument data(4096);
  char station[128]{};
  BusRow rows[maxBusDepartures]{};
  int count = 0;
  assert(!deserializeJson(data, R"({"Status":{"Code":"Error"},"Name":"Wrong","Departures":[]})"));
  assert(!parseBusDepartures(data, "", 1735689600, station, rows, count));
  data.clear();
  assert(!deserializeJson(data, R"({"Status":{"Code":"Ok"},"Name":"Test","Place":"Dresden","Departures":[
    {"LineName":"2","Direction":"Later","ScheduledTime":"/Date(1735689720000)/","Platform":{"Name":"1"}},
    {"LineName":"1","Direction":"Soon","ScheduledTime":"/Date(1735689660000)/","Platform":{"Name":"1"}},
    {"LineName":"3","Direction":"Other","ScheduledTime":"/Date(1735689660000)/","Platform":{"Name":"2"}},
    {"LineName":"4","Direction":"Cancelled","State":"Cancelled","ScheduledTime":"/Date(1735689660000)/","Platform":{"Name":"1"}},
    {"LineName":"5","Direction":"Bad","ScheduledTime":"invalid","Platform":{"Name":"1"}}
  ]})"));
  time_t last = 0;
  assert(parseBusDepartures(data, "1", 1735689600, station, rows, count, &last));
  assert(last == 1735689720);
  assert(!strcmp(station, "Dresden - Test") && count == 3);
  assert(!strcmp(rows[0].line, "2") && !strcmp(rows[1].line, "1") && !strcmp(rows[2].line, "4"));
  assert(parseBusDepartures(data, "2", 1735689600, station, rows, count) && count == 1);
  assert(parseBusDepartures(data, "", 1735689800, station, rows, count) && count == 0);
}
