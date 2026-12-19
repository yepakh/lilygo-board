#include "../src/LilyGoSetupConfig.h"
#include <assert.h>
#include <map>
#include <string>

struct FakePreferences {
  std::map<std::string, std::string> values{{"ssid", "old"}, {"pass", "saved"}};
  std::string fail;
  bool writeAndVerify(const char* key, const char* value) {
    if (fail == key) return false;
    values[key] = value;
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
  FakePreferences prefs;
  assert(saveConnection(prefs, "old", "", "http://manager.example", true));
  assert(prefs.values["pass"] == "saved");
  assert(prefs.values["serviceurl"] == "http://manager.example");
  assert(saveConnection(prefs, "new", "", "http://manager.example", false));
  assert(prefs.values["ssid"] == "new" && prefs.values["pass"].empty());
  assert(saveConnection(prefs, "new", "replacement", "http://manager.example", true));
  assert(prefs.values["pass"] == "replacement");
  auto before = prefs.values;
  assert(!saveConnection(prefs, "", "x", "http://manager.example", false));
  assert(prefs.values == before);
  prefs.fail = "serviceurl";
  assert(!saveConnection(prefs, "other", "x", "http://manager.example", false));
  assert(prefs.values == before);
  assert(!validWifiFields("abcdefghijklmnopqrstuvwxyz1234567", "", "http://manager.example"));
  return 0;
}
