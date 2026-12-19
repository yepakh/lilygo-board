#include "../manager_config.h"
#include "../settings_storage.h"
#include <assert.h>
#include <string>

struct FakeStorage {
  unsigned char active = 0;
  std::string slots[2] = {"old config", ""};
  int fail = 0;
  unsigned char activeSlot() { return active; }
  bool writeSlot(unsigned char slot, const char* value) {
    if (fail == 1) { slots[slot] = "partial"; return false; }
    slots[slot] = value; return true;
  }
  bool slotMatches(unsigned char slot, const char* value) {
    return fail != 2 && slots[slot] == value;
  }
  bool setActive(unsigned char slot) { if (fail == 3) return false; active = slot; return true; }
};

int main() {
  for (int failure = 1; failure <= 3; ++failure) {
    FakeStorage storage;
    storage.fail = failure;
    assert(!stageDashboardSettings(storage, "new config"));
    assert(storage.slots[storage.active] == "old config");
    storage.fail = 0;
    assert(stageDashboardSettings(storage, "new config"));
    assert(storage.slots[storage.active] == "new config");
  }

  const char* values[] = {"51.05", "13.74", "33000736", "1", "33000733", "4"};
  assert(validDashboardConfig(values));
  values[3] = ""; values[5] = "";
  assert(validDashboardSetup(values));
  assert(!validDashboardConfig(values));
  values[3] = "1"; values[5] = "4";
  values[0] = "-90"; values[1] = "180"; assert(validDashboardConfig(values));
  values[0] = "90.01"; assert(!validDashboardConfig(values));
  values[0] = "nan"; assert(!validDashboardConfig(values));
  values[0] = ""; assert(!validDashboardConfig(values));
  values[0] = "51.05"; values[1] = "181"; assert(!validDashboardConfig(values));
  values[1] = "13.74junk"; assert(!validDashboardConfig(values));
  values[1] = "13.74"; values[2] = nullptr; assert(!validDashboardConfig(values));
  std::string tooLong(101, '1'); values[2] = tooLong.c_str(); assert(!validDashboardConfig(values));
  return 0;
}
