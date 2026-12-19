#pragma once

#include <math.h>
#include <stdlib.h>
#include <string.h>

// Validate every field before changing any saved Dashboard setting.
inline bool validDashboardConfig(const char* const (&values)[6]) {
  for (const char* value : values) {
    if (!value || !*value || strlen(value) > 100) return false;
  }
  char* end = nullptr;
  double latitude = strtod(values[0], &end);
  if (end == values[0] || *end || !isfinite(latitude) || latitude < -90 || latitude > 90) return false;
  double longitude = strtod(values[1], &end);
  if (end == values[1] || *end || !isfinite(longitude) || longitude < -180 || longitude > 180) return false;
  return true;
}
