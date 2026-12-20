#include "../bus_sleep.h"
#include "../bus_policy.h"
#include <cassert>
#include <string>

struct Store {
  unsigned char active = 0;
  std::string slots[2] = {"old", ""};
  int failure = 0;
  unsigned char activeSlot() { return active; }
  bool writeSlot(unsigned char slot, const char* value) {
    slots[slot] = failure == 1 ? "partial" : value;
    return failure != 1;
  }
  bool slotMatches(unsigned char slot, const char* value) { return failure != 2 && slots[slot] == value; }
  bool setActive(unsigned char slot) { if (failure == 3) return false; active = slot; return true; }
};

int main() {
  assert(busWakePlan(true, true).pins == ((1ULL << 21) | 1) && !busWakePlan(true, true).retry);
  assert(busWakePlan(false, true).pins == 1 && busWakePlan(false, true).retry);
  assert(busWakePlan(true, false).pins == (1ULL << 21) && busWakePlan(true, false).retry);
  assert(busWakePlan(false, false).pins == 0 && busWakePlan(false, false).retry);
  assert(validBusFields("33000736", "1", "33000733", "4"));
  assert(validBusFields("33000736", "", "33000733", ""));
  assert(!validBusFields("", "", "33000733", ""));
  assert(!validBusFields("12&limit=1", "", "33000733", ""));
  assert(!validBusFields("33000736", "bad\n", "33000733", ""));
  std::string longId(21, '1'), longPlatform(33, '1');
  assert(!validBusFields(longId.c_str(), "", "2", ""));
  assert(!validBusFields("1", longPlatform.c_str(), "2", ""));
  assert(busMode(0) == 0 && busMode(1) == 1 && busMode(-1) == 0 && busMode(42) == 0);
  assert(nextBusMode(0) == 1 && nextBusMode(1) == 0);
  assert(busPlatformMatches("", nullptr));
  assert(!busPlatformMatches("1", nullptr));
  assert(!busPlatformMatches("1", "2"));
  assert(busPlatformMatches("1", "1"));
  assert(busTimestamp("/Date(1735689600000+0100)/") == 1735689600);
  assert(busTimestamp("/Date(1735689600000)/") == 1735689600);
  assert(busTimestamp("/Date(123junk)/") == 0);
  assert(busTimestamp("/Date(999999999999999999999999)/") == 0);
  assert(busTimestamp(nullptr) == 0);
  for (int failure = 1; failure <= 3; ++failure) {
    Store store; store.failure = failure;
    assert(!stageBusSettings(store, "new"));
    assert(store.slots[store.active] == "old");
    store.failure = 0;
    assert(stageBusSettings(store, "new"));
    assert(store.slots[store.active] == "new");
  }
}
