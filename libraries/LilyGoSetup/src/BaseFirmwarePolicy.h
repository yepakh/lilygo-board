#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#ifndef __cplusplus
#include <stdbool.h>
#endif

// Shared by the bootloader and updater. All fields have a fixed flash layout.
#define BASE_STATE_OFFSET 0xC10000U
#define BASE_STATE_SECTOR 0x1000U
#define BASE_STATE_MAGIC 0x4C474231U
#define BASE_VERSION_BYTES 48
#define BASE_IMAGE_MARKER "LILYGO_BASE_FW_V1"
#define BASE_BOOTSTRAP_VERSION "bootstrap"

enum { BASE_IDLE, BASE_PENDING, BASE_TRIAL };
enum { BASE_NO_NOTICE, BASE_SUCCESS, BASE_ROLLBACK };

typedef struct {
  uint32_t magic, sequence, phase, confirmed_slot, candidate_slot, notice;
  uint32_t selection[2], rejected[2];
  char confirmed_version[BASE_VERSION_BYTES], candidate_version[BASE_VERSION_BYTES];
  uint8_t confirmed_hash[32], candidate_hash[32], rejected_hash[32];
  uint32_t checksum;
} BaseState;

static inline uint32_t baseChecksum(const BaseState* state) {
  const uint8_t* bytes = (const uint8_t*)state;
  uint32_t crc = 0xffffffffU;
  for (size_t i = 0; i < offsetof(BaseState, checksum); ++i) {
    crc ^= bytes[i];
    for (unsigned bit = 0; bit < 8; ++bit)
      crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
  }
  return ~crc;
}

static inline void baseSeal(BaseState* state) { state->checksum = baseChecksum(state); }
static inline bool baseSequenceNewer(uint32_t a, uint32_t b) { return (int32_t)(a - b) > 0; }
static inline bool baseRecordValid(const BaseState* state) {
  return state->magic == BASE_STATE_MAGIC && state->phase <= BASE_TRIAL &&
      state->confirmed_slot < 2 && state->candidate_slot < 2 && state->notice <= BASE_ROLLBACK &&
      (state->phase == BASE_IDLE || state->candidate_slot != state->confirmed_slot) &&
      state->confirmed_version[BASE_VERSION_BYTES - 1] == 0 &&
      state->candidate_version[BASE_VERSION_BYTES - 1] == 0 && state->checksum == baseChecksum(state);
}
static inline int baseNewestRecord(const BaseState records[2], const bool valid[2]) {
  if (!valid[0]) return valid[1] ? 1 : -1;
  if (!valid[1]) return 0;
  return baseSequenceNewer(records[1].sequence, records[0].sequence) ? 1 : 0;
}
static inline BaseState baseInitialState() {
  BaseState state;
  memset(&state, 0, sizeof state);
  state.magic = BASE_STATE_MAGIC;
  memcpy(state.confirmed_version, BASE_BOOTSTRAP_VERSION, sizeof BASE_BOOTSTRAP_VERSION);
  state.candidate_slot = 1;
  baseSeal(&state);
  return state;
}
static inline void baseSetId(uint32_t out[2], uint64_t id) {
  out[0] = (uint32_t)id;
  out[1] = (uint32_t)(id >> 32);
}
static inline bool baseSameId(const uint32_t stored[2], uint64_t id) {
  return stored[0] == (uint32_t)id && stored[1] == (uint32_t)(id >> 32);
}
static inline bool baseMayInstall(const BaseState* state, uint64_t id, const char* version, const uint8_t hash[32]) {
  return id && version && *version && state->phase == BASE_IDLE &&
      (memcmp(state->confirmed_hash, hash, 32) != 0 || strcmp(state->confirmed_version, version) != 0) &&
      !(baseSameId(state->rejected, id) && memcmp(state->rejected_hash, hash, 32) == 0);
}
static inline bool baseStage(BaseState* state, uint64_t id, const char* version, const uint8_t hash[32]) {
  if (!baseMayInstall(state, id, version, hash) || strlen(version) >= BASE_VERSION_BYTES) return false;
  state->candidate_slot = 1 - state->confirmed_slot;
  memset(state->candidate_version, 0, sizeof state->candidate_version);
  memcpy(state->candidate_version, version, strlen(version));
  memcpy(state->candidate_hash, hash, 32);
  baseSetId(state->selection, id);
  state->phase = BASE_PENDING;
  state->notice = BASE_NO_NOTICE;
  return true;
}

// Persist the transition before booting the returned slot. A reset during a
// trial rejects that selection and returns to the last confirmed updater.
static inline int baseBoot(BaseState* state) {
  if (state->phase == BASE_PENDING) {
    state->phase = BASE_TRIAL;
    return (int)state->candidate_slot;
  }
  if (state->phase == BASE_TRIAL) {
    memcpy(state->rejected, state->selection, sizeof state->rejected);
    memcpy(state->rejected_hash, state->candidate_hash, 32);
    state->phase = BASE_IDLE;
    state->notice = BASE_ROLLBACK;
  }
  return (int)state->confirmed_slot;
}
static inline bool baseConfirm(BaseState* state, int running_slot) {
  if (state->phase != BASE_TRIAL || running_slot != (int)state->candidate_slot) return false;
  state->confirmed_slot = state->candidate_slot;
  memcpy(state->confirmed_version, state->candidate_version, sizeof state->confirmed_version);
  memcpy(state->confirmed_hash, state->candidate_hash, 32);
  state->phase = BASE_IDLE;
  state->notice = BASE_SUCCESS;
  memset(state->rejected, 0, sizeof state->rejected);
  memset(state->rejected_hash, 0, sizeof state->rejected_hash);
  return true;
}
