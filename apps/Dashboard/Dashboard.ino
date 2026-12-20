#include <WiFi.h>
#include <Wire.h>
#include <driver/rtc_io.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include "utilities.h"
#include "roots.h"
#include "display.h"
#include "manager_config.h"
#include "settings_storage.h"
#include <LilyGoSetup.h>
#include <LilyGoDiagnostics.h>

constexpr int maxDepartures = 6;
RTC_DATA_ATTR int stop = 0;
RTC_DATA_ATTR int lastChannel = 0;
RTC_DATA_ATTR time_t forecastAt = 0;
RTC_DATA_ATTR int degrees, rain, weatherCode;
Preferences prefs;
ConnectionSettings connection{};
DynamicJsonDocument dashboardSettings(3072);

struct DashboardSettingsStore {
  unsigned char activeSlot() { return prefs.getUChar("settingssel", 0) == 1 ? 1 : 0; }
  const char* key(unsigned char slot) { return slot ? "settings1" : "settings0"; }
  bool writeSlot(unsigned char slot, const char* value) {
    return prefs.putString(key(slot), value) == strlen(value);
  }
  bool slotMatches(unsigned char slot, const char* value) {
    return prefs.getString(key(slot), "") == value;
  }
  bool setActive(unsigned char slot) {
    return prefs.putUChar("settingssel", slot) == sizeof(unsigned char)
      && activeSlot() == slot;
  }
};

void loadDashboardSettings() {
  DashboardSettingsStore store;
  String record = readSetupDashboard(prefs);
  if (!record.length()) record = prefs.getString(store.key(store.activeSlot()), "");
  dashboardSettings.clear();
  if (record.length() && deserializeJson(dashboardSettings, record)) dashboardSettings.clear();
}

String dashboardSetting(const char* key, const String& fallback = "") {
  const char* storedKeys[] = {"lat", "lon", "a", "pa", "b", "pb"};
  const char* jsonKeys[] = {"latitude", "longitude", "stop_1_id", "stop_1_platform", "stop_2_id", "stop_2_platform"};
  for (int i = 0; i < 6; ++i) {
    if (!strcmp(key, storedKeys[i]) && dashboardSettings[jsonKeys[i]].is<const char*>())
      return dashboardSettings[jsonKeys[i]].as<String>();
  }
  return prefs.getString(key, fallback);
}
String ids[2], platforms[2], station, status;
struct Bus {
  String line, destination;
  time_t departure;
  int delayMinutes;
};
Bus buses[maxDepartures];
int countBus = 0;

String clockAt(time_t t, const char* fmt = "%H:%M") {
  char result[48];
  tm local;
  localtime_r(&t, &local);
  strftime(result, sizeof result, fmt, &local);
  return result;
}

time_t vvoTime(const char* raw) {
  if (!raw || strncmp(raw, "/Date(", 6)) return 0;
  return strtoll(raw + 6, nullptr, 10) / 1000;
}

bool fetch(const String& url, JsonDocument& out, JsonDocument& filter) {
  WiFiClientSecure tls;
  tls.setCACert(roots);
  tls.setHandshakeTimeout(8); // Seconds, independent of the HTTP read timeout.
  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(8000);
  if (!http.begin(tls, url)) return false;
  int code = http.GET();
  bool ok = code == 200 && !deserializeJson(out, http.getStream(), DeserializationOption::Filter(filter));
  Serial.printf("HTTP %d, JSON %s\n", code, ok ? "OK" : "failed");
  http.end();
  return ok;
}

