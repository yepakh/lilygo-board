#include <WiFi.h>
#include <Wire.h>
#include <Preferences.h>
#include <driver/rtc_io.h>
#include <sys/time.h>
#include <LilyGoSetup.h>
#include <LilyGoDiagnostics.h>
#include "daily_render.h"
#include "daily_fetch.h"
#include "daily_clock_http.h"
#include "daily_refresh.h"
#include "daily_parallel.h"
#include "daily_diagnostics.h"
#include "daily_buttons.h"
#include "daily_wake.h"

Preferences sharedPrefs, dailyPrefs;
ConnectionSettings connection{};
DailySettings settings = defaultDailySettings();
RTC_DATA_ATTR int64_t wakeTarget = 0;
RTC_DATA_ATTR int wakeKind = 0;
RTC_DATA_ATTR int screenIndex = 0;
RTC_DATA_ATTR int shownScreenIndex = 0;
RTC_DATA_ATTR bool allocationRetried = false;
int64_t lastDay = -1;
DailySchedule pending{false, 0, weatherClockRetrySeconds};
bool pageShown = false;
DailyDetailBuffer dailyDetails;

void captureDailyDetail(DiagnosticDetail detail, DiagnosticOutcome outcome) {
  dailyDetails.add(detail, outcome, millis(), diagnosticWall());
}
void captureDailyDetailAt(DiagnosticDetail detail, DiagnosticOutcome outcome, uint32_t elapsed) {
  uint32_t wall = diagnosticWall();
  uint32_t age = uint32_t(millis() - elapsed) / 1000;
  dailyDetails.add(detail, outcome, elapsed, wall && wall > age ? wall - age : 0);
}

DailyClockSource syncDailyClock() {
  diagnosticRecord(DiagnosticType::ClockStart);
  int64_t initial = time(nullptr);
  DailyClockSource source = dailySyncClock(initial,
    [initial]() { return requestDailyTime(connection.url, weatherClockValid(initial)); },
    [](int64_t seconds) {
      // Some ESP32 toolchains use a signed 32-bit time_t.
      time_t value = static_cast<time_t>(seconds);
      if (static_cast<int64_t>(value) != seconds) return false;
      timeval tv{value, 0};
      return settimeofday(&tv, nullptr) == 0;
    },
    [](bool wait) {
      dailyStartNtp([](const char* timezone, const char* first, const char* second) {
        configTzTime(timezone, first, second);
      });
      uint32_t start = millis();
      while (wait && !weatherClockValid(time(nullptr)) && uint32_t(millis() - start) < 10000) delay(50);
      return weatherClockValid(time(nullptr));
    },
    [](DailyClockStep, DailyTimeStatus) {});
  bool synced = source != DailyClockSource::Unavailable;
  diagnosticRecord(DiagnosticType::ClockEnd, synced ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
                   synced ? DiagnosticCode::None : DiagnosticCode::Timeout);
  return source;
}

struct DailyConfigStore {
  unsigned char activeSlot() { return dailyPrefs.getUChar("configsel", 0) == 1 ? 1 : 0; }
  const char* key(unsigned char slot) { return slot ? "config1" : "config0"; }
  bool writeSlot(unsigned char slot, const char* value) {
    return dailyPrefs.putString(key(slot), value) == strlen(value);
  }
  bool slotMatches(unsigned char slot, const char* value) {
    return dailyPrefs.getString(key(slot), "") == value;
  }
  bool setActive(unsigned char slot) {
    return dailyPrefs.putUChar("configsel", slot) == sizeof(unsigned char)
      && dailyPrefs.getUChar("configsel", 2) == slot;
  }
};

void loadDailySettings() {
  DailyConfigStore store;
  String saved = dailyPrefs.getString(store.key(store.activeSlot()), "");
  Preferences incoming;
  String record;
  if (incoming.begin("fwconfig", true)) {
    record = incoming.getString("config", "");
    incoming.end();
  }
  restoreDailySettings(store, saved.c_str(), record.c_str(), settings);
}

