#pragma once
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include "daily_refresh.h"

#ifndef DAILY_PARALLEL_FETCH
#define DAILY_PARALLEL_FETCH 1
#endif

// Only the transit fetch runs in the worker. Its TLS client and JSON documents
// are destroyed before it signals completion. The caller joins before using
// either result or disabling Wi-Fi.
template<class Fetch> struct DailyFetchTask {
  Fetch* fetch;
  SemaphoreHandle_t done;
  static void entry(void* context) {
    auto* job = static_cast<DailyFetchTask*>(context);
    auto* fetch = job->fetch;
    SemaphoreHandle_t done = job->done;
    (*fetch)();
    Serial.printf("Daily transit task stack high-water=%u\n", unsigned(uxTaskGetStackHighWaterMark(nullptr)));
    // The caller may return as soon as the signal is given. Do not access job.
    xSemaphoreGive(done);
    vTaskDelete(nullptr);
  }
};

struct DailyParallelRunner {
  template<class Transit, class Weather>
  bool operator()(Transit& transit, Weather& weather) {
#if DAILY_PARALLEL_FETCH
    size_t internal = ESP.getFreeHeap(), largest = ESP.getMaxAllocHeap(), psram = ESP.getFreePsram();
    Serial.printf("Daily fetch admission heap=%u largest=%u psram=%u\n",
                  unsigned(internal), unsigned(largest), unsigned(psram));
    if (!dailyParallelMemoryAvailable(internal, largest, psram)) {
      Serial.println("Daily fetch mode: sequential (memory)");
      return false;
    }
    // Static storage outlives the worker's completion signal.
    static StaticSemaphore_t storage;
    SemaphoreHandle_t done = xSemaphoreCreateBinaryStatic(&storage);
    if (!done) return false;
    DailyFetchTask<Transit> job{&transit, done};
    constexpr uint32_t stackBytes = 12288;
    if (xTaskCreatePinnedToCore(DailyFetchTask<Transit>::entry, "daily-transit", stackBytes,
                                &job, uxTaskPriorityGet(nullptr), nullptr, xPortGetCoreID()) != pdPASS) {
      Serial.println("Daily fetch mode: sequential (task creation)");
      return false;
    }
    Serial.println("Daily fetch mode: parallel");
    weather();
    // The worker has bounded request/page timeouts. Never abandon a task
    // holding references to the caller's stack or live TLS state.
    xSemaphoreTake(done, portMAX_DELAY);
    return true;
#else
    (void)transit;
    (void)weather;
    Serial.println("Daily fetch mode: sequential (build option)");
    return false;
#endif
  }
};
