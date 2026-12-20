#pragma once
#include "DiagnosticsQueue.h"
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <time.h>

// Each NVS event is written once into the spare ring position. The header is
// published last, so an interrupted write leaves the previous header usable.
struct DiagnosticNvsStore {
  struct Header { uint32_t magic, generation, count, lost, crc, head; };
  static constexpr unsigned positions = DIAGNOSTIC_CAPACITY + 1;
  static void key(char out[5], unsigned position) { snprintf(out, 5, "e%02u", position); }
  static bool get(Preferences& p, const char* keyName, void* dest, size_t size) {
    return p.getBytesLength(keyName) == size && p.getBytes(keyName, dest, size) == size;
  }
  static bool put(Preferences& p, const char* keyName, const void* src, size_t size) {
    return p.putBytes(keyName, src, size) == size;
  }
  bool read(int slot, void* dest, size_t size) {
    if (size != sizeof(DiagnosticState)) return false;
    Preferences p;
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
    Preferences p;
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
    p.end();
    return ok;
  }
};

inline DiagnosticNvsStore& diagnosticStore() { static DiagnosticNvsStore store; return store; }
inline DiagnosticsQueue<DiagnosticNvsStore>& diagnosticQueue() {
  static DiagnosticsQueue<DiagnosticNvsStore> queue(diagnosticStore()); return queue;
}
inline SemaphoreHandle_t& diagnosticMutex() { static SemaphoreHandle_t mutex = nullptr; return mutex; }
inline TaskHandle_t& diagnosticTask() { static TaskHandle_t task = nullptr; return task; }
inline char* diagnosticManager() { static char url[256]{}; return url; }

inline const char* diagnosticName(DiagnosticApp app) {
  static const char* names[] = {"updater", "dashboard", "bus_scheduler", "other"};
  return names[(unsigned)app];
}
inline const char* diagnosticName(DiagnosticType type) {
  static const char* names[] = {"boot", "updater_select", "download_start", "download_end",
    "verify_start", "verify_end", "trial_start", "confirm", "rollback", "handoff",
    "app_start", "app_ready", "display_start", "display_end", "wifi_start", "wifi_end",
    "clock_start", "clock_end"};
  return names[(unsigned)type];
}
inline const char* diagnosticName(DiagnosticOutcome outcome) {
  static const char* names[] = {"none", "ok", "error"}; return names[(unsigned)outcome];
}
inline const char* diagnosticName(DiagnosticCode code) {
  static const char* names[] = {"none", "timeout", "network", "storage", "invalid",
    "verification", "http", "unavailable", "other"}; return names[(unsigned)code];
}
inline const char* diagnosticName(DiagnosticReset reset) {
  static const char* names[] = {"unknown", "power_on", "software", "deep_sleep", "brownout",
    "watchdog", "panic"}; return names[(unsigned)reset];
}
inline const char* diagnosticName(DiagnosticWake wake) {
  static const char* names[] = {"none", "button", "timer", "other"}; return names[(unsigned)wake];
}
inline DiagnosticReset diagnosticReset() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return DiagnosticReset::PowerOn;
    case ESP_RST_SW: return DiagnosticReset::Software;
    case ESP_RST_DEEPSLEEP: return DiagnosticReset::DeepSleep;
    case ESP_RST_BROWNOUT: return DiagnosticReset::Brownout;
    case ESP_RST_TASK_WDT: case ESP_RST_INT_WDT: case ESP_RST_WDT: return DiagnosticReset::Watchdog;
    case ESP_RST_PANIC: return DiagnosticReset::Panic;
    default: return DiagnosticReset::Unknown;
  }
}
inline DiagnosticWake diagnosticWake() {
  switch (esp_sleep_get_wakeup_cause()) {
    case ESP_SLEEP_WAKEUP_UNDEFINED: return DiagnosticWake::None;
    case ESP_SLEEP_WAKEUP_EXT0: case ESP_SLEEP_WAKEUP_EXT1: return DiagnosticWake::Button;
    case ESP_SLEEP_WAKEUP_TIMER: return DiagnosticWake::Timer;
    default: return DiagnosticWake::Other;
  }
}
inline uint32_t diagnosticWall() {
  time_t now = time(nullptr);
  return now >= 1700000000 && (uint64_t)now <= 4102444800ULL ? (uint32_t)now : 0;
}
inline void diagnosticRecord(DiagnosticType type, DiagnosticOutcome outcome = DiagnosticOutcome::None,
                             DiagnosticCode code = DiagnosticCode::None) {
  auto mutex = diagnosticMutex();
  if (!mutex || xSemaphoreTake(mutex, portMAX_DELAY) != pdTRUE) return;
  diagnosticQueue().record(type, outcome, code, millis(), diagnosticWall());
  xSemaphoreGive(mutex);
}
inline void diagnosticBegin(DiagnosticApp app, const char* base = nullptr, const char* version = nullptr) {
  if (diagnosticMutex()) return;
  diagnosticMutex() = xSemaphoreCreateMutex();
  if (!diagnosticMutex()) return;
  diagnosticQueue().load();
  if (!base) {
    Preferences p;
    if (p.begin("boarddiag", true)) {
      static char saved[48]{};
      String value = p.getString("base", "");
      diagnosticVersion(saved, value.c_str()); base = saved[0] ? saved : nullptr;
      p.end();
    }
  } else {
    char safe[48];
    if (diagnosticVersion(safe, base)) {
      Preferences p;
      if (p.begin("boarddiag", false)) {
        if (p.getString("base", "") != safe) p.putString("base", safe);
        p.end();
      }
    }
  }
  char session[33];
  snprintf(session, sizeof session, "%08lx%08lx%08lx%08lx",
      (unsigned long)esp_random(), (unsigned long)esp_random(),
      (unsigned long)esp_random(), (unsigned long)esp_random());
  diagnosticQueue().begin(session, app, base, version);
  diagnosticQueue().record(DiagnosticType::Boot, DiagnosticOutcome::None, DiagnosticCode::None,
                           millis(), diagnosticWall(), diagnosticReset(), diagnosticWake());
}
inline void diagnosticSetBase(const char* base) {
  char safe[48];
  if (!diagnosticMutex() || !diagnosticVersion(safe, base)) return;
  xSemaphoreTake(diagnosticMutex(), portMAX_DELAY);
  diagnosticQueue().versions(safe, nullptr);
  Preferences p;
  if (p.begin("boarddiag", false)) {
    if (p.getString("base", "") != safe) p.putString("base", safe);
    p.end();
  }
  xSemaphoreGive(diagnosticMutex());
}

