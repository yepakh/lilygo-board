#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Fixed records keep the queue independent of Wi-Fi, JSON and the ESP runtime.
constexpr size_t DIAGNOSTIC_CAPACITY = 12;
constexpr size_t DIAGNOSTIC_BATCH = 8;
enum class DiagnosticApp : uint8_t { Updater, Dashboard, BusScheduler, Other };
enum class DiagnosticType : uint8_t {
  Boot, UpdaterSelect, DownloadStart, DownloadEnd, VerifyStart, VerifyEnd,
  TrialStart, Confirm, Rollback, Handoff, AppStart, AppReady, DisplayStart,
  DisplayEnd, WifiStart, WifiEnd, ClockStart, ClockEnd, Stage
};
enum class DiagnosticOutcome : uint8_t { None, Ok, Error };
enum class DiagnosticCode : uint8_t {
  None, Timeout, Network, Storage, Invalid, Verification, Http, Unavailable, Other
};
enum class DiagnosticReset : uint8_t { Unknown, PowerOn, Software, DeepSleep, Brownout, Watchdog, Panic };
enum class DiagnosticWake : uint8_t { None, Button, Timer, Other };

// Daily stores details in existing Stage records so older updaters can read
// the same NVS queue. The manager decodes these markers by app version.
enum class DiagnosticDetail { TransitEnd, WeatherEnd, ClockManagerEnd, ClockRtc, ClockNtpEnd,
                              TransitStart, WeatherStart, ParallelManagerStart, ParallelRtcStart,
                              ParallelNtpStart, SerialManagerStart, SerialRtcStart, SerialNtpStart, WeatherOnlyStart };
inline DiagnosticCode diagnosticDetailCode(DiagnosticDetail detail) {
  switch (detail) {
    case DiagnosticDetail::TransitEnd: return DiagnosticCode::Network;
    case DiagnosticDetail::WeatherEnd: return DiagnosticCode::Http;
    case DiagnosticDetail::ClockManagerEnd: return DiagnosticCode::Invalid;
    case DiagnosticDetail::ClockRtc: return DiagnosticCode::Storage;
    case DiagnosticDetail::TransitStart: return DiagnosticCode::None;
    case DiagnosticDetail::WeatherStart: return DiagnosticCode::Other;
    case DiagnosticDetail::WeatherOnlyStart: return DiagnosticCode::Verification;
    case DiagnosticDetail::ParallelManagerStart: return DiagnosticCode::None;
    case DiagnosticDetail::ParallelRtcStart: return DiagnosticCode::Storage;
    case DiagnosticDetail::ParallelNtpStart: return DiagnosticCode::Timeout;
    case DiagnosticDetail::SerialManagerStart: return DiagnosticCode::Other;
    case DiagnosticDetail::SerialRtcStart: return DiagnosticCode::Network;
    case DiagnosticDetail::SerialNtpStart: return DiagnosticCode::Http;
    default: return DiagnosticCode::Timeout;
  }
}

struct DiagnosticEvent {
  char session[33], baseVersion[48], appVersion[48];
  uint32_t seq, elapsed, wall, lost;
  DiagnosticApp app;
  DiagnosticType type;
  DiagnosticOutcome outcome;
  DiagnosticCode code;
  DiagnosticReset reset;
  DiagnosticWake wake;
};
struct DiagnosticState {
  uint32_t magic, generation, count, lost;
  DiagnosticEvent events[DIAGNOSTIC_CAPACITY];
  uint32_t crc;
};

inline uint32_t diagnosticCrc(const DiagnosticState& state) {
  const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&state);
  uint32_t crc = 2166136261UL;
  for (size_t i = 0; i < offsetof(DiagnosticState, crc); ++i) crc = (crc ^ bytes[i]) * 16777619UL;
  return crc;
}
inline uint32_t diagnosticAdd(uint32_t a, uint32_t b) {
  return UINT32_MAX - a < b ? UINT32_MAX : a + b;
}
inline bool diagnosticVersion(char dest[48], const char* value) {
  dest[0] = 0;
  if (!value || !*value || strlen(value) >= 48) return false;
  for (size_t i = 0; value[i]; ++i) {
    char c = value[i];
    bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    if (!alnum && (!i || (c != '.' && c != '_' && c != '+' && c != '-'))) return false;
  }
  strcpy(dest, value);
  return true;
}
inline bool diagnosticSession(const char* value) {
  if (!value || strlen(value) != 32) return false;
  for (size_t i = 0; i < 32; ++i)
    if (!((value[i] >= '0' && value[i] <= '9') || (value[i] >= 'a' && value[i] <= 'f'))) return false;
  return true;
}

