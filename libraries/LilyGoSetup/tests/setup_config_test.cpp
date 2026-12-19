#include "../src/LilyGoSetupConfig.h"
#include <assert.h>
#include <initializer_list>

struct FakeSlots {
  ConnectionSettings connections[2]{};
  const char* dashboards[2] = {"old dashboard", ""};
  unsigned char active = 0;
  int failure = 0;
  unsigned char activeSlot() { return active; }
  bool writeConnection(unsigned char slot, const ConnectionSettings& value) {
    if (failure == 1) return false;
    connections[slot] = value;
    return true;
  }
  bool connectionMatches(unsigned char slot, const ConnectionSettings& value) {
    return failure != 2 && !memcmp(&connections[slot], &value, sizeof value);
  }
  bool writeDashboard(unsigned char slot, const char* value) {
    if (failure == 3) return false;
    dashboards[slot] = value;
    return true;
  }
  bool dashboardMatches(unsigned char slot, const char* value) {
    return failure != 4 && !strcmp(dashboards[slot], value);
  }
  bool activate(unsigned char slot) {
    if (failure == 5) return false;
    active = slot;
    return true;
  }
};

int main() {
  assert(validServiceUrl("http://manager.example:8080/"));
  assert(validServiceUrl("http://manager.example"));
  for (const char* url : {"", "https://manager.example", "http://", "http://a:0",
       "http://a:65536", "http://user:pass@host", "http://a/path", "http://a?x"}) {
    assert(!validServiceUrl(url));
  }
  assert(validWifiFields("old", "", "", false));
  assert(!validWifiFields("old", "", ""));
  assert(!validWifiFields("abcdefghijklmnopqrstuvwxyz1234567", "", "http://manager.example"));

  ConnectionSettings legacy{};
  legacy.version = connectionVersion;
  strcpy(legacy.ssid, "old");
  strcpy(legacy.password, "saved");
  ConnectionSettings next{};
  assert(makeConnection(next, legacy, "old", "", "http://manager.example", true));
  assert(validConnectionRecord(next));
  assert(!strcmp(next.password, "saved"));
  assert(!strcmp(next.url, "http://manager.example"));
  assert(makeConnection(next, legacy, "new", "", "http://manager.example", true));
  assert(!strcmp(next.ssid, "new") && !*next.password);
  assert(makeConnection(next, legacy, "old", "replacement", "", false));
  assert(!strcmp(next.password, "replacement") && !*next.url);
  ConnectionSettings before = next;
  assert(!makeConnection(next, legacy, "", "x", "http://manager.example", true));
  assert(!memcmp(&before, &next, sizeof next));
  next.version = 0;
  assert(!validConnectionRecord(next));
  next = legacy;
  memset(next.ssid, 'x', sizeof next.ssid);
  assert(!validConnectionRecord(next));
  for (int failure = 1; failure <= 5; ++failure) {
    FakeSlots slots;
    slots.connections[0] = legacy;
    slots.failure = failure;
    assert(!stageSetup(slots, legacy, "new dashboard"));
    assert(slots.active == 0);
    assert(!strcmp(slots.dashboards[0], "old dashboard"));
    assert(!strcmp(slots.connections[0].password, "saved"));
    slots.failure = 0;
    assert(stageSetup(slots, legacy, "new dashboard"));
    assert(slots.active == 1 && !strcmp(slots.dashboards[1], "new dashboard"));
  }
  assert(setupWakeSource(true) == SetupWakeSource::Button);
  assert(setupWakeSource(false) == SetupWakeSource::Timer);
  return 0;
}
