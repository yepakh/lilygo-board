#pragma once
#include <stddef.h>

// Decode HTTP chunk framing without buffering the body. Limits apply to the
// decoded payload, chunk headers, and the raw stream in DailyReader.
struct DailyChunkDecoder {
  size_t remaining = 0, decoded = 0;
  bool delimiter = false, done = false;
  template<class Raw>
  int read(Raw raw, size_t limit) {
    if (done || decoded >= limit) return -1;
    if (!remaining) {
      if (delimiter && (raw() != '\r' || raw() != '\n')) { done = true; return -1; }
      size_t size = 0;
      bool digit = false, extension = false, complete = false;
      for (int i = 0; i < 128; ++i) {
        int c = raw();
        if (c == '\r') {
          complete = raw() == '\n' && digit;
          break;
        }
        if (extension) {
          if (c < 32 || c > 126) break;
          continue;
        }
        if (c == ';' && digit) { extension = true; continue; }
        int value = c >= '0' && c <= '9' ? c-'0' :
                    c >= 'a' && c <= 'f' ? c-'a'+10 :
                    c >= 'A' && c <= 'F' ? c-'A'+10 : -1;
        if (value < 0 || size_t(value) > limit || size > (limit - size_t(value)) / 16) break;
        size = size * 16 + size_t(value);
        digit = true;
      }
      if (!complete || !size || size > limit - decoded) { done = true; return -1; }
      remaining = size;
      delimiter = true;
    }
    int c = raw();
    if (c < 0) { done = true; return -1; }
    --remaining; ++decoded;
    return c;
  }
};
