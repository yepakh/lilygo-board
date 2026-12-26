#include <cassert>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <DiagnosticRingStore.h>
#include "../daily_diagnostics.h"

// Exercise the real NVS ring algorithm with a Preferences-compatible store.
struct Preferences {
  static std::map<std::string, std::vector<uint8_t>> values;
  bool begin(const char*, bool) { return true; }
  void end() {}
  size_t getBytesLength(const char* key) { return values.count(key) ? values[key].size() : 0; }
  size_t getBytes(const char* key, void* dest, size_t size) {
    if (getBytesLength(key) != size) return 0;
    memcpy(dest, values[key].data(), size); return size;
  }
  size_t putBytes(const char* key, const void* src, size_t size) {
    auto bytes = static_cast<const uint8_t*>(src);
    values[key].assign(bytes, bytes + size); return size;
  }
  bool isKey(const char* key) { return values.count(key) != 0; }
  bool remove(const char* key) { return values.erase(key) != 0; }
};
std::map<std::string, std::vector<uint8_t>> Preferences::values;
using Store = DiagnosticRingStore<Preferences>;
using Queue = DiagnosticsQueue<Store>;

static int newest(Store& store, DiagnosticState& state) {
  DiagnosticState a{}, b{};
  bool va = store.read(0, &a, sizeof a) && a.crc == diagnosticCrc(a);
  bool vb = store.read(1, &b, sizeof b) && b.crc == diagnosticCrc(b);
  assert(va || vb);
  int slot = !va || (vb && int32_t(b.generation - a.generation) > 0) ? 1 : 0;
  state = slot ? b : a;
  return slot;
}
static void record(Queue& q, DiagnosticType type, uint32_t elapsed,
                   DiagnosticOutcome outcome = DiagnosticOutcome::None, DiagnosticCode code = DiagnosticCode::None) {
  assert(q.record(type, outcome, code, elapsed, 0));
}
// Older updater uses the original FIFO policy and the same NVS ring format.
static void legacyAppend(Store& store, DiagnosticType type, unsigned seq) {
  DiagnosticState next{}; int active = newest(store, next);
  if (next.count == DIAGNOSTIC_CAPACITY) {
    memmove(next.events, next.events + 1, (next.count - 1) * sizeof(DiagnosticEvent));
    --next.count; ++next.lost;
  }
  DiagnosticEvent& event = next.events[next.count++];
  memset(&event, 0, sizeof event);
  strcpy(event.session, "fedcba9876543210fedcba9876543210");
  event.app = DiagnosticApp::Updater; event.type = type; event.seq = seq;
  ++next.generation; next.crc = diagnosticCrc(next);
  assert(store.write(1 - active, &next, sizeof next));
}
static void verifyTrace(const decltype(Preferences::values)& saved, bool oldUpdater) {
  Preferences::values = saved;
  Store store;
  if (oldUpdater) {
    DiagnosticType types[] = {DiagnosticType::Boot, DiagnosticType::WifiStart, DiagnosticType::WifiEnd,
                              DiagnosticType::UpdaterSelect, DiagnosticType::UpdaterSelect, DiagnosticType::Handoff};
    for (unsigned i = 0; i < 6; ++i) legacyAppend(store, types[i], i);
  }
  Queue next(store); next.load();
  assert(next.begin("11111111111111111111111111111111", DiagnosticApp::Other, nullptr, "daily-1.2"));
  record(next, DiagnosticType::Boot, 0);
  record(next, DiagnosticType::WifiStart, 2); record(next, DiagnosticType::WifiEnd, 3, DiagnosticOutcome::Ok);
  DiagnosticState state{}; newest(store, state);
  bool clock = false, transit = false, weather = false;
  for (size_t i = 0; i < state.count; ++i) {
    const auto& e = state.events[i];
    if (e.app != DiagnosticApp::Other || strcmp(e.appVersion, "daily-1.2") || e.type != DiagnosticType::Stage) continue;
    clock |= e.code == DiagnosticCode::Storage && e.outcome == DiagnosticOutcome::Ok && e.elapsed == 100;
    transit |= e.code == DiagnosticCode::Network && e.outcome == DiagnosticOutcome::Error && e.elapsed == 200;
    weather |= e.code == DiagnosticCode::Http && e.outcome == DiagnosticOutcome::Ok && e.elapsed == 450;
  }
  assert(clock && transit && weather);
}

