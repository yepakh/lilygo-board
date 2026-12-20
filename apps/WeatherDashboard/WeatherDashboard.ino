#include <WiFi.h>
#include <Wire.h>
#include <WiFiClientSecure.h>
#include <Preferences.h>
#include <driver/rtc_io.h>
#include "weather_render.h"
#include "weather_parse.h"
#include "weather_config.h"
#include "weather_flow.h"
#include "roots.h"
#include <LilyGoSetup.h>
#include <LilyGoDiagnostics.h>

Preferences sharedPrefs, weatherPrefs;
ConnectionSettings connection{};
WeatherLocation location = defaultWeatherLocation();
RTC_DATA_ATTR int64_t wakeTarget = 0;
RTC_DATA_ATTR int wakeKind = 0;
enum { WakeScheduled = 1, WakeRecovery = 2, WakeRelease = 3, WakeRefresh = 4 };
int64_t lastMorning = -1;
WeatherSchedule pendingSchedule{false, 0, weatherClockRetrySeconds, true};
void sleepWeather(WeatherSchedule plan, bool displayed, bool hasCache, bool retryDisplay = false);

void showPage() {
  diagnosticRecord(DiagnosticType::DisplayStart);
  // BOOT may have been pressed while networking or preparing this frame.
  if (!weatherWaitForBoot([]() { return millis(); }, []() { return digitalRead(0) != LOW; }, []() { delay(10); })) {
    diagnosticRecord(DiagnosticType::DisplayEnd, DiagnosticOutcome::Error, DiagnosticCode::Timeout);
    sleepWeather(pendingSchedule, false, false, true);
    return;
  }
  // GPIO0 is the display strobe. Drive it only after the key is released.
  pinMode(0, OUTPUT);
  epd_poweron();
  epd_clear();
  epd_draw_grayscale_image(epd_full_screen(), page);
  epd_poweroff_all();
  pinMode(0, INPUT_PULLUP);
  diagnosticRecord(DiagnosticType::DisplayEnd, DiagnosticOutcome::Ok);
}

struct WeatherConfigStore {
  int active() { return weatherPrefs.getUChar("configsel", 0) == 1 ? 1 : 0; }
  const char* key(int slot) { return slot ? "config1" : "config0"; }
  bool save(const String& record) {
    int next = 1 - active();
    if (weatherPrefs.putString(key(next), record) != record.length()
        || weatherPrefs.getString(key(next), "") != record) return false;
    return weatherPrefs.putUChar("configsel", next) == sizeof(uint8_t) && active() == next;
  }
};

void loadWeatherLocation() {
  WeatherConfigStore store;
  String saved = weatherPrefs.getString(store.key(store.active()), "");
  WeatherLocation candidate{};
  if (parseWeatherConfig(saved.c_str(), candidate)) location = candidate;
  Preferences incoming;
  if (!incoming.begin("fwconfig", true)) return;
  String record = incoming.getString("config", "");
  incoming.end();
  if (record != saved && parseWeatherConfig(record.c_str(), candidate)) {
    if (store.save(record)) location = candidate;
    else Serial.println("Could not save weather configuration");
  }
}

bool loadWeatherCache(WeatherSnapshot& snapshot) {
  WeatherCache cache{};
  if (weatherPrefs.getBytesLength("snapshot") != sizeof cache
      || weatherPrefs.getBytes("snapshot", &cache, sizeof cache) != sizeof cache
      || !validWeatherCache(cache, location, time(nullptr))) return false;
  snapshot = cache.snapshot;
  return true;
}

void saveWeatherCache(const WeatherSnapshot& snapshot) {
  WeatherCache cache{};
  cache.version = weatherCacheVersion;
  cache.location = location;
  cache.snapshot = snapshot;
  cache.checksum = weatherChecksum(&cache, offsetof(WeatherCache, checksum));
  if (weatherPrefs.putBytes("snapshot", &cache, sizeof cache) != sizeof cache) {
    Serial.println("Could not save weather snapshot");
    diagnosticRecord(DiagnosticType::Stage, DiagnosticOutcome::Error, DiagnosticCode::Storage);
  }
}