void departures() {
  StaticJsonDocument<768> filter;
  filter["Name"] = true; filter["Status"]["Code"] = true;
  auto row = filter["Departures"].createNestedObject();
  for (auto k : {"LineName","Direction","State","RealTime","ScheduledTime"}) row[k] = true;
  row["Platform"]["Name"] = true;
  DynamicJsonDocument data(24576);
  if (!fetch("https://webapi.vvo-online.de/dm?stopid=" + ids[stop] + "&format=json&limit=40", data, filter)
      || data["Status"]["Code"] != "Ok") {
    status = "Departures unavailable";
    return;
  }
  station = data["Name"].as<String>();
  time_t now = time(nullptr);
  for (JsonObject item : data["Departures"].as<JsonArray>()) {
    if (item["State"] == "Cancelled") continue;
    if (platforms[stop].length() && platforms[stop] != (item["Platform"]["Name"] | "")) continue;
    time_t planned = vvoTime(item["ScheduledTime"]);
    time_t actual = vvoTime(item["RealTime"]);
    time_t due = actual ? actual : planned;
    if (due < now) continue;
    int pos = 0;
    while (pos < countBus && buses[pos].departure <= due) ++pos;
    if (pos == maxDepartures) continue;
    for (int j = min(maxDepartures-1,countBus); j > pos; --j) buses[j] = buses[j-1];
    buses[pos] = {item["LineName"].as<String>(), item["Direction"].as<String>(), due,
                  planned ? int(due-planned)/60 : 0};
    countBus = min(maxDepartures,countBus+1);
  }
  if (!countBus) status = "No upcoming departures";
}

void weather() {
  if (forecastAt && time(nullptr) - forecastAt < 900) return;
  StaticJsonDocument<512> data, filter;
  filter["current"] = true;
  String url = "https://api.open-meteo.com/v1/forecast?latitude=" + dashboardSetting("lat")
    + "&longitude=" + dashboardSetting("lon") + "&current=temperature_2m,precipitation_probability,weather_code";
  if (!fetch(url, data, filter)) return;
  auto current = data["current"];
  if (current["temperature_2m"].isNull() || current["precipitation_probability"].isNull()) return;
  degrees = roundf(current["temperature_2m"].as<float>());
  rain = current["precipitation_probability"];
  weatherCode = current["weather_code"];
  forecastAt = time(nullptr);
}

void showPage() {
  diagnosticRecord(DiagnosticType::DisplayStart);
  // GPIO0 doubles as the display shift-register strobe on the T5 S3.
  pinMode(0,OUTPUT);
  epd_poweron();
  epd_clear();
  epd_draw_grayscale_image(epd_full_screen(), page);
  epd_poweroff_all();
  pinMode(0,INPUT_PULLUP);
  diagnosticRecord(DiagnosticType::DisplayEnd, DiagnosticOutcome::Ok);
}

void fitLabel(int x, int y, String value, int size, int maxWidth) {
  // Fit long place names without splitting UTF-8 characters.
  int32_t pen = 5, base = baseline;
  memset(strip, 255, W * stripHeight / 2);
  writeln(&FiraSans, value.c_str(), &pen, &base, strip);
  while (pen > 920 && value.length()) {
    int end = value.length()-1;
    while (end && (value[end] & 0xC0) == 0x80) --end;
    value.remove(end);
    pen = 5;
    base = baseline;
    writeln(&FiraSans, value.c_str(), &pen, &base, strip);
  }
  label(x, y, value.c_str(), min(size, maxWidth*100/max(1,int(pen))));
}

