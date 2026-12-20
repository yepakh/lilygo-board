#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <time.h>
#include <esp_adc_cal.h>
#include <string.h>
#include <LilyGoSetup.h>
#include "LilyGoDisplay.h"
#include "bus_config.h"
#include "bus_response.h"
#include "bus_sleep.h"
#include "bus_display.h"
#include "roots.h"

constexpr int stationButton = 21;
constexpr int refreshButton = 0;
constexpr size_t maxResponseBytes = 98304;
constexpr const char* localZone = "CET-1CEST,M3.5.0,M10.5.0/3";


Preferences busPrefs;
BusSettings settings = {{"33000736", "33000733"}, {"1", "4"}};


struct BusStore {
  unsigned char activeSlot() { return busPrefs.getUChar("active", 0) == 1 ? 1 : 0; }
  const char* key(unsigned char slot) { return slot ? "settings1" : "settings0"; }
  bool writeSlot(unsigned char slot, const char* value) {
    return busPrefs.putString(key(slot), value) == strlen(value);
  }
  bool slotMatches(unsigned char slot, const char* value) {
    return busPrefs.getString(key(slot), "") == value;
  }
  bool setActive(unsigned char slot) {
    return busPrefs.putUChar("active", slot) == sizeof(unsigned char)
      && busPrefs.getUChar("active", 2) == slot;
  }
};

void loadSettings() {
  BusStore store;
  BusSettings candidate{};
  String saved = busPrefs.getString(store.key(store.activeSlot()), "");
  if (parseBusSettings(saved.c_str(), candidate)) settings = candidate;

  Preferences incoming;
  if (!incoming.begin("fwconfig", true)) return;
  String record = incoming.getString("config", "");
  incoming.end();
  if (!parseBusSettings(record.c_str(), candidate)) return;
  if (record != saved && !stageBusSettings(store, record.c_str())) {
    Serial.println("Could not save BusScheduler settings.");
    return;
  }
  settings = candidate;
}

void showPage() {
  // GPIO0 is also the display shift-register strobe.
  pinMode(refreshButton, OUTPUT);
  epd_poweron();
  epd_clear();
  epd_draw_grayscale_image(epd_full_screen(), page);
  epd_poweroff_all();
  pinMode(refreshButton, INPUT_PULLUP);
}

BusRow rows[maxBusDepartures]{};
int rowCount = 0;
char stationTitle[128]{};
int adcVref = 1100;
class LimitedReader {
 public:
  explicit LimitedReader(Stream& input) : input(input), remaining(maxResponseBytes), started(millis()) {
    input.setTimeout(1000);
  }
  int read() {
    if (!remaining || millis() - started >= 15000) return -1;
    uint8_t c;
    if (input.readBytes(&c, 1) != 1) return -1;
    --remaining;
    return c;
  }
  size_t readBytes(char* buffer, size_t length) {
    if (length > remaining) length = remaining;
    size_t n = 0;
    while (n < length) {
      int c = read();
      if (c < 0) break;
      buffer[n++] = static_cast<char>(c);
    }
    return n;
  }
 private:
  Stream& input;
  size_t remaining;
  unsigned long started;
};

bool fetchPage(int stop, time_t requestTime, time_t& lastTime) {
  WiFiClientSecure tls;
  tls.setCACert(roots);
  tls.setHandshakeTimeout(8);
  HTTPClient http;
  http.useHTTP10(true);
  http.setConnectTimeout(8000);
  http.setTimeout(8000);
  tm local{};
  char when[32] = "";
  if (!localtime_r(&requestTime, &local) || !strftime(when, sizeof when, "%FT%T", &local)) return false;
  String url = String("https://webapi.vvo-online.de/dm?stopid=") + settings.id[stop]
    + "&format=json&limit=8&time=" + when;
  if (!http.begin(tls, url)) return false;
  int code = http.GET();
  if (code != HTTP_CODE_OK || http.getSize() > static_cast<int>(maxResponseBytes)) {
    http.end();
    return false;
  }
  StaticJsonDocument<768> filter;
  filter["Name"] = true;
  filter["Place"] = true;
  filter["Status"]["Code"] = true;
  JsonObject row = filter["Departures"].createNestedObject();
  for (const char* key : {"LineName", "Direction", "State", "ScheduledTime", "RealTime"}) row[key] = true;
  row["Platform"]["Name"] = true;
  DynamicJsonDocument data(24576);
  LimitedReader reader(http.getStream());
  DeserializationError error = deserializeJson(data, reader, DeserializationOption::Filter(filter));
  http.end();
  if (error) return false;
  BusRow batch[maxBusDepartures]{};
  int count = 0;
  if (!parseBusDepartures(data, settings.platform[stop], time(nullptr), stationTitle, batch, count, &lastTime)) return false;
  for (int i = 0; i < count && rowCount < maxBusDepartures; ++i) rows[rowCount++] = batch[i];
  return true;
}