// Buffered reads have a total deadline and size limit, including trickle feeds.
struct WeatherReader {
  WiFiClientSecure& client;
  uint32_t started;
  size_t received = 0, position = 0, length = 0;
  uint8_t buffer[512];
  WeatherReader(WiFiClientSecure& stream, uint32_t now) : client(stream), started(now) {}
  int read() {
    if (uint32_t(millis() - started) >= 15000 || received >= WeatherHeaders::maxBody) return -1;
    if (position == length) {
      while (uint32_t(millis() - started) < 15000) {
        int available = client.available();
        if (available > 0) {
          int n = client.read(buffer, min(size_t(sizeof buffer), WeatherHeaders::maxBody - received));
          if (n > 0) { position = 0; length = size_t(n); break; }
        }
        if (!client.connected()) return -1;
        delay(1);
      }
      if (position == length) return -1;
    }
    ++received;
    return buffer[position++];
  }
  size_t readBytes(char* buffer, size_t length) {
    size_t i = 0;
    while (i < length) {
      int c = read();
      if (c < 0) break;
      buffer[i++] = char(c);
    }
    return i;
  }
};

bool fetchWeather(WeatherSnapshot& result, DiagnosticCode& failure) {
  failure = DiagnosticCode::Network;
  char request[768];
  int size = snprintf(request, sizeof request,
    "GET /v1/forecast?latitude=%.6f&longitude=%.6f"
    "&current=temperature_2m,apparent_temperature,weather_code,is_day"
    "&hourly=temperature_2m,precipitation_probability,weather_code,is_day"
    "&daily=temperature_2m_max,temperature_2m_min,apparent_temperature_max,apparent_temperature_min,precipitation_probability_max,weather_code"
    "&timezone=Europe%%2FBerlin&timeformat=unixtime&forecast_days=7 HTTP/1.0\r\n"
    "Host: api.open-meteo.com\r\nAccept: application/json\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",
    location.latitude, location.longitude);
  if (size <= 0 || size >= int(sizeof request)) { failure = DiagnosticCode::Invalid; return false; }
  WiFiClientSecure tls;
  tls.setCACert(roots);
  tls.setHandshakeTimeout(8);
  tls.setTimeout(8);
  if (!tls.connect("api.open-meteo.com", 443, 8000)) return false;
  if (tls.write(reinterpret_cast<const uint8_t*>(request), size) != size_t(size)) { tls.stop(); return false; }
  WeatherHeaders headers(millis());
  WeatherHeaderResult header = WeatherHeaderResult::Reading;
  while (header == WeatherHeaderResult::Reading) {
    uint32_t now = millis();
    if (uint32_t(now - headers.started) >= WeatherHeaders::timeoutMs) { header = WeatherHeaderResult::Timeout; break; }
    if (tls.available() > 0) {
      int c = tls.read();
      if (c >= 0) header = headers.feed(char(c), millis());
    } else if (!tls.connected()) { header = WeatherHeaderResult::Invalid; break; }
    else delay(1);
  }
  bool ok = false;
  failure = header == WeatherHeaderResult::Timeout ? DiagnosticCode::Timeout
          : header == WeatherHeaderResult::HttpError ? DiagnosticCode::Http : DiagnosticCode::Invalid;
  if (header == WeatherHeaderResult::Complete) {
    failure = DiagnosticCode::Invalid;
    StaticJsonDocument<1024> filter;
    filter["utc_offset_seconds"] = true;
    filter["current"] = true;
    filter["hourly"] = true;
    filter["daily"] = true;
    DynamicJsonDocument data(32768);
    WeatherReader reader{tls, millis()};
    if (!deserializeJson(data, reader, DeserializationOption::Filter(filter)))
      ok = parseWeather(data.as<JsonObjectConst>(), time(nullptr), result);
    if (!ok && uint32_t(millis() - reader.started) >= 15000) failure = DiagnosticCode::Timeout;
  }
  tls.stop();
  Serial.printf("Weather snapshot %s\n", ok ? "OK" : "failed");
  return ok;
}

bool setupReleased = false, setupPressed = false;
bool weatherSetupExit() {
  if (!connection.ssid[0]) return false;
  bool pressed = !digitalRead(0) || !digitalRead(BUTTON_1);
  if (!pressed) {
    if (setupReleased && setupPressed) return true;
    setupReleased = true;
  } else if (setupReleased) setupPressed = true;
  return false;
}

