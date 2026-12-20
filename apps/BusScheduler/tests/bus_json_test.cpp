#include "../bus_config.h"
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
}