void render(int battery) {
  time_t now = time(nullptr);
  bool synced = now > 1700000000;
  bool forecast = synced && forecastAt && now - forecastAt < 3600;
  label(margin,46,synced ? clockAt(now).c_str() : "--:--",88);
  if (synced) label(152,46,clockAt(now,"%A, %d %b").c_str(),72);
  if (forecast) {
    if (weatherCode <= 1) {
      epd_draw_circle(633,35,10,0,page);
      epd_draw_circle(633,35,9,0,page);
      for (int i=0;i<8;i++) {
        float a = i*PI/4;
        epd_draw_line(633+14*cos(a),35+14*sin(a),633+20*cos(a),35+20*sin(a),0,page);
      }
    } else cloud(633,35);
    label(776,46,(String(degrees)+"°C").c_str(),76,2);
  }
  label(rightEdge,46,battery < 0 ? "--" : (String(battery)+"%").c_str(),70,2);
  epd_draw_rect(801,25,36,21,0,page);
  epd_draw_rect(802,26,34,19,0,page);
  epd_fill_rect(837,31,4,9,0,page);
  if (battery > 0) epd_fill_rect(805,29,28*battery/100,13,0,page);
  for (int line : {71,H-71}) epd_fill_rect(margin,line,W-2*margin,2,0,page);
  fitLabel(margin,137,station,124,560);
  for (int i=0;i<countBus;i++) {
    Bus& b = buses[i];
    int row = 192 + 52*i;
    if (i % 2 == 0) epd_fill_rect(margin-8,row-39,W-2*margin+16,50,0xDD,page);
    fitLabel(margin,row,b.line,96,98);
    fitLabel(142,row,b.destination,94,500);
    label(rightEdge,row,clockAt(b.departure).c_str(),100,2);
    if (b.delayMinutes) {
      String delta = (b.delayMinutes > 0 ? "+" : "") + String(b.delayMinutes) + " min";
      label(rightEdge-135,row,delta.c_str(),68,2);
    }
  }
  if (status.length()) label(margin,260,status.c_str(),90);
  label(margin,H-26,stop ? "Stop 2 of 2" : "Stop 1 of 2",72);
  label(W/2,H-26,forecast ? ("Rain "+String(rain)+"%").c_str() : "Rain --",72,1);
  label(rightEdge,H-26,countBus ? ("Updated "+clockAt(now)).c_str() : "No live data",72,2);
  for (int dot : {275,656}) epd_fill_circle(dot,H-36,4,0,page);
  showPage();
}
// The touch connector is on the always-on supply. Only command a verified
// GT911, since some T5 boards have no touch panel or another I2C device.
void sleepTouch() {
  if (!Wire.begin(BOARD_SDA, BOARD_SCL)) return;
  Wire.setTimeOut(30);
  for (uint8_t address : {0x14, 0x5D}) {
    Wire.beginTransmission(address);
    Wire.write(0x81);
    Wire.write(0x40); // Product ID
    if (Wire.endTransmission(false) != 0 ||
        Wire.requestFrom(address, uint8_t(4)) != 4) continue;
    char id[4];
    Wire.readBytes(id, sizeof id);
    if (memcmp(id, "911", 3) != 0 || id[3] != 0) continue;

    pinMode(TOUCH_INT, OUTPUT_OPEN_DRAIN);
    digitalWrite(TOUCH_INT, LOW);
    delay(5);
    Wire.beginTransmission(address);
    Wire.write(0x80);
    Wire.write(0x40);
    Wire.write(0x05); // GT911 sleep command, INT must be low
    bool accepted = Wire.endTransmission() == 0;
    delay(60);
    pinMode(TOUCH_INT, INPUT);
    Serial.println(accepted ? "Touch sleep acknowledged" : "Touch sleep failed");
    break;
  }
  Wire.end();
}

volatile bool switchRequested = false;
volatile bool refreshRequested = false;
void IRAM_ATTR switchPressed() { switchRequested = true; }
void IRAM_ATTR refreshPressed() { refreshRequested = true; }

// Returns only when a new press cancels normal dashboard shutdown.
void sleepUntilButton(bool acceptPresses) {
  uint64_t pins = (1ULL << BUTTON_1) | 1ULL;
  if (acceptPresses) {
    // GPIO0 is a display strobe. Listen only after showPage restores input mode.
    // Keep the station interrupt active throughout shutdown.
    attachInterrupt(0,refreshPressed,FALLING);
    if (!digitalRead(0)) refreshRequested = true;
    if (!digitalRead(BUTTON_1)) switchRequested = true;
  } else {
    // Setup timeout, allocation failure, or a button already held for five
    // seconds. Avoid a wake loop on a key that never returns high.
    unsigned long start = millis();
    while ((!digitalRead(0) || !digitalRead(BUTTON_1)) && millis()-start < 500) delay(10);
    if (!digitalRead(0)) pins &= ~1ULL;
    if (!digitalRead(BUTTON_1)) pins &= ~(1ULL << BUTTON_1);
  }
  sleepTouch();
  // R8 and R46 on T5 S3 v2.3/v2.4 pull both inputs high.
  if (pins) esp_sleep_enable_ext1_wakeup(pins, ESP_EXT1_WAKEUP_ANY_LOW);
  Serial.printf("Awake %lu ms, wake mask %llx\n", millis(), (unsigned long long)pins);
  Serial.flush();
  if (acceptPresses) {
    detachInterrupt(0);
    if (!digitalRead(0)) refreshRequested = true;
    if (!digitalRead(BUTTON_1)) switchRequested = true;
    if (switchRequested || refreshRequested) {
      esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT1);
      return;
    }
  }
  esp_deep_sleep_start();
}

