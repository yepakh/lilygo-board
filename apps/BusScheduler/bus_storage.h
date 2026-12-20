#pragma once
#include <Arduino.h>
#include <Preferences.h>
#include "bus_config.h"

// Keep manager settings separate from Dashboard and Wi-Fi preferences.
struct BusStore {
  Preferences& busPrefs;
  unsigned char activeSlot() { return busPrefs.getUChar("active", 0) == 1 ? 1 : 0; }
  const char* key(unsigned char slot) { return slot ? "settings1" : "settings0"; }
  bool writeSlot(unsigned char slot, const char* value) {
    return busPrefs.putString(key(slot), value) == strlen(value);
  }
  bool slotMatches(unsigned char slot, const char* value) {
    return busPrefs.getString(key(slot), "") == value;
  }
  bool setActive(unsigned char slot) {
    return busPrefs.putUChar("active", slot) == sizeof(unsigned char)
      && busPrefs.getUChar("active", 2) == slot;
  }
};

inline void loadBusSettings(BusSettings& settings) {
  Preferences busPrefs;
  if (!busPrefs.begin("busscheduler", false)) return;
  BusStore store{busPrefs};
  BusSettings candidate{};
  String saved = busPrefs.getString(store.key(store.activeSlot()), "");
  if (parseBusSettings(saved.c_str(), candidate)) settings = candidate;
  Preferences incoming;
  if (incoming.begin("fwconfig", true)) {
    String record = incoming.getString("config", "");
    incoming.end();
    if (parseBusSettings(record.c_str(), candidate)) {
      if (record == saved || stageBusSettings(store, record.c_str())) settings = candidate;
      else Serial.println("Could not save BusScheduler settings.");
    }
  }
  busPrefs.end();
}
