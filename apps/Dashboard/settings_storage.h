#pragma once

// A staged record is invisible until the active slot is switched.
template <typename Store>
bool stageDashboardSettings(Store& store, const char* record) {
  const unsigned char target = store.activeSlot() == 0 ? 1 : 0;
  if (!store.writeSlot(target, record)) return false;
  if (!store.slotMatches(target, record)) return false;
  return store.setActive(target);
}