bool prepareDashboardSetup(WebServer& server, String& record) {
  for (auto k : {"a","b","lat","lon"}) if (!server.arg(k).length()) return false;
  DynamicJsonDocument updated(3072);
  updated["app"] = "dashboard";
  const char* fields[] = {"lat", "lon", "a", "pa", "b", "pb"};
  const char* names[] = {"latitude", "longitude", "stop_1_id", "stop_1_platform", "stop_2_id", "stop_2_platform"};
  const char* values[6];
  String input[6];
  for (int i = 0; i < 6; ++i) {
    input[i] = server.arg(fields[i]);
    values[i] = input[i].c_str();
    updated[names[i]] = input[i];
  }
  if (!validDashboardSetup(values)) return false;
  record = "";
  return !updated.overflowed() && serializeJson(updated, record);
}

bool setupReleased = false, setupPressed = false;
bool dashboardSetupExit() {
  if (!connection.ssid[0]) return false;
  bool pressed = !digitalRead(0) || !digitalRead(BUTTON_1);
  if (!pressed) {
    if (setupReleased && setupPressed) return true;
    setupReleased = true;
  } else if (setupReleased) setupPressed = true;
  return false;
}

void configureBoard() {
  detachInterrupt(BUTTON_1);
  setupReleased = setupPressed = false;
  String fields = R"HTML(<h3>Stops and weather</h3>First VVO stop ID<input value="@a@" name=a required pattern="[0-9]+" inputmode=numeric>
Platform (optional)<input name=pa value="@pa@">
Second VVO stop ID<input value="@b@" name=b required pattern="[0-9]+" inputmode=numeric>
Platform (optional)<input name=pb value="@pb@">
Weather latitude<input name=lat type=number step=any required min=-90 max=90 value="@lat@">
Weather longitude<input name=lon type=number step=any required min=-180 max=180 value="@lon@">
<p>Weather by Open-Meteo. Coordinates default to Dresden.</p>)HTML";
  for (auto k : {"a","b","pa","pb","lat","lon"}) {
    String fallback = !strcmp(k,"lat") ? "51.05" : !strcmp(k,"lon") ? "13.74" : "";
    fields.replace("@"+String(k)+"@", setupHtmlValue(dashboardSetting(k,fallback)));
  }
  SetupResult result = runLilyGoSetup(prefs, fields, prepareDashboardSetup, dashboardSetupExit, false);
  if (result == SetupResult::Saved || result == SetupResult::Exit) ESP.restart();
  // Remove expired credentials from the persistent e-paper image.
  memset(page,255,W*H/2);
  label(W/2,240,result == SetupResult::Failed ? "Setup failed" : "Setup timed out",100,1);
  label(W/2,320,"Hold the station button for setup",78,1);
  showPage();
  sleepUntilButton(false);
}

// Apply a manager deployment once, without changing Wi-Fi credentials.
void applyManagerConfig() {
  Preferences incoming;
  if (!incoming.begin("fwconfig", false)) return;
  String config = incoming.getString("config", "");
  if (!config.length()) { incoming.end(); return; }
  DynamicJsonDocument doc(3072);
  if (deserializeJson(doc, config) || strcmp(doc["app"] | "", "dashboard") != 0) {
    incoming.end();
    return;
  }
  const char* names[] = {"latitude", "longitude", "stop_1_id", "stop_1_platform", "stop_2_id", "stop_2_platform"};
  const char* values[6];
  for (int i = 0; i < 6; ++i) values[i] = doc[names[i]].as<const char*>();
  if (!validDashboardConfig(values)) {
    Serial.println("Invalid Dashboard configuration; keeping previous settings.");
    incoming.end();
    return;
  }
  if (saveSetup(prefs, readConnection(prefs), config.c_str())) {
    loadDashboardSettings();
    forecastAt = 0;
    incoming.remove("config");
    Serial.println("Dashboard configuration applied.");
  } else {
    Serial.println("Could not save Dashboard configuration.");
  }
  incoming.end();
}