bool loadDailyWeather(DailyWeather& weather) {
  uint8_t bytes[sizeof(DailyWeatherCache)];
  size_t size = dailyPrefs.getBytesLength("weather");
  return (size == sizeof(DailyWeatherCache) || size == sizeof(WeatherCache))
      && dailyPrefs.getBytes("weather", bytes, size) == size
      && decodeDailyWeather(bytes, size, settings.location, time(nullptr), weather);
}
void saveDailyWeather(const DailyWeather& weather) {
  DailyWeatherCache cache{};
  cache.version = dailyWeatherVersion; cache.location = settings.location; cache.weather = weather;
  cache.checksum = weatherChecksum(&cache, offsetof(DailyWeatherCache, checksum));
  if (dailyPrefs.putBytes("weather", &cache, sizeof cache) != sizeof cache)
    diagnosticRecord(DiagnosticType::Stage, DiagnosticOutcome::Error, DiagnosticCode::Storage);
}
bool loadDailyTransit(DailyTransit& snapshot) {
  DailyTransitCache cache{};
  if (dailyPrefs.getBytesLength("transit") != sizeof cache
      || dailyPrefs.getBytes("transit", &cache, sizeof cache) != sizeof cache
      || !validDailyTransitCache(cache, settings, time(nullptr))) return false;
  snapshot = cache.snapshot;
  return true;
}
void saveDailyTransit(const DailyTransit& snapshot) {
  DailyTransitCache cache{};
  cache.version = dailyTransitVersion;
  strcpy(cache.stopId, settings.stopId); strcpy(cache.platform, settings.platform); strcpy(cache.line, settings.line);
  cache.snapshot = snapshot;
  cache.checksum = weatherChecksum(&cache, offsetof(DailyTransitCache, checksum));
  if (dailyPrefs.putBytes("transit", &cache, sizeof cache) != sizeof cache)
    diagnosticRecord(DiagnosticType::Stage, DiagnosticOutcome::Error, DiagnosticCode::Storage);
}

void showPage() {
  pageShown = false;
  diagnosticRecord(DiagnosticType::DisplayStart);
  // GPIO0 is also the display strobe. Never drive it while BOOT is held.
  if (!weatherWaitForBoot([]() { return millis(); }, []() { return digitalRead(0) != LOW; }, []() { delay(10); })) {
    diagnosticRecord(DiagnosticType::DisplayEnd, DiagnosticOutcome::Error, DiagnosticCode::Timeout);
    return;
  }
  pinMode(0, OUTPUT);
  epd_poweron(); epd_clear(); epd_draw_grayscale_image(epd_full_screen(), page); epd_poweroff_all();
  pinMode(0, INPUT_PULLUP);
  pageShown = true;
  diagnosticRecord(DiagnosticType::DisplayEnd, DiagnosticOutcome::Ok);
}

bool setupReleased = false, setupPressed = false;
bool dailySetupExit() {
  if (!connection.ssid[0]) return false;
  bool pressed = !digitalRead(0) || !digitalRead(BUTTON_1);
  if (!pressed) {
    if (setupReleased && setupPressed) return true;
    setupReleased = true;
  } else if (setupReleased) setupPressed = true;
  return false;
}
void configureDailyBoard() {
  setupReleased = setupPressed = false;
  SetupResult result = runLilyGoSetup(sharedPrefs, "", nullptr, dailySetupExit, false);
  if (result == SetupResult::Saved || result == SetupResult::Exit) ESP.restart();
}

void sleepDailyTouch() {
  if (!Wire.begin(BOARD_SDA, BOARD_SCL)) return;
  Wire.setTimeOut(30);
  for (uint8_t address : {0x14, 0x5D}) {
    Wire.beginTransmission(address); Wire.write(0x81); Wire.write(0x40);
    if (Wire.endTransmission(false) != 0 || Wire.requestFrom(address, uint8_t(4)) != 4) continue;
    char id[4]; Wire.readBytes(id, sizeof id);
    if (memcmp(id, "911", 3) || id[3]) continue;
    pinMode(TOUCH_INT, OUTPUT_OPEN_DRAIN); digitalWrite(TOUCH_INT, LOW); delay(5);
    Wire.beginTransmission(address); Wire.write(0x80); Wire.write(0x40); Wire.write(0x05);
    Wire.endTransmission(); delay(60); pinMode(TOUCH_INT, INPUT);
    break;
  }
  Wire.end();
}