inline void diagnosticSend(void*) {
  for (;;) {
    DiagnosticEvent batch[DIAGNOSTIC_BATCH];
    auto mutex = diagnosticMutex();
    xSemaphoreTake(mutex, portMAX_DELAY);
    size_t count = diagnosticQueue().peek(batch);
    String url = String(diagnosticManager()) + "/api/diagnostics/events";
    xSemaphoreGive(mutex);
    if (!count || WiFi.status() != WL_CONNECTED) break;
    DynamicJsonDocument doc(8192);
    char board[13];
    snprintf(board, sizeof board, "%012llX", (unsigned long long)(ESP.getEfuseMac() & 0xffffffffffffULL));
    doc["board"] = board;
    JsonArray events = doc.createNestedArray("events");
    for (size_t i = 0; i < count; ++i) {
      const auto& e = batch[i];
      JsonObject item = events.createNestedObject();
      item["session"] = e.session; item["seq"] = e.seq; item["app"] = diagnosticName(e.app);
      item["type"] = diagnosticName(e.type); item["elapsed_ms"] = e.elapsed;
      item["outcome"] = diagnosticName(e.outcome); item["code"] = diagnosticName(e.code);
      item["reset"] = diagnosticName(e.reset); item["wake"] = diagnosticName(e.wake);
      if (e.baseVersion[0]) item["base_version"] = e.baseVersion; else item["base_version"] = nullptr;
      if (e.appVersion[0]) item["app_version"] = e.appVersion; else item["app_version"] = nullptr;
      if (e.wall) item["wall_time"] = e.wall; else item["wall_time"] = nullptr;
      item["lost"] = e.lost;
    }
    if (doc.overflowed()) break;
    String body;
    if (!serializeJson(doc, body)) break;
    WiFiClient client;
    HTTPClient request;
    request.setConnectTimeout(1000); request.setTimeout(1500);
    if (!request.begin(client, url)) break;
    request.addHeader("Content-Type", "application/json");
    int status = request.POST(body);
    StaticJsonDocument<128> reply;
    bool accepted = status == HTTP_CODE_OK && !deserializeJson(reply, request.getStream()) &&
                    reply["accepted"].as<size_t>() == count;
    request.end();
    if (!accepted) break;
    xSemaphoreTake(mutex, portMAX_DELAY);
    bool saved = diagnosticQueue().ack(batch[count - 1]);
    xSemaphoreGive(mutex);
    if (!saved) break;
  }
  xSemaphoreTake(diagnosticMutex(), portMAX_DELAY);
  diagnosticTask() = nullptr;
  xSemaphoreGive(diagnosticMutex());
  vTaskDelete(nullptr);
}
// Sending is best effort on a separate task. Startup and sleep never wait for
// a manager request. A later connection retries the same durable records.
inline void diagnosticFlush(const char* manager) {
  auto mutex = diagnosticMutex();
  if (!mutex || !manager || !*manager || strlen(manager) >= 254 || WiFi.status() != WL_CONNECTED) return;
  xSemaphoreTake(mutex, portMAX_DELAY);
  if (!diagnosticTask()) {
    strcpy(diagnosticManager(), manager);
    size_t n = strlen(diagnosticManager());
    while (n && diagnosticManager()[n - 1] == '/') diagnosticManager()[--n] = 0;
    if (xTaskCreate(diagnosticSend, "boarddiag", 6144, nullptr, 1, &diagnosticTask()) != pdPASS)
      diagnosticTask() = nullptr;
  }
  xSemaphoreGive(mutex);
}