static void verifyParallelTrace(bool oldUpdater, bool parallel) {
  Preferences::values.clear();
  Store store; Queue queue(store); queue.load();
  assert(queue.begin("0123456789abcdef0123456789abcdef", DiagnosticApp::Other, nullptr, "daily-1.3"));
  record(queue, DiagnosticType::Boot, 0);
  record(queue, DiagnosticType::WifiStart, 2); record(queue, DiagnosticType::WifiEnd, 3, DiagnosticOutcome::Ok);
  record(queue, DiagnosticType::ClockStart, 4);
  record(queue, DiagnosticType::ClockEnd, 99, DiagnosticOutcome::Ok);
  record(queue, DiagnosticType::DisplayStart, 460); record(queue, DiagnosticType::DisplayEnd, 500, DiagnosticOutcome::Ok);
  record(queue, DiagnosticType::AppReady, 501, DiagnosticOutcome::Ok);
  DailyDetailBuffer details;
  details.add(dailySourceStartDetail(DailyClockSource::Rtc, parallel), DiagnosticOutcome::None, 100, 0);
  if (parallel) {
    details.add(DiagnosticDetail::WeatherEnd, DiagnosticOutcome::Ok, 180, 0);
    details.add(DiagnosticDetail::TransitEnd, DiagnosticOutcome::Error, 450, 0);
  } else {
    details.add(DiagnosticDetail::TransitEnd, DiagnosticOutcome::Error, 200, 0);
    details.add(DiagnosticDetail::WeatherEnd, DiagnosticOutcome::Ok, 450, 0);
  }
  details.flush([&](DiagnosticDetail detail, DiagnosticOutcome outcome, uint32_t elapsed, uint32_t wall) {
    assert(queue.record(DiagnosticType::Stage, outcome, diagnosticDetailCode(detail), elapsed, wall));
  });
  DiagnosticState state{}; newest(store, state);
  assert(state.count == DIAGNOSTIC_CAPACITY - 1 && state.lost == 0);
  if (oldUpdater) {
    DiagnosticType types[] = {DiagnosticType::Boot, DiagnosticType::WifiStart, DiagnosticType::WifiEnd,
                              DiagnosticType::UpdaterSelect, DiagnosticType::UpdaterSelect, DiagnosticType::Handoff};
    for (unsigned i = 0; i < 6; ++i) legacyAppend(store, types[i], i);
  }
  // The legacy updater and next boot can evict native pairs. The final three
  // markers retain both source durations and the clock source.
  Queue next(store); next.load();
  assert(next.begin("11111111111111111111111111111111", DiagnosticApp::Other, nullptr, "daily-1.3"));
  record(next, DiagnosticType::Boot, 0);
  record(next, DiagnosticType::WifiStart, 2); record(next, DiagnosticType::WifiEnd, 3, DiagnosticOutcome::Ok);
  newest(store, state);
  bool clockStart = false, clockEnd = false, displayStart = false, displayEnd = false;
  unsigned markers = 0;
  for (size_t i = 0; i < state.count; ++i) {
    const auto& e = state.events[i];
    if (strcmp(e.session, "0123456789abcdef0123456789abcdef")) continue;
    clockStart |= e.type == DiagnosticType::ClockStart && e.elapsed == 4;
    clockEnd |= e.type == DiagnosticType::ClockEnd && e.elapsed == 99 && e.code == DiagnosticCode::None;
    displayStart |= e.type == DiagnosticType::DisplayStart && e.elapsed == 460;
    displayEnd |= e.type == DiagnosticType::DisplayEnd && e.elapsed == 500;
    markers += e.type == DiagnosticType::Stage;
  }
  assert(markers == 3);
  if (!oldUpdater) assert(clockStart && clockEnd && displayStart && displayEnd);
  bool start = false, transit = false, weather = false;
  for (size_t i = 0; i < state.count; ++i) {
    const auto& e = state.events[i];
    if (strcmp(e.session, "0123456789abcdef0123456789abcdef") || e.type != DiagnosticType::Stage) continue;
    start |= e.elapsed == 100 && e.outcome == DiagnosticOutcome::None &&
             diagnosticDetailCode(dailySourceStartDetail(DailyClockSource::Rtc, parallel)) == e.code;
    transit |= e.code == DiagnosticCode::Network && e.outcome == DiagnosticOutcome::Error;
    weather |= e.code == DiagnosticCode::Http && e.outcome == DiagnosticOutcome::Ok;
  }
  assert(start && transit && weather);
}
int main() {
  assert(dailyClockDetail(DailyClockSource::Manager) == DiagnosticDetail::ClockManagerEnd);
  assert(dailyClockDetail(DailyClockSource::Rtc) == DiagnosticDetail::ClockRtc);
  assert(dailyClockDetail(DailyClockSource::Ntp) == DiagnosticDetail::ClockNtpEnd);
  assert(diagnosticDetailCode(DiagnosticDetail::WeatherOnlyStart) == DiagnosticCode::Verification);
  assert(diagnosticDetailCode(dailySourceStartDetail(DailyClockSource::Manager, true)) == DiagnosticCode::None);
  assert(diagnosticDetailCode(dailySourceStartDetail(DailyClockSource::Rtc, true)) == DiagnosticCode::Storage);
  assert(diagnosticDetailCode(dailySourceStartDetail(DailyClockSource::Ntp, true)) == DiagnosticCode::Timeout);
  assert(diagnosticDetailCode(dailySourceStartDetail(DailyClockSource::Manager, false)) == DiagnosticCode::Other);
  assert(diagnosticDetailCode(dailySourceStartDetail(DailyClockSource::Rtc, false)) == DiagnosticCode::Network);
  assert(diagnosticDetailCode(dailySourceStartDetail(DailyClockSource::Ntp, false)) == DiagnosticCode::Http);
  Store store; Queue queue(store); queue.load();
  assert(queue.begin("0123456789abcdef0123456789abcdef", DiagnosticApp::Other, nullptr, "daily-1.2"));
  record(queue, DiagnosticType::Boot, 0);
  record(queue, DiagnosticType::WifiStart, 2); record(queue, DiagnosticType::WifiEnd, 3, DiagnosticOutcome::Ok);
  record(queue, DiagnosticType::ClockStart, 4); record(queue, DiagnosticType::ClockEnd, 99, DiagnosticOutcome::Ok);
  record(queue, DiagnosticType::DisplayStart, 460); record(queue, DiagnosticType::DisplayEnd, 500, DiagnosticOutcome::Ok);
  record(queue, DiagnosticType::AppReady, 501, DiagnosticOutcome::Ok);
  record(queue, DiagnosticType::Stage, 502, DiagnosticOutcome::Ok, DiagnosticCode::Other);
  DailyDetailBuffer details;
  details.add(DiagnosticDetail::ClockRtc, DiagnosticOutcome::Ok, 100, 0);
  details.add(DiagnosticDetail::TransitEnd, DiagnosticOutcome::Error, 200, 0);
  details.add(DiagnosticDetail::WeatherEnd, DiagnosticOutcome::Ok, 450, 0);
  details.flush([&](DiagnosticDetail detail, DiagnosticOutcome outcome, uint32_t elapsed, uint32_t wall) {
    assert(queue.record(DiagnosticType::Stage, outcome, diagnosticDetailCode(detail), elapsed, wall));
  });
  assert(details.count == 0);
  const auto saved = Preferences::values;
  verifyTrace(saved, false);
  verifyTrace(saved, true);
  for (bool oldUpdater : {false, true})
    for (bool parallel : {false, true}) verifyParallelTrace(oldUpdater, parallel);
}