void sleepDaily(bool retryDisplay = false, bool cachedOnly = false) {
  unsigned long start = millis();
  while ((!digitalRead(0) || !digitalRead(BUTTON_1)) && millis() - start < 500) delay(10);
  uint64_t pins = (digitalRead(0) ? 1ULL : 0) | (digitalRead(BUTTON_1) ? 1ULL << BUTTON_1 : 0);
  int64_t now = time(nullptr);
  if (!(pending.clockValid && pending.target <= now && weatherLocalDay(pending.target) != lastDay))
    pending = dailySchedule(now, settings.refreshMinute, lastDay);
  int64_t seconds = pending.clockValid ? pending.target - now : weatherClockRetrySeconds;
  if (seconds < 1) seconds = 1;
  wakeTarget = pending.target;
  bool held = pins != (1ULL | (1ULL << BUTTON_1));
  weatherEnterSleep(pins, seconds, held || retryDisplay, pending.clockValid,
    [](uint64_t mask) { return esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_LOW) == ESP_OK; },
    [](uint64_t sec) { return esp_sleep_enable_timer_wakeup(sec * 1000000ULL) == ESP_OK; },
    [&](const WeatherWakeRegistration& registration) {
      wakeKind = dailySleepWakeKind(registration.timer, retryDisplay, cachedOnly, registration.retry, pending.clockValid);
      if (!registration.healthy())
        diagnosticRecord(DiagnosticType::Stage, DiagnosticOutcome::Error, DiagnosticCode::Unavailable);
      dailyDetails.flush([](DiagnosticDetail detail, DiagnosticOutcome outcome, uint32_t elapsed, uint32_t wall) {
        diagnosticRecordDetailAt(detail, outcome, elapsed, wall);
      });
    },
    []() { sleepDailyTouch(); Serial.flush(); esp_deep_sleep_start(); },
    []() { Serial.flush(); delay(30000); ESP.restart(); });
}

