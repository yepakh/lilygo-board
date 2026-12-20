#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <time.h>
#include <LilyGoSetup.h>
#include "LilyGoDisplay.h"
#include "bus_config.h"
#include "bus_response.h"
#include "bus_sleep.h"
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
char stationName[29]{};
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

bool fetchDepartures(int stop) {
  WiFiClientSecure tls;
  tls.setCACert(roots);
  tls.setHandshakeTimeout(8);
  HTTPClient http;
  http.useHTTP10(true);
  http.setConnectTimeout(8000);
  http.setTimeout(8000);
  String url = String("https://webapi.vvo-online.de/dm?stopid=") + settings.id[stop]
    + "&format=json&limit=40";
  if (!http.begin(tls, url)) return false;
  int code = http.GET();
  if (code != HTTP_CODE_OK || http.getSize() > static_cast<int>(maxResponseBytes)) {
    http.end();
    return false;
  }
  StaticJsonDocument<768> filter;
  filter["Name"] = true;
  filter["Status"]["Code"] = true;
  JsonObject row = filter["Departures"].createNestedObject();
  for (const char* key : {"LineName", "Direction", "State", "ScheduledTime", "RealTime"}) row[key] = true;
  row["Platform"]["Name"] = true;
  DynamicJsonDocument data(24576);
  LimitedReader reader(http.getStream());
  DeserializationError error = deserializeJson(data, reader, DeserializationOption::Filter(filter));
  http.end();
  if (error) return false;
  return parseBusDepartures(data, settings.platform[stop], time(nullptr), stationName, rows, rowCount);
}

void fitBusLabel(int x, int y, const char* text, int scale, int maxWidth) {
  char clipped[29];
  copyBusLabel(clipped, sizeof clipped, text);
  while (*clipped) {
    memset(strip, 255, W * stripHeight / 2);
    int32_t pen = 5, base = baseline;
    writeln(&FiraSans, clipped, &pen, &base, strip);
    if ((pen + 10) * scale / 100 <= maxWidth) break;
    size_t n = strlen(clipped) - 1;
    while (n && (static_cast<unsigned char>(clipped[n]) & 0xC0) == 0x80) --n;
    clipped[n] = 0;
  }
  label(x, y, clipped, scale);
}

void renderBoard(int stop, const char* status) {
  memset(page, 255, W * H / 2);
  label(margin, 46, "Departures", 85);
  label(rightEdge, 46, stop ? "Stop 2 of 2" : "Stop 1 of 2", 72, 2);
  epd_fill_rect(margin, 70, W - 2*margin, 2, 0, page);
  fitBusLabel(margin, 137, stationName[0] ? stationName : (stop ? "Stop 2" : "Stop 1"), 110, W-2*margin);
  if (status) label(margin, 230, status, 90);
  for (int i = 0; i < rowCount; ++i) {
    int y = 192 + i * 52;
    if (i % 2 == 0) epd_fill_rect(margin-8, y-39, W-2*margin+16, 50, 0xDD, page);
    fitBusLabel(margin, y, rows[i].line, 96, 100);
    fitBusLabel(142, y, rows[i].direction, 94, 585);
    char clock[8] = "--:--";
    tm local{};
    if (localtime_r(&rows[i].scheduled, &local)) strftime(clock, sizeof clock, "%H:%M", &local);
    int delta = rows[i].actual ? int((rows[i].actual - rows[i].scheduled) / 60) : 0;
    if (delta && delta >= -99 && delta <= 99) {
      char delayText[8];
      snprintf(delayText, sizeof delayText, "%+d", delta);
      label(rightEdge-100, y, delayText, 65, 2);
    }
    label(rightEdge, y, clock, 100, 2);
  }
  epd_fill_rect(margin, H-71, W-2*margin, 2, 0, page);
  time_t now = time(nullptr);
  tm local{};
  char clock[16] = "--:--";
  if (now > 1700000000 && localtime_r(&now, &local)) strftime(clock, sizeof clock, "%H:%M", &local);
  label(margin, H-26, clock, 72);
  int mv = 0;
  for (int i = 0; i < 16; ++i) mv += analogReadMilliVolts(BATT_PIN);
  mv /= 8;
  char battery[16] = "Battery --";
  if (mv >= 2800) snprintf(battery, sizeof battery, "Battery %d%%", constrain((mv-3300)/9, 0, 100));
  label(W/2, H-26, battery, 72, 1);
  label(rightEdge, H-26, rowCount ? "Live departures" : "No live data", 72, 2);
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
  strip = static_cast<uint8_t*>(ps_malloc(W * stripHeight / 2));
  if (!page || !strip) {
    free(page); free(strip);
    sleepBoard();
  }
  epd_init();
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
  renderBoard(mode, status);
  sleepBoard();
}

void loop() { delay(1000); }
