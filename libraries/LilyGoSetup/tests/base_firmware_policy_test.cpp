#include <cassert>
#include <cstring>
#include "../src/BaseFirmwarePolicy.h"

int main() {
  BaseState state = baseInitialState();
  assert(state.confirmed_slot == 0 && std::strcmp(state.confirmed_version, "bootstrap") == 0);
  assert(baseRecordValid(&state));
  uint8_t hash[32] = {1};
  assert(baseStage(&state, 7, "1.0", hash));
  assert(state.phase == BASE_PENDING && state.candidate_slot == 1);
  assert(baseBoot(&state) == 1 && state.phase == BASE_TRIAL);
  // A reset before confirmation returns to the previous updater and rejects only this selection.
  assert(baseBoot(&state) == 0 && state.phase == BASE_IDLE && state.notice == BASE_ROLLBACK);
  assert(!baseMayInstall(&state, 7, "1.0", hash));
  assert(baseMayInstall(&state, 8, "1.0", hash));
  assert(baseStage(&state, 8, "1.0", hash));
  assert(baseBoot(&state) == 1);
  assert(!baseConfirm(&state, 0));
  assert(baseConfirm(&state, 1));
  assert(state.confirmed_slot == 1 && state.notice == BASE_SUCCESS);
  assert(!baseMayInstall(&state, 9, "1.0", hash));
  // The same bytes assigned a new release label must report the new version.
  assert(baseMayInstall(&state, 9, "1.1", hash));
  BaseState alias = state;
  assert(baseStage(&alias, 9, "1.1", hash));
  assert(baseBoot(&alias) == 0 && baseConfirm(&alias, 0));
  assert(!std::strcmp(alias.confirmed_version, "1.1"));
  uint8_t older[32] = {2};
  assert(baseStage(&state, 10, "0.9", older) && state.candidate_slot == 0);
  assert(baseBoot(&state) == 0 && baseConfirm(&state, 0));
  assert(std::strcmp(state.confirmed_version, "0.9") == 0);
  baseSeal(&state);
  assert(baseRecordValid(&state));
  state.confirmed_version[0] ^= 1;
  assert(!baseRecordValid(&state));
  assert(baseSequenceNewer(0, 0xffffffffU));
  assert(!baseSequenceNewer(0xffffffffU, 0));

  // Every interrupted byte of the alternate sector leaves the old record usable.
  BaseState records[2] = {baseInitialState(), baseInitialState()};
  BaseState next = records[0];
  assert(baseStage(&next, 20, "3", hash));
  next.sequence = 1;
  baseSeal(&next);
  for (size_t n = 0; n < sizeof next; ++n) {
    std::memset(&records[1], 0xff, sizeof next);
    std::memcpy(&records[1], &next, n);
    bool valid[2] = {baseRecordValid(&records[0]), baseRecordValid(&records[1])};
    assert(baseNewestRecord(records, valid) == 0);
  }
  records[1] = next;
  bool valid[2] = {true, true};
  assert(baseNewestRecord(records, valid) == 1);
}