void setup() {
  const uint64_t wakePins = esp_sleep_get_ext1_wakeup_status();
  rtc_gpio_deinit(GPIO_NUM_21);
  rtc_gpio_deinit(GPIO_NUM_0);
  Serial.begin(115200);
  diagnosticBegin(DiagnosticApp::Dashboard, nullptr, "1.0");
  diagnosticRecord(DiagnosticType::AppStart);
  pinMode(BUTTON_1,INPUT_PULLUP);
  pinMode(0,INPUT_PULLUP);
  bool setupHeld = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_UNDEFINED && !digitalRead(BUTTON_1);
  setenv("TZ","CET-1CEST,M3.5.0,M10.5.0/3",1); tzset();
  WiFi.persistent(false);
  prefs.begin("dashboard",false);
  // Apply the requested stops once, while keeping Wi-Fi and later edits intact.
  if (!prefs.getBool("stops2026",false)) {
    prefs.putString("a","33000736");
    prefs.putString("pa","1");
    prefs.putString("b","33000733");
    prefs.putString("pb","4");
    prefs.putBool("stops2026",true);
  }
  connection = readConnection(prefs);
  loadDashboardSettings();
  applyManagerConfig();
  page = (uint8_t*)ps_malloc(W*H/2);
  strip = (uint8_t*)ps_malloc(W*stripHeight/2);
  if (!page || !strip) sleepUntilButton(false);
  memset(page,255,W*H/2);
  epd_init();
  pinMode(0,INPUT_PULLUP);
  if (setupHeld || !connection.ssid[0]) configureBoard();
  switchRequested = (wakePins & (1ULL<<BUTTON_1)) || !digitalRead(BUTTON_1);
  refreshRequested = wakePins & 1ULL;
  attachInterrupt(BUTTON_1,switchPressed,FALLING);
  ids[0]=dashboardSetting("a"); ids[1]=dashboardSetting("b");
  platforms[0]=dashboardSetting("pa"); platforms[1]=dashboardSetting("pb");
  bool ready = false;
  for (;;) {
    bool change = switchRequested;
    bool manual = change || refreshRequested;
    if (manual) {
      unsigned long pressed = millis();
      while (!digitalRead(BUTTON_1) || !digitalRead(0)) {
        if (!digitalRead(BUTTON_1) && millis()-pressed >= 2000) configureBoard();
        if (millis()-pressed >= 5000) sleepUntilButton(false);
        delay(10);
      }
      delay(40);
      switchRequested = refreshRequested = false;
      if (change) stop ^= 1;
    }
    countBus = 0;
    status = "";
    station = stop ? "Stop 2" : "Stop 1";
    int mv = 0;
    for (int i=0;i<16;i++) mv += analogReadMilliVolts(BATT_PIN);
    mv /= 8;
    int battery = mv < 2800 ? -1 : constrain((mv-3300)/9,0,100);
    unsigned long wifiStart = millis();
    diagnosticRecord(DiagnosticType::WifiStart);
    WiFi.mode(WIFI_STA);
    // A channel hint changes scan order without pinning a specific router.
    WiFi.begin(connection.ssid,connection.password,lastChannel);
    unsigned long start = millis();
    while (WiFi.status()!=WL_CONNECTED && millis()-start<12000 && !switchRequested) delay(50);
    bool connected = WiFi.status()==WL_CONNECTED;
    diagnosticRecord(DiagnosticType::WifiEnd,
        connected ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
        connected ? DiagnosticCode::None : DiagnosticCode::Network);
    if (connected) diagnosticFlush(connection.url);
    if (connected) lastChannel = WiFi.channel();
    else if (!switchRequested) lastChannel = 0;
    if (connected && !switchRequested) {
      diagnosticRecord(DiagnosticType::ClockStart);
      configTzTime("CET-1CEST,M3.5.0,M10.5.0/3","pool.ntp.org","time.google.com");
      tm local;
      bool synced = getLocalTime(&local,10000);
      diagnosticRecord(DiagnosticType::ClockEnd,
          synced ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
          synced ? DiagnosticCode::None : DiagnosticCode::Timeout);
      if (synced) {
        if (!switchRequested) departures();
        if (!switchRequested) weather();
      }
      else status = "Clock sync failed";
    } else status = "Wi-Fi offline";
    if (connected) diagnosticFlush(connection.url);
    WiFi.mode(WIFI_OFF);
    Serial.printf("Wi-Fi active %lu ms\n",millis()-wifiStart);
    if (!switchRequested) {
      memset(page,255,W*H/2);
      render(battery);
      if (!ready) {
        diagnosticRecord(DiagnosticType::AppReady, DiagnosticOutcome::Ok);
        ready = true;
      }
      sleepUntilButton(true);
    }
  }
}
void loop() { delay(1000); }
