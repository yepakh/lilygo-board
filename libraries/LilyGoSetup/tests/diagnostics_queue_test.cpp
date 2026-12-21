#include "../src/DiagnosticsQueue.h"
#include "../src/DiagnosticRingStore.h"
#include <cassert>
#include <cstring>
#include <map>
#include <string>
#include <vector>

static_assert(static_cast<int>(DiagnosticType::Stage) == 18, "Stored event types must remain compatible");
static_assert(static_cast<int>(DiagnosticCode::Other) == 8, "Stored codes must remain compatible");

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

void testDailyMarkersInLegacyQueue() {
  MemoryStore store;
  DiagnosticsQueue<MemoryStore> oldQueue(store);
  oldQueue.load();
  assert(oldQueue.begin("0123456789abcdef0123456789abcdef", DiagnosticApp::Other, "1", "daily-1.2"));
  const DiagnosticDetail details[] = {DiagnosticDetail::TransitStart, DiagnosticDetail::TransitEnd,
    DiagnosticDetail::WeatherStart, DiagnosticDetail::WeatherEnd, DiagnosticDetail::ClockManagerEnd,
    DiagnosticDetail::ClockRtc, DiagnosticDetail::ClockNtpEnd};
  for (auto detail : details)
    assert(oldQueue.record(DiagnosticType::Stage, DiagnosticOutcome::Ok, diagnosticDetailCode(detail), 10, 0));
  DiagnosticsQueue<MemoryStore> reboot(store);
  reboot.load();
  DiagnosticEvent batch[DIAGNOSTIC_BATCH];
  assert(reboot.peek(batch) == 7);
  for (unsigned i = 0; i < 7; ++i) {
    assert(batch[i].type == DiagnosticType::Stage && batch[i].code == diagnosticDetailCode(details[i]));
    assert(!strcmp(batch[i].appVersion, "daily-1.2"));
  }
  assert(reboot.ack(batch[6]));
}

// Model NVS keys and interruption at either the event or header write.
struct FakePreferences {
  static std::map<std::string, std::vector<uint8_t>> values;
  static int writes, failAt, reserved;
  // Four usable 126-entry pages, leaving one NVS page for compaction.
  static size_t entries(size_t bytes) { return 2 + (bytes + 31) / 32; }
  bool begin(const char*, bool) { return true; }
  void end() {}
  size_t getBytesLength(const char* key) {
    auto it = values.find(key);
    return it == values.end() ? 0 : it->second.size();
  }
  bool isKey(const char* key) { return values.count(key) != 0; }
  bool remove(const char* key) { return values.erase(key) != 0; }
  size_t getBytes(const char* key, void* dest, size_t size) {
    auto it = values.find(key);
    if (it == values.end() || it->second.size() != size) return 0;
    auto& value = it->second;
    memcpy(dest, value.data(), size);
    return size;
  }
  size_t putBytes(const char* key, const void* src, size_t size) {
    size_t used = reserved;
    for (const auto& entry : values) used += entries(entry.second.size());
    if (used + entries(size) > 4 * 126) return 0;
    auto& value = values[key];
    const auto* bytes = static_cast<const uint8_t*>(src);
    bool fail = ++writes == failAt;
    value.assign(bytes, bytes + (fail ? size / 2 : size));
    return fail ? 0 : size;
  }
};
std::map<std::string, std::vector<uint8_t>> FakePreferences::values;
int FakePreferences::writes = 0;
int FakePreferences::failAt = 0;
int FakePreferences::reserved = 0;

