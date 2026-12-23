#pragma once
#include "DiagnosticsQueue.h"
#include "DiagnosticRingStore.h"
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

using DiagnosticNvsStore = DiagnosticRingStore<Preferences>;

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
    "clock_start", "clock_end", "stage"};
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
inline void diagnosticRecordDetailAt(DiagnosticDetail detail, DiagnosticOutcome outcome, uint32_t elapsed, uint32_t wall) {
  auto mutex = diagnosticMutex();
  if (!mutex || xSemaphoreTake(mutex, portMAX_DELAY) != pdTRUE) return;
  diagnosticQueue().record(DiagnosticType::Stage, outcome, diagnosticDetailCode(detail), elapsed, wall);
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
