#include "../bus_config.h"
#include "../bus_parse.h"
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
  copyBusLabel(clipped, sizeof clipped, "abcdefghijklmnopqrstuvwxyzq\xF0");
  assert(!strcmp(clipped, "abcdefghijklmnopqrstuvwxyzq?"));
  copyBusLabel(clipped, sizeof clipped, "abcdefghijklmnopqrstuvwxyz\xC3\xA4");
  assert(!strcmp(clipped, "abcdefghijklmnopqrstuvwxyz\xC3\xA4"));
  copyBusLabel(clipped, sizeof clipped, "abcdefghijklmnopqrstuvwxyzq\xC3\xA4");
  assert(!strcmp(clipped, "abcdefghijklmnopqrstuvwxyzq"));

  DynamicJsonDocument response(512);
  assert(!deserializeJson(response, R"({"Name":"Test","Departures":[{}]})"));
  assert(validBusResponse(response));
  assert(!deserializeJson(response, R"({"Name":"Test","Departures":{}})"));
  assert(!validBusResponse(response));
  assert(!deserializeJson(response, R"({"Name":"Test","Status":{"Code":"Error"},"Departures":[]})"));
  assert(!validBusResponse(response));

  DynamicJsonDocument data(2048);
  assert(!deserializeJson(data, R"([{},{"LineName":"66","Direction":"Dresden Hauptbahnhof Nord","ScheduledTime":"/Date(1735689600000)/","RealTime":"/Date(1735689780000)/","Platform":{"Name":"1"}},
    {"LineName":"66","Direction":"Dresden","ScheduledTime":"bad","Platform":{"Name":"1"}},
    {"LineName":"66","Direction":"Dresden","ScheduledTime":"/Date(1735689600000)/"},
    {"LineName":"","Direction":"Dresden","ScheduledTime":"/Date(1735689600000)/","Platform":{"Name":"1"}}])"));
  JsonArray items = data.as<JsonArray>();
  BusDepartureFields fields{};
  assert(!parseBusDeparture(items[0].as<JsonObject>(), "1", fields));
  assert(parseBusDeparture(items[1].as<JsonObject>(), "1", fields));
  assert(!strcmp(fields.line, "66") && fields.scheduled == 1735689600 && fields.actual == 1735689780);
  assert(!parseBusDeparture(items[1].as<JsonObject>(), "2", fields));
  assert(!parseBusDeparture(items[2].as<JsonObject>(), "1", fields));
  assert(!parseBusDeparture(items[3].as<JsonObject>(), "1", fields));
  assert(parseBusDeparture(items[3].as<JsonObject>(), "", fields));
  assert(!parseBusDeparture(items[4].as<JsonObject>(), "1", fields));

  const char* numbered = "1) 66 - Dresden Hauptbahnhof Nord: 08:05(+3')";
  char line[256];
  copyBusLabel(line, sizeof line, numbered);
  auto fontWidth = [&](const char* text) { return !strcmp(text, numbered) ? 867 : int(strlen(text)) * 20; };
  fitBusText(line, 910, fontWidth);
  assert(!strcmp(line, numbered));
  fitBusText(line, 100, fontWidth);
  assert(strlen(line) <= 5);
}