void setup() {
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  // Read the latched wake source before changing either RTC GPIO's mode.
  uint64_t wakePins = cause == ESP_SLEEP_WAKEUP_EXT1 ? esp_sleep_get_ext1_wakeup_status() : 0;
  DailyButtonAction action = dailyButtonAction(cause == ESP_SLEEP_WAKEUP_EXT1, wakePins);
  rtc_gpio_deinit(GPIO_NUM_21); rtc_gpio_deinit(GPIO_NUM_0);
  Serial.begin(115200);
  if (cause == ESP_SLEEP_WAKEUP_EXT1) Serial.printf("Daily EXT1 wake mask: 0x%llx\n", (unsigned long long)wakePins);
  diagnosticBegin(DiagnosticApp::Other, nullptr, "daily-1.3");
  // Keep both timing pairs and the four source markers through the next boot.
  pinMode(BUTTON_1, INPUT_PULLUP); pinMode(0, INPUT_PULLUP);
  setenv("TZ", dailyTimezone, 1); tzset();
  WiFi.persistent(false);
  if (!sharedPrefs.begin("dashboard", false) || !dailyPrefs.begin("dailydash", false)) {
    sleepDaily(); return;
  }
  connection = readConnection(sharedPrefs);
  loadDailySettings();
  lastDay = dailyPrefs.getLong64("lastDay", -1);
  int64_t now = time(nullptr);
  bool timer = cause == ESP_SLEEP_WAKEUP_TIMER;
  DailyWakePlan plan = dailyWakePlan(timer, wakeKind, now, wakeTarget, lastDay);
  bool scheduled = plan == DailyWakePlan::Scheduled;
  if (!timer || scheduled) allocationRetried = false;
  if (scheduled) {
    lastDay = weatherLocalDay(wakeTarget);
    dailyPrefs.putLong64("lastDay", lastDay);
  }
  pending = dailySchedule(now, settings.refreshMinute, lastDay);
  if (plan == DailyWakePlan::Sleep) {
    sleepDaily(); return;
  }
  if (action == DailyButtonAction::Unknown) { sleepDaily(); return; }
  bool middleSetup = false;
  bool switchOnly = plan == DailyWakePlan::CachedRedraw;
  if (action == DailyButtonAction::NextScreen) {
    // GPIO0 is also the display strobe. Check for a hold before initializing
    // the panel, and wait for release before opening setup.
    unsigned long held = millis();
    while (!digitalRead(0) && millis() - held < 2000) delay(10);
    if (digitalRead(0)) {
      screenIndex = dailyNextScreen(screenIndex);
      switchOnly = true;
    } else {
      if (!weatherWaitForBoot([]() { return millis(); }, []() { return digitalRead(0) != LOW; }, []() { delay(10); })) {
        sleepDaily(); return;
      }
      middleSetup = true;
    }
  }
  if (!weatherWaitForBoot([]() { return millis(); }, []() { return digitalRead(0) != LOW; }, []() { delay(10); })) {
    sleepDaily(true, switchOnly); return;
  }
  page = (uint8_t*)ps_malloc(W*H/2); strip = (uint8_t*)ps_malloc(W*stripHeight/2);
  if (!page || !strip) {
    bool retry = dailyRetryAllocation(allocationRetried, screenIndex, shownScreenIndex);
    sleepDaily(retry, switchOnly); return;
  }
  memset(page, 255, W*H/2); epd_init(); pinMode(0, INPUT_PULLUP);
  // After timeout or failure, restore the dashboard using saved settings
  // and caches before entering sleep.
  if (middleSetup || (!switchOnly && !connection.ssid[0])) configureDailyBoard();

  // Keep the larger ten-day snapshots off the Arduino task's limited stack.
  static DailyWeather weather{}, freshWeather{};
  DailyTransit transit{}, freshTransit{};
  bool updatedWeather = false, updatedTransit = false;
  if (!switchOnly) {
    diagnosticRecord(DiagnosticType::WifiStart);
    if (connection.ssid[0]) {
      WiFi.mode(WIFI_STA); WiFi.begin(connection.ssid, connection.password);
      unsigned long start = millis();
      while (WiFi.status() != WL_CONNECTED && millis() - start < 12000) delay(50);
      bool connected = WiFi.status() == WL_CONNECTED;
      diagnosticRecord(DiagnosticType::WifiEnd, connected ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
                       connected ? DiagnosticCode::None : DiagnosticCode::Network);
      if (connected) {
        diagnosticFlush(connection.url);
        DailyClockSource source = syncDailyClock();
        if (source == DailyClockSource::Unavailable)
          captureDailyDetail(DiagnosticDetail::ClockNtpEnd, DiagnosticOutcome::Error);
        if (source != DailyClockSource::Unavailable) {
          auto result = dailyRefreshSources(
            []() { return millis(); },
            [&]() { return fetchDailyTransit(settings, freshTransit); },
            [&]() { return fetchDailyWeather(settings.location, freshWeather); },
            DailyParallelRunner{},
            [source](DailyRefreshStep step, bool ok, uint32_t elapsed, bool parallel) {
              if (step != DailyRefreshStep::WeatherStart) {
                DiagnosticDetail detail = step == DailyRefreshStep::TransitStart ? dailySourceStartDetail(source, parallel)
                    : step == DailyRefreshStep::TransitEnd ? DiagnosticDetail::TransitEnd : DiagnosticDetail::WeatherEnd;
                captureDailyDetailAt(detail, step == DailyRefreshStep::TransitStart ? DiagnosticOutcome::None :
                                     ok ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error, elapsed);
              }
            });
          Serial.printf("Daily Arduino task stack high-water=%u\n", unsigned(uxTaskGetStackHighWaterMark(nullptr)));
          updatedTransit = result.transit; updatedWeather = result.weather;
        }
        // Retry the background upload if the first attempt has already ended.
        diagnosticFlush(connection.url);
      }
      WiFi.mode(WIFI_OFF);
    } else diagnosticRecord(DiagnosticType::WifiEnd, DiagnosticOutcome::Error, DiagnosticCode::Unavailable);
  }
  // Validate caches after clock synchronization, especially on cold startup.
  bool haveWeather = loadDailyWeather(weather), haveTransit = loadDailyTransit(transit);
  haveWeather = dailyUseSnapshot(haveWeather, updatedWeather, weather, freshWeather,
                                 [](const DailyWeather& value) { saveDailyWeather(value); });
  haveTransit = dailyUseSnapshot(haveTransit, updatedTransit, transit, freshTransit,
                                 [](const DailyTransit& value) { saveDailyTransit(value); });
  // A clock correction may have crossed midnight during the requests.
  now = time(nullptr);
  if (haveTransit && !updatedTransit && weatherClockValid(now)
      && weatherLocalDay(transit.fetched) != weatherLocalDay(now)) haveTransit = false;
  int mv = 0;
  for (int i = 0; i < 16; ++i) mv += analogReadMilliVolts(BATT_PIN);
  mv /= 8;
  int battery = mv < 2800 ? -1 : constrain((mv - 3300)/9, 0, 100);
  memset(page, 255, W*H/2);
  renderDaily(settings, haveTransit ? &transit : nullptr, updatedTransit ? DailySource::Fresh : DailySource::Saved,
              haveWeather ? &weather.snapshot : nullptr, updatedWeather ? DailySource::Fresh : DailySource::Saved,
              now, battery, screenIndex, haveWeather ? &weather : nullptr);
  showPage();
  if (pageShown) {
    shownScreenIndex = screenIndex;
    allocationRetried = false;
  }
  diagnosticRecord(DiagnosticType::AppReady, pageShown ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
                   pageShown ? DiagnosticCode::None : DiagnosticCode::Timeout);
  sleepDaily(!pageShown, switchOnly);
}

void loop() { delay(1000); }