bool fetchDepartures(int stop) {
  time_t requested = time(nullptr);
  for (int pageIndex = 0; pageIndex < 4 && rowCount < maxBusDepartures; ++pageIndex) {
    time_t lastTime = 0;
    if (!fetchPage(stop, requested, lastTime)) return pageIndex != 0;
    if (!lastTime || lastTime < requested) break;
    requested = lastTime + 60;
  }
  return true;
}

void calibrateBattery() {
  esp_adc_cal_characteristics_t characteristics;
  esp_adc_cal_value_t type = esp_adc_cal_characterize(ADC_UNIT_2, ADC_ATTEN_DB_12,
      ADC_WIDTH_BIT_12, 1100, &characteristics);
  if (type == ESP_ADC_CAL_VAL_EFUSE_VREF) adcVref = characteristics.vref;
}

void renderBoard(bool available) {
  memset(page, 255, W * H / 2);
  if (!available) {
    int32_t x = 10, y = 40;
    write_string(&FiraSans, "Failed to get station info", &x, &y, page);
  } else {
    float voltage = (analogRead(BATT_PIN) / 4095.0f) * 2.0f * 3.3f * (adcVref / 1000.0f);
    int percent = constrain(int((voltage - 3.5f) * 100 / (4.35f - 3.5f)), 0, 100);
    char battery[16];
    snprintf(battery, sizeof battery, "%d%%", percent);
    auto draw = [](int32_t x, int32_t y, const char* text) {
      // The font driver expects complete UTF-8 sequences.
      char safe[256];
      copyBusLabel(safe, sizeof safe, text);
      write_string(&FiraSans, safe, &x, &y, page);
    };
    drawOriginalBusBoard(draw, stationTitle, rows, rowCount, time(nullptr), battery, FiraSans.advance_y);
  }
  showPage();
}

void sleepBoard() {
  WiFi.mode(WIFI_OFF);
  // A held button must be released before it can be used as a wake source.
  unsigned long start = millis();
  while ((!digitalRead(stationButton) || !digitalRead(refreshButton)) && millis()-start < 500) delay(10);
  BusWakePlan plan = busWakePlan(digitalRead(stationButton), digitalRead(refreshButton));
  if (plan.pins) esp_sleep_enable_ext1_wakeup(plan.pins, ESP_EXT1_WAKEUP_ANY_LOW);
  if (plan.retry) esp_sleep_enable_timer_wakeup(30ULL * 1000000);
  busPrefs.end();
  Serial.flush();
  esp_deep_sleep_start();
}

void setup() {
  uint64_t wakePins = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1
    ? esp_sleep_get_ext1_wakeup_status() : 0;
  rtc_gpio_deinit(GPIO_NUM_21);
  rtc_gpio_deinit(GPIO_NUM_0);
  Serial.begin(115200);
  pinMode(stationButton, INPUT_PULLUP);
  pinMode(refreshButton, INPUT_PULLUP);
  WiFi.persistent(false);
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {
    // Re-arm released buttons without changing stops or refreshing the display.
    sleepBoard();
    return;
  }
  setenv("TZ", localZone, 1);
  tzset();
  bool storage = busPrefs.begin("busscheduler", false);
  int mode = storage ? busMode(busPrefs.getInt("mode", 0)) : 0;
  if (storage) {
    loadSettings();
    if (wakePins & (1ULL << stationButton)) {
      mode = nextBusMode(mode);
      if (busPrefs.putInt("mode", mode) != sizeof(int32_t)) Serial.println("Could not save stop selection.");
    }
  }

  page = static_cast<uint8_t*>(ps_malloc(W * H / 2));
  if (!page) {
    free(page);
    sleepBoard();
  }
  epd_init();
  calibrateBattery();
  pinMode(refreshButton, INPUT_PULLUP);

  Preferences shared;
  ConnectionSettings connection{};
  if (shared.begin("dashboard", true)) {
    connection = readConnection(shared);
    shared.end();
  }
  const char* status = nullptr;
  if (!connection.ssid[0]) {
    status = "Configure Wi-Fi in updater";
  } else {
    WiFi.mode(WIFI_STA);
    WiFi.begin(connection.ssid, connection.password);
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis()-start < 12000) delay(50);
    if (WiFi.status() != WL_CONNECTED) {
      status = "Wi-Fi offline";
    } else {
      configTzTime(localZone, "pool.ntp.org", "time.google.com");
      tm local{};
      if (!getLocalTime(&local, 10000)) status = "Clock sync failed";
      else if (!fetchDepartures(mode)) status = "Departures unavailable";
      else if (!rowCount) status = "No upcoming departures";
    }
  }
  WiFi.mode(WIFI_OFF);
  renderBoard(status == nullptr || !strcmp(status, "No upcoming departures"));
  sleepBoard();
}

void loop() { delay(1000); }
