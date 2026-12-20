#pragma once
#include <stdint.h>

struct BusWakePlan {
  uint64_t pins;
  bool retry;
};
inline BusWakePlan busWakePlan(bool stationReleased, bool refreshReleased) {
  uint64_t pins = (stationReleased ? 1ULL << 21 : 0) | (refreshReleased ? 1ULL : 0);
  return {pins, !stationReleased || !refreshReleased};
}