template<class Store> class DiagnosticsQueue {
  static constexpr uint32_t magic = 0x4c474451;
  Store& store;
  // Keep snapshots out of the small Arduino task stack.
  DiagnosticState current{}, next{}, check{};
  DiagnosticEvent identity{};
  uint32_t sequence = 0, failed = 0;
  int active = -1;

  bool valid(const DiagnosticState& s) const {
    return s.magic == magic && s.count <= DIAGNOSTIC_CAPACITY && s.crc == diagnosticCrc(s);
  }
  bool commit() {
    next.magic = magic;
    next.generation = current.generation + 1;
    next.crc = diagnosticCrc(next);
    int slot = active == 0 ? 1 : 0;
    // The store verifies its atomic write before publishing the new slot.
    if (!store.write(slot, &next, sizeof next)) return false;
    memcpy(&current, &next, sizeof current);
    active = slot;
    return true;
  }
public:
  explicit DiagnosticsQueue(Store& s) : store(s) {}
  void load() {
    memset(&current, 0, sizeof current);
    active = -1;
    for (int slot = 0; slot < 2; ++slot) {
      if (store.read(slot, &check, sizeof check) && valid(check) &&
          (active < 0 || int32_t(check.generation - current.generation) > 0)) {
        memcpy(&current, &check, sizeof current);
        active = slot;
      }
    }
  }
  bool begin(const char* session, DiagnosticApp app, const char* base, const char* version) {
    if (!diagnosticSession(session)) return false;
    memset(&identity, 0, sizeof identity);
    strcpy(identity.session, session);
    identity.app = app;
    diagnosticVersion(identity.baseVersion, base);
    diagnosticVersion(identity.appVersion, version);
    sequence = failed = 0;
    return true;
  }
  uint32_t lost() const { return current.lost; }
  void versions(const char* base, const char* version) {
    diagnosticVersion(identity.baseVersion, base);
    diagnosticVersion(identity.appVersion, version);
  }
  bool record(DiagnosticType type, DiagnosticOutcome outcome, DiagnosticCode code,
              uint32_t elapsed, uint32_t wall,
              DiagnosticReset reset = DiagnosticReset::Unknown, DiagnosticWake wake = DiagnosticWake::None) {
    if (!identity.session[0]) return false;
    uint32_t seq = sequence++;
    memcpy(&next, &current, sizeof next);
    next.lost = diagnosticAdd(next.lost, failed);
    if (next.count == DIAGNOSTIC_CAPACITY) {
      memmove(next.events, next.events + 1, (next.count - 1) * sizeof(DiagnosticEvent));
      --next.count;
      next.lost = diagnosticAdd(next.lost, 1);
    }
    DiagnosticEvent& event = next.events[next.count++];
    event = identity;
    event.seq = seq; event.type = type; event.outcome = outcome; event.code = code;
    event.reset = reset; event.wake = wake;
    event.elapsed = elapsed; event.wall = wall; event.lost = next.lost;
    if (commit()) { failed = 0; return true; }
    failed = diagnosticAdd(failed, 1);
    return false;
  }
  size_t peek(DiagnosticEvent* batch) const {
    size_t count = current.count < DIAGNOSTIC_BATCH ? current.count : DIAGNOSTIC_BATCH;
    memcpy(batch, current.events, count * sizeof(DiagnosticEvent));
    return count;
  }
  // A concurrent overflow may have removed some or all of the sent prefix.
  bool ack(const DiagnosticEvent& last) {
    size_t index = 0;
    while (index < current.count &&
           (current.events[index].seq != last.seq || strcmp(current.events[index].session, last.session))) ++index;
    if (index == current.count) return true;
    memcpy(&next, &current, sizeof next);
    size_t removed = index + 1;
    next.count -= removed;
    memmove(next.events, next.events + removed, next.count * sizeof(DiagnosticEvent));
    memset(next.events + next.count, 0, removed * sizeof(DiagnosticEvent));
    return commit();
  }
};