void configureBoard() {
  setupReleased = setupPressed = false;
  SetupResult result = runLilyGoSetup(sharedPrefs, "", nullptr, weatherSetupExit, false);
  if (result == SetupResult::Saved || result == SetupResult::Exit) ESP.restart();
  memset(page, 255, W*H/2);
  label(W/2, 240, result == SetupResult::Failed ? "Setup failed" : "Setup timed out", 100, 1);
  label(W/2, 320, "Hold the station button for setup", 78, 1);
  showPage();
}

// The touch connector remains powered in sleep on this board.
void sleepTouch() {
  if (!Wire.begin(BOARD_SDA, BOARD_SCL)) return;
  Wire.setTimeOut(30);
  for (uint8_t address : {0x14, 0x5D}) {
    Wire.beginTransmission(address);
    Wire.write(0x81); Wire.write(0x40);
    if (Wire.endTransmission(false) != 0 || Wire.requestFrom(address, uint8_t(4)) != 4) continue;
    char id[4]; Wire.readBytes(id, sizeof id);
    if (memcmp(id, "911", 3) || id[3]) continue;
    pinMode(TOUCH_INT, OUTPUT_OPEN_DRAIN); digitalWrite(TOUCH_INT, LOW); delay(5);
    Wire.beginTransmission(address);
    Wire.write(0x80); Wire.write(0x40); Wire.write(0x05);
    Wire.endTransmission(); delay(60); pinMode(TOUCH_INT, INPUT);
    break;
  }
  Wire.end();
}

void sleepWeather(WeatherSchedule plan, bool displayed, bool hasCache, bool retryDisplay) {
  // A held button must not produce an immediate wake loop.
  unsigned long start = millis();
  while ((!digitalRead(0) || !digitalRead(BUTTON_1)) && millis() - start < 500) delay(10);
  uint64_t pins = (digitalRead(0) ? 1ULL : 0) | (digitalRead(BUTTON_1) ? 1ULL << BUTTON_1 : 0);
  int64_t now = time(nullptr);
  plan = weatherFinishSchedule(plan, now, lastMorning);
  int64_t seconds = plan.clockValid ? max(int64_t(1), plan.target - now) : weatherClockRetrySeconds;
  bool release = pins != (1ULL | (1ULL << BUTTON_1));
  wakeTarget = plan.target;
  weatherEnterSleep(pins, seconds, release || retryDisplay, plan.clockValid,
    [](uint64_t mask) { return esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_LOW) == ESP_OK; },
    [](uint64_t sec) { return esp_sleep_enable_timer_wakeup(sec * 1000000ULL) == ESP_OK; },
    [&](const WeatherWakeRegistration& registration) {
      wakeKind = !registration.timer ? 0 : retryDisplay ? WakeRefresh : registration.retry ? WakeRelease
               : plan.recovery ? WakeRecovery : WakeScheduled;
      if (displayed) diagnosticRecord(DiagnosticType::AppReady,
          registration.healthy() && hasCache ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
          registration.healthy() ? (hasCache ? DiagnosticCode::None : DiagnosticCode::Unavailable)
                                 : DiagnosticCode::Other);
      // Stage/Other (OK) and Stage/Unavailable (error) identify sleep registration.
      diagnosticRecord(DiagnosticType::Stage,
          registration.healthy() ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
          registration.healthy() ? DiagnosticCode::Other : DiagnosticCode::Unavailable);
    },
    []() { sleepTouch(); Serial.flush(); esp_deep_sleep_start(); },
    []() { Serial.flush(); delay(30000); ESP.restart(); });
}

