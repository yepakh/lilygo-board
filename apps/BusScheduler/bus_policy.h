#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// IDs go into a URL. Platform names are only compared with API values.
inline bool validBusId(const char* value) {
  if (!value || !*value || strlen(value) > 20) return false;
  for (const char* p = value; *p; ++p) if (*p < '0' || *p > '9') return false;
  return true;
}
inline bool validBusPlatform(const char* value) {
  if (!value || strlen(value) > 32) return false;
  for (const unsigned char* p = reinterpret_cast<const unsigned char*>(value); *p; ++p)
    if (*p < 32 || *p == 127) return false;
  return true;
}
inline bool validBusFields(const char* a, const char* pa, const char* b, const char* pb) {
  return validBusId(a) && validBusId(b) && validBusPlatform(pa) && validBusPlatform(pb);
}
inline int busMode(int stored) { return stored == 1 ? 1 : 0; }
inline int nextBusMode(int current) { return busMode(current) ^ 1; }
inline bool busPlatformMatches(const char* filter, const char* platform) {
  return filter && (!*filter || (platform && !strcmp(filter, platform)));
}

// VVO timestamps are /Date(milliseconds[+/-offset])/.
inline int64_t busTimestamp(const char* value) {
  if (!value || strncmp(value, "/Date(", 6)) return 0;
  const char* p = value + 6;
  if (*p < '0' || *p > '9') return 0;
  uint64_t ms = 0;
  while (*p >= '0' && *p <= '9') {
    unsigned digit = *p++ - '0';
    if (ms > (2147483647000ULL - digit) / 10) return 0;
    ms = ms * 10 + digit;
  }
  if (*p == '+' || *p == '-') {
    ++p;
    for (int i = 0; i < 4; ++i) {
      if (*p < '0' || *p > '9') return 0;
      ++p;
    }
  }
  if (strcmp(p, ")/") || ms < 1000) return 0;
  return ms / 1000;
}

// A failed write or verification leaves the previous slot active.
template <typename Store>
bool stageBusSettings(Store& store, const char* record) {
  unsigned char target = store.activeSlot() == 0 ? 1 : 0;
  return store.writeSlot(target, record) && store.slotMatches(target, record)
      && store.setActive(target);
}

inline void copyBusLabel(char* target, size_t capacity, const char* source) {
  if (!capacity) return;
  if (!source) source = "";
  size_t written = 0;
  const unsigned char* p = reinterpret_cast<const unsigned char*>(source);
  while (*p && written + 1 < capacity) {
    unsigned char lead = *p;
    size_t bytes = lead < 0x80 ? 1 : lead >= 0xC2 && lead <= 0xDF ? 2
      : lead >= 0xE0 && lead <= 0xEF ? 3 : lead >= 0xF0 && lead <= 0xF4 ? 4 : 0;
    bool valid = bytes != 0;
    for (size_t i = 1; valid && i < bytes; ++i)
      valid = p[i] >= 0x80 && p[i] <= 0xBF;
    if (valid && bytes >= 3)
      valid = !(lead == 0xE0 && p[1] < 0xA0) && !(lead == 0xED && p[1] >= 0xA0)
        && !(lead == 0xF0 && p[1] < 0x90) && !(lead == 0xF4 && p[1] >= 0x90);
    if (!valid || (bytes == 1 && (lead < 32 || lead == 127))) {
      target[written++] = '?';
      ++p;
      continue;
    }
    if (written + bytes >= capacity) break;
    memcpy(target + written, p, bytes);
    written += bytes;
    p += bytes;
  }
  target[written] = 0;
}

// Trim complete UTF-8 characters only when a measured line exceeds the panel.
template <typename Measure>
void fitBusText(char* text, int maxWidth, Measure measure) {
  while (*text) {
    int width = measure(text);
    if (width > 0 && width <= maxWidth) return;
    size_t end = strlen(text) - 1;
    while (end && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) --end;
    text[end] = 0;
  }
}
