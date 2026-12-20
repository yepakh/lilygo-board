#pragma once
#include "DiagnosticsQueue.h"
#include <stdio.h>

// Each NVS event is written once into the spare ring position. The header is
// published last, so an interrupted write leaves the previous header usable.
template<class Storage> struct DiagnosticRingStore {
  struct Header { uint32_t magic, generation, count, lost, crc, head; };
  static constexpr unsigned positions = DIAGNOSTIC_CAPACITY + 1;
  static void key(char out[5], unsigned position) { snprintf(out, 5, "e%02u", position); }
  static bool get(Storage& p, const char* keyName, void* dest, size_t size) {
    return p.getBytesLength(keyName) == size && p.getBytes(keyName, dest, size) == size;
  }
  static bool put(Storage& p, const char* keyName, const void* src, size_t size) {
    return p.putBytes(keyName, src, size) == size;
  }
  bool read(int slot, void* dest, size_t size) {
    if (size != sizeof(DiagnosticState)) return false;
    Storage p;
    if (!p.begin("boarddiag", true)) return false;
    Header h{};
    bool ok = get(p, slot ? "h1" : "h0", &h, sizeof h) && h.count <= DIAGNOSTIC_CAPACITY &&
              h.head < positions;
    auto& state = *static_cast<DiagnosticState*>(dest);
    if (ok) {
      memset(&state, 0, sizeof state);
      state.magic = h.magic; state.generation = h.generation; state.count = h.count;
      state.lost = h.lost; state.crc = h.crc;
      for (unsigned i = 0; ok && i < h.count; ++i) {
        char name[5]; key(name, (h.head + i) % positions);
        ok = get(p, name, &state.events[i], sizeof(DiagnosticEvent));
      }
    }
    p.end();
    return ok;
  }
  bool write(int slot, const void* src, size_t size) {
    if (size != sizeof(DiagnosticState)) return false;
    const auto& state = *static_cast<const DiagnosticState*>(src);
    Storage p;
    if (!p.begin("boarddiag", false)) return false;
    Header old{};
    bool hasOld = get(p, slot ? "h0" : "h1", &old, sizeof old) &&
                  old.generation == state.generation - 1 && old.count <= DIAGNOSTIC_CAPACITY &&
                  old.head < positions;
    if (!hasOld && state.generation != 1) { p.end(); return false; }
    unsigned head = hasOld ? old.head : 0, oldCount = hasOld ? old.count : 0;
    unsigned shift = 0;
    if (!state.count) shift = oldCount;
    else if (oldCount) {
      DiagnosticEvent candidate{};
      for (; shift < oldCount; ++shift) {
        char name[5]; key(name, (head + shift) % positions);
        if (!get(p, name, &candidate, sizeof candidate)) { p.end(); return false; }
        if (candidate.seq == state.events[0].seq &&
            !strcmp(candidate.session, state.events[0].session)) break;
      }
    }
    unsigned shared = oldCount - shift;
    if (shared > state.count) { p.end(); return false; }
    head = (head + shift) % positions;
    if (state.count > shared + 1) { p.end(); return false; }
    if (state.count == shared + 1) {
      char name[5]; key(name, (head + shared) % positions);
      DiagnosticEvent check{};
      const auto& event = state.events[shared];
      if (!put(p, name, &event, sizeof event) || !get(p, name, &check, sizeof check) ||
          memcmp(&event, &check, sizeof event)) { p.end(); return false; }
    }
    Header h{state.magic, state.generation, state.count, state.lost, state.crc, head}, check{};
    const char* header = slot ? "h1" : "h0";
    bool ok = put(p, header, &h, sizeof h) && get(p, header, &check, sizeof check) &&
              !memcmp(&h, &check, sizeof h);
    if (ok && shift && state.count == shared) {
      // An acknowledgement releases a prefix. Mirror the new header before
      // deleting keys still referenced by the previous recovery header.
      const char* mirror = slot ? "h0" : "h1";
      if (put(p, mirror, &h, sizeof h) && get(p, mirror, &check, sizeof check) &&
          !memcmp(&h, &check, sizeof h)) {
        for (unsigned position = 0; position < positions; ++position) {
          if ((position + positions - head) % positions < state.count) continue;
          char name[5]; key(name, position);
          if (p.isKey(name)) p.remove(name);
        }
      }
    }
    p.end();
    return ok;
  }
};