void testRing() {
  DiagnosticRingStore<FakePreferences> store;
  DiagnosticsQueue<DiagnosticRingStore<FakePreferences>> queue(store);
  queue.load();
  assert(queue.begin("0123456789abcdef0123456789abcdef", DiagnosticApp::Dashboard, nullptr, "1"));
  for (unsigned i = 0; i < DIAGNOSTIC_CAPACITY + 4; ++i)
    assert(queue.record(DiagnosticType::Boot, DiagnosticOutcome::None, DiagnosticCode::None, i, 0));
  DiagnosticEvent batch[DIAGNOSTIC_BATCH];
  assert(queue.peek(batch) == DIAGNOSTIC_BATCH && batch[0].seq == 4);
  auto saved = FakePreferences::values;
  for (int failure = 1; failure <= 2; ++failure) {
    FakePreferences::values = saved;
    FakePreferences::failAt = FakePreferences::writes + failure;
    DiagnosticsQueue<DiagnosticRingStore<FakePreferences>> attempt(store);
    attempt.load();
    assert(attempt.begin("fedcba9876543210fedcba9876543210", DiagnosticApp::Updater, nullptr, nullptr));
    assert(!attempt.record(DiagnosticType::Boot, DiagnosticOutcome::None, DiagnosticCode::None, 1, 0));
    DiagnosticsQueue<DiagnosticRingStore<FakePreferences>> recovered(store);
    recovered.load();
    assert(recovered.peek(batch) == DIAGNOSTIC_BATCH && batch[0].seq == 4);
    assert(recovered.lost() == 4);
  }
  FakePreferences::values = saved;
  FakePreferences::failAt = FakePreferences::writes + 2;
  {
    DiagnosticsQueue<DiagnosticRingStore<FakePreferences>> interruptedAck(store);
    interruptedAck.load();
    assert(interruptedAck.peek(batch) == DIAGNOSTIC_BATCH);
    assert(interruptedAck.ack(batch[DIAGNOSTIC_BATCH - 1]));
    DiagnosticsQueue<DiagnosticRingStore<FakePreferences>> reboot(store);
    reboot.load();
    assert(reboot.peek(batch) == DIAGNOSTIC_CAPACITY - DIAGNOSTIC_BATCH &&
           batch[0].seq == 4 + DIAGNOSTIC_BATCH);
  }
  FakePreferences::values = saved;
  FakePreferences::failAt = 0;
  DiagnosticsQueue<DiagnosticRingStore<FakePreferences>> recovered(store);
  recovered.load();
  assert(recovered.peek(batch) == DIAGNOSTIC_BATCH);
  assert(recovered.ack(batch[DIAGNOSTIC_BATCH - 1]));
  size_t eventKeys = 0;
  for (const auto& entry : FakePreferences::values) if (entry.first[0] == 'e') ++eventKeys;
  assert(eventKeys == DIAGNOSTIC_CAPACITY - DIAGNOSTIC_BATCH);
  DiagnosticsQueue<DiagnosticRingStore<FakePreferences>> afterAck(store);
  afterAck.load();
  assert(afterAck.peek(batch) == DIAGNOSTIC_CAPACITY - DIAGNOSTIC_BATCH &&
         batch[0].seq == 4 + DIAGNOSTIC_BATCH);
}

void testSharedCapacity() {
  FakePreferences::values.clear();
  FakePreferences::reserved = 80; // Other settings and NVS bookkeeping.
  DiagnosticRingStore<FakePreferences> store;
  DiagnosticsQueue<DiagnosticRingStore<FakePreferences>> queue(store);
  queue.load();
  assert(queue.begin("0123456789abcdef0123456789abcdef", DiagnosticApp::Dashboard, "1", "1"));
  for (unsigned i = 0; i < DIAGNOSTIC_CAPACITY; ++i)
    assert(queue.record(DiagnosticType::Boot, DiagnosticOutcome::None, DiagnosticCode::None, i, 0));
  // The maximum application journal and configuration must still fit.
  FakePreferences prefs;
  uint8_t journal[4128]{}, config[2049]{};
  assert(prefs.putBytes("pending", journal, sizeof journal) == sizeof journal);
  assert(prefs.putBytes("fwconfig", config, sizeof config) == sizeof config);
  // Preferences must allocate the replacement before releasing the old value.
  memset(config, 1, sizeof config);
  assert(prefs.putBytes("fwconfig", config, sizeof config) == sizeof config);
  DiagnosticEvent batch[DIAGNOSTIC_BATCH];
  for (unsigned cycle = 0; cycle < 100; ++cycle) {
    size_t count = queue.peek(batch);
    assert(count && queue.ack(batch[count - 1]));
    for (unsigned i = 0; i < DIAGNOSTIC_BATCH + 1; ++i)
      assert(queue.record(DiagnosticType::Boot, DiagnosticOutcome::None, DiagnosticCode::None, i, 0));
  }
  FakePreferences::values.clear();
  FakePreferences::reserved = 0;
}

int main() {
  testDailyMarkersInLegacyQueue();
  testRing();
  testSharedCapacity();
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
  assert(reboot.peek(batch) == DIAGNOSTIC_CAPACITY - DIAGNOSTIC_BATCH);
  assert(batch[0].seq == DIAGNOSTIC_BATCH + 2);
  assert(reboot.begin("fedcba9876543210fedcba9876543210", DiagnosticApp::Updater, "bad secret", nullptr));
  assert(reboot.record(DiagnosticType::Boot, DiagnosticOutcome::None, DiagnosticCode::None, 1, 0));
  assert(reboot.ack(batch[DIAGNOSTIC_CAPACITY - DIAGNOSTIC_BATCH - 1]));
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