void setup() {
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  rtc_gpio_deinit(GPIO_NUM_21); rtc_gpio_deinit(GPIO_NUM_0);
  Serial.begin(115200);
  diagnosticBegin(DiagnosticApp::Other, nullptr, "weather-1.0");
  diagnosticRecord(DiagnosticType::AppStart);
  pinMode(BUTTON_1, INPUT_PULLUP); pinMode(0, INPUT_PULLUP);
  setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1); tzset();
  WiFi.persistent(false);
  if (!sharedPrefs.begin("dashboard", false) || !weatherPrefs.begin("weatherdash", false)) {
    sleepWeather(weatherSchedule(0, -1), false, false);
  }
  connection = readConnection(sharedPrefs);
  loadWeatherLocation();
  lastMorning = weatherPrefs.getLong64("lastMorning", -1);
  int64_t initialNow = time(nullptr);
  bool timer = cause == ESP_SLEEP_WAKEUP_TIMER;
  bool scheduled = timer && (wakeKind == WakeScheduled || wakeKind == WakeRelease || wakeKind == WakeRefresh)
    && weatherScheduledAttempt(WeatherWake::Scheduled, initialNow, wakeTarget, lastMorning);
  if (scheduled) {
    lastMorning = weatherLocalDay(wakeTarget);
    weatherPrefs.putLong64("lastMorning", lastMorning);
  }
  // Capture the morning deadline before waiting for either button or the panel.
  pendingSchedule = weatherSchedule(initialNow, lastMorning);
  if (timer && wakeKind == WakeRelease && !scheduled)
    sleepWeather(pendingSchedule, false, false);

  // A held BOOT key grounds the display strobe. Wait before driving GPIO0.
  if (!weatherWaitForBoot([]() { return millis(); }, []() { return digitalRead(0) != LOW; }, []() { delay(10); }))
    sleepWeather(pendingSchedule, false, false, true);

  page = (uint8_t*)ps_malloc(W*H/2);
  strip = (uint8_t*)ps_malloc(W*stripHeight/2);
  if (!page || !strip) sleepWeather(pendingSchedule, false, false);
  memset(page, 255, W*H/2); epd_init(); pinMode(0, INPUT_PULLUP);
  bool stationWake = cause == ESP_SLEEP_WAKEUP_EXT1 && (esp_sleep_get_ext1_wakeup_status() & (1ULL << BUTTON_1));
  if (!connection.ssid[0] || (!timer && !digitalRead(BUTTON_1) && cause == ESP_SLEEP_WAKEUP_UNDEFINED)) configureBoard();
  if (stationWake) {
    unsigned long held = millis();
    while (!digitalRead(BUTTON_1) && millis() - held < 2000) delay(10);
    if (!digitalRead(BUTTON_1)) configureBoard();
  }

  WeatherSnapshot cached{}, fresh{};
  bool haveCache = loadWeatherCache(cached);
  bool updated = false;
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
      diagnosticRecord(DiagnosticType::ClockStart);
      configTime(0, 0, "pool.ntp.org", "time.google.com");
      start = millis();
      while (!weatherClockValid(time(nullptr)) && millis() - start < 10000) delay(50);
      bool synced = weatherClockValid(time(nullptr));
      diagnosticRecord(DiagnosticType::ClockEnd, synced ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
                       synced ? DiagnosticCode::None : DiagnosticCode::Timeout);
      if (synced) {
        if (!pendingSchedule.clockValid) pendingSchedule = weatherSchedule(time(nullptr), lastMorning);
        DiagnosticCode failure;
        updated = fetchWeather(fresh, failure);
        diagnosticRecord(DiagnosticType::Stage, updated ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
                         updated ? DiagnosticCode::None : failure);
      }
      diagnosticFlush(connection.url);
    }
    WiFi.mode(WIFI_OFF);
  } else diagnosticRecord(DiagnosticType::WifiEnd, DiagnosticOutcome::Error, DiagnosticCode::Unavailable);
  if (updated) { saveWeatherCache(fresh); cached = fresh; haveCache = true; }
  memset(page, 255, W*H/2);
  int mv = 0;
  for (int i = 0; i < 16; ++i) mv += analogReadMilliVolts(BATT_PIN);
  mv /= 8;
  int battery = mv < 2800 ? -1 : constrain((mv - 3300)/9, 0, 100);
  renderWeather(location, haveCache ? &cached : nullptr,
                updated ? WeatherView::Fresh : haveCache ? WeatherView::Stale : WeatherView::Unavailable, battery);
  showPage();
  sleepWeather(pendingSchedule, true, haveCache);
}

void loop() { delay(1000); }
