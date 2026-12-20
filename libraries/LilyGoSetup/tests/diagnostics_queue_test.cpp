#include "../src/DiagnosticsQueue.h"
#include <cassert>
#include <cstring>

struct MemoryStore {
  unsigned char data[2][sizeof(DiagnosticState)]{};
  bool present[2]{};
  bool interrupt = false;
  bool read(int slot, void* dest, size_t size) {
    if (!present[slot]) return false;
    memcpy(dest, data[slot], size);
    return true;
  }
  bool write(int slot, const void* src, size_t size) {
    present[slot] = true;
    memcpy(data[slot], src, interrupt ? size / 2 : size);
    return !interrupt;
  }
};

int main() {
  MemoryStore store;
  DiagnosticsQueue<MemoryStore> queue(store);
  queue.load();
  assert(queue.begin("0123456789abcdef0123456789abcdef", DiagnosticApp::Dashboard, "1.0", "2.0"));
  for (unsigned i = 0; i < DIAGNOSTIC_CAPACITY + 2; ++i)
    assert(queue.record(DiagnosticType::AppReady, DiagnosticOutcome::Ok, DiagnosticCode::None, i, 0));
  DiagnosticEvent batch[DIAGNOSTIC_BATCH];
  assert(queue.peek(batch) == DIAGNOSTIC_BATCH);
  assert(batch[0].seq == 2 && queue.lost() == 2);
  assert(queue.ack(batch[DIAGNOSTIC_BATCH - 1]));
  store.interrupt = true;
  assert(!queue.record(DiagnosticType::Boot, DiagnosticOutcome::None, DiagnosticCode::None, 200, 0));
  store.interrupt = false;
  DiagnosticsQueue<MemoryStore> reboot(store);
  reboot.load();
  assert(reboot.peek(batch) == DIAGNOSTIC_BATCH);
  assert(batch[0].seq == DIAGNOSTIC_BATCH + 2);
  assert(reboot.begin("fedcba9876543210fedcba9876543210", DiagnosticApp::Updater, "bad secret", nullptr));
  assert(reboot.record(DiagnosticType::Boot, DiagnosticOutcome::None, DiagnosticCode::None, 1, 0));
  assert(reboot.ack(batch[DIAGNOSTIC_BATCH - 1]));
  size_t count = reboot.peek(batch);
  while (count == DIAGNOSTIC_BATCH) {
    assert(reboot.ack(batch[count - 1]));
    count = reboot.peek(batch);
  }
  assert(count && !strcmp(batch[count - 1].session, "fedcba9876543210fedcba9876543210"));
  assert(batch[count - 1].baseVersion[0] == 0 && batch[count - 1].appVersion[0] == 0);
  while (reboot.peek(batch)) assert(reboot.ack(batch[reboot.peek(batch) - 1]));
  assert(reboot.peek(batch) == 0);
}
