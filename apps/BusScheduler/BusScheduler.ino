#include <WiFiClientSecure.h>
#include <LilyGoSetup.h>
#include <LilyGoDiagnostics.h>
#include <driver/rtc_io.h>
#include "bus_storage.h"
#include "bus_parse.h"
#include "bus_sleep.h"
#include "roots.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "time.h"
#include "epd_driver.h"
#include "firasans.h"
#include "esp_adc_cal.h"
#include <Preferences.h>

// #define DEBUG_VOLTAGE

const char* time_zone = "CET-1CEST,M3.5.0,M10.5.0/3";
BusSettings settings = {{"33000736", "33000733"}, {"1", "4"}};

const char* ntp_server_1 = "pool.ntp.org";
const char* ntp_server_2 = "time.nist.gov";
const int button_pin = 21;
const int boot_pin = 0;
const unsigned int departures_per_request = 8;
const unsigned int max_request_count = 4;
const unsigned int min_display_items = 6;
const unsigned int max_display_items = 6;

int vref = 1100;
Preferences prefs;

enum Mode {
  MODE_0 = 0,
  MODE_1 = 1,
  MODE_COUNT
};

struct Departure {
  String line_name;
  String direction;
  String platform;
  time_t scheduled_time;
  time_t real_time;
  String state;
};

struct StationInfo {
  String name;
  String place;
  Departure departures[max_display_items];
  unsigned int count = 0;
  time_t last_ts = 0;
};

String safeBusText(const char* text) {
  char safe[256];
  copyBusLabel(safe, sizeof safe, text);
  return String(safe);
}

String safeBusLine(const char* text, int maxWidth) {
  char safe[260];
  copyBusLabel(safe, sizeof safe, text);
  fitBusText(safe, maxWidth, [maxWidth](const char* value) {
    int32_t x = 0, y = 40, left, top, width, height;
    get_text_bounds(&FiraSans, value, &x, &y, &left, &top, &width, &height, nullptr);
    return height > 0 ? int(width) : maxWidth + 1;
  });
  return String(safe);
}

void sleepBoard() {
  pinMode(boot_pin, INPUT_PULLUP);
  unsigned long start = millis();
  while ((!digitalRead(button_pin) || !digitalRead(boot_pin)) && millis() - start < 500) delay(10);
  BusWakePlan plan = busWakePlan(digitalRead(button_pin), digitalRead(boot_pin));
  if (plan.pins) esp_sleep_enable_ext1_wakeup(plan.pins, ESP_EXT1_WAKEUP_ANY_LOW);
  if (plan.retry) esp_sleep_enable_timer_wakeup(30ULL * 1000000);
  prefs.end();
  Serial.flush();
  esp_deep_sleep_start();
}

void setup() {
  Serial.begin(115200);
  diagnosticBegin(DiagnosticApp::BusScheduler, nullptr, "1.0");
  diagnosticRecord(DiagnosticType::AppStart);
  rtc_gpio_deinit(GPIO_NUM_21);
  rtc_gpio_deinit(GPIO_NUM_0);
  pinMode(button_pin, INPUT_PULLUP);
  pinMode(boot_pin, INPUT_PULLUP);
  WiFi.persistent(false);
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {
    sleepBoard();
    return;
  }

  bool storage = prefs.begin("app", false);
  loadBusSettings(settings);
  epd_init();
  correct_refv();

  Mode mode = (Mode)busMode(storage ? prefs.getInt("mode", 0) : 0);
  uint64_t status = esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1
    ? esp_sleep_get_ext1_wakeup_status() : 0;
  if (status & (1ULL << button_pin)) {
    mode = switch_mode(mode);
    if (storage) prefs.putInt("mode", (int)mode);
  }

  Serial.printf("Processing mode: %i\n", mode);
  bool displayed = false;
  switch (mode) {
    case MODE_0:
      displayed = process_station_info(settings.id[0], settings.platform[0]);
      break;
    case MODE_1:
      displayed = process_station_info(settings.id[1], settings.platform[1]);
      break;
  }
  diagnosticRecord(DiagnosticType::AppReady,
      displayed ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
      displayed ? DiagnosticCode::None : DiagnosticCode::Unavailable);

  sleepBoard();
}

void correct_refv() {
  esp_adc_cal_characteristics_t adc_chars;
  esp_adc_cal_value_t val_type = esp_adc_cal_characterize(
    ADC_UNIT_2,
    ADC_ATTEN_DB_12,
    ADC_WIDTH_BIT_12,
    1100,
    &adc_chars);

  if (val_type == ESP_ADC_CAL_VAL_EFUSE_VREF) {
    Serial.printf("eFuse Vref: %umV\r\n", adc_chars.vref);
    vref = adc_chars.vref;
  }
}

bool wifi_on() {
  diagnosticRecord(DiagnosticType::WifiStart);
  Preferences shared;
  ConnectionSettings connection{};
  if (shared.begin("dashboard", true)) {
    connection = readConnection(shared);
    shared.end();
  }
  if (!connection.ssid[0]) {
    diagnosticRecord(DiagnosticType::WifiEnd, DiagnosticOutcome::Error, DiagnosticCode::Unavailable);
    return false;
  }
  const char* ssid = connection.ssid;
  const char* pass = connection.password;
  String bssid_str = prefs.getString("bssid", "");
  uint8_t* bssid_ptr = nullptr;
  uint8_t bssid_bytes[6];
  if (prefs.getString("cacheSsid", "") == ssid && bssid_str.length() == 17) {
    // parse "AA:BB:CC:DD:EE:FF" into bytes
    int parsed = sscanf(bssid_str.c_str(), "%hhx:%hhx:%hhx:%hhx:%hhx:%hhx",
           &bssid_bytes[0], &bssid_bytes[1], &bssid_bytes[2],
           &bssid_bytes[3], &bssid_bytes[4], &bssid_bytes[5]);
    if (parsed == 6) bssid_ptr = bssid_bytes;
  }

  bool is_fast_connect = false;
  if (bssid_ptr != nullptr) {
    is_fast_connect = true;

    int channel = prefs.getInt("channel");
    IPAddress ip, gateway, subnet;

    bool valid = ip.fromString(prefs.getString("ip", ""))
      && gateway.fromString(prefs.getString("gateway", ""))
      && subnet.fromString(prefs.getString("subnet", ""));
    if (valid) WiFi.config(ip, gateway, subnet, gateway);

    Serial.print("Fast Connecting to WiFi\n");
    WiFi.begin(ssid, pass, channel, bssid_ptr);
  } else {
    Serial.print("Connecting to WiFi\n");
    WiFi.begin(ssid, pass);
  }

  unsigned long start = millis();
  unsigned long timeout = is_fast_connect ? 3000 : 12000;

  while (WiFi.status() != WL_CONNECTED && millis() - start < timeout) {
    Serial.print(".");
    delay(50);
  }

  if (WiFi.status() != WL_CONNECTED && is_fast_connect) {
    is_fast_connect = false;
    WiFi.disconnect();
    WiFi.config(INADDR_NONE, INADDR_NONE, INADDR_NONE);
    WiFi.begin(ssid, pass);
    Serial.print("Fast connect failed, reconnecting\n");
    start = millis();
    timeout = 10000;

    while (WiFi.status() != WL_CONNECTED && millis() - start < timeout) {
      Serial.print(".");
      delay(100);
    }
  }

  bool connected = WiFi.status() == WL_CONNECTED;
  diagnosticRecord(DiagnosticType::WifiEnd,
      connected ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
      connected ? DiagnosticCode::None : DiagnosticCode::Network);
  if (connected) {
    diagnosticFlush(connection.url);
    Serial.println("\nConnected to the WiFi network");

    if (!is_fast_connect) {
      prefs.putString("cacheSsid", ssid);
      prefs.putString("bssid", WiFi.BSSIDstr());
      prefs.putInt("channel", WiFi.channel());
      prefs.putString("ip", WiFi.localIP().toString());
      prefs.putString("gateway", WiFi.gatewayIP().toString());
      prefs.putString("subnet", WiFi.subnetMask().toString());
    }

    diagnosticRecord(DiagnosticType::ClockStart);
    unsigned long start = millis();
    unsigned long timeout = 5000;
    configTzTime(time_zone, ntp_server_1, ntp_server_2);
    time_t now = 0;
    while (now < 1000000000 && millis() - start < timeout) {
      time(&now);
      delay(50);
    }
    bool synced = now >= 1000000000;
    diagnosticRecord(DiagnosticType::ClockEnd,
        synced ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
        synced ? DiagnosticCode::None : DiagnosticCode::Timeout);
    diagnosticFlush(connection.url);
  } else if (WiFi.status() == WL_NO_SSID_AVAIL) {
    Serial.println("\nNetwork not found");
  } else {
    Serial.println("\nFailed to connect");
  }
  return WiFi.status() == WL_CONNECTED && time(nullptr) >= 1000000000;
}

Mode switch_mode(Mode current) {
  int next = (current + 1) % MODE_COUNT;
  return (Mode)next;
}

bool process_station_info(const char* station_id, const char* platform_filter) {
  Serial.println("process_station_info start");

  epd_poweron();
  epd_clear();
  bool online = wifi_on();

  time_t now;
  time(&now);

  // get first part of request
  String json = online ? request_station_info(station_id, now) : "";
  StationInfo info = parse_station_info(json, platform_filter, max_display_items);
  Serial.println("Initial station info:\n");
  log_station_info(info);
  diagnosticRecord(DiagnosticType::DisplayStart);

  int32_t cursor_x = 10;
  int32_t cursor_y = 40;
  if (info.name == "") {
    Serial.println("Failed to get station info");
    write_string((GFXfont*)&FiraSans, "Failed to get station info", &cursor_x, &cursor_y, NULL);
    WiFi.disconnect(true);
    epd_poweroff_all();
    diagnosticRecord(DiagnosticType::DisplayEnd, DiagnosticOutcome::Ok);
    return false;
  }

  //print the title
  String station_title = get_station_title(info);
  Serial.println(station_title);
  write_string((GFXfont*)&FiraSans, station_title.c_str(), &cursor_x, &cursor_y, NULL);

  //print the time
  cursor_x = 10;
  cursor_y = EPD_HEIGHT - 10;
  String curr_time = get_time_string(now);
  Serial.println(curr_time);
  write_string((GFXfont*)&FiraSans, curr_time.c_str(), &cursor_x, &cursor_y, NULL);

  //print the battery
  cursor_x = EPD_WIDTH - 100;
  cursor_y = EPD_HEIGHT - 10;
  String bat_pct = get_battery_pct();
  Serial.printf("Battery pct: %s\n", bat_pct.c_str());
  write_string((GFXfont*)&FiraSans, bat_pct.c_str(), &cursor_x, &cursor_y, NULL);

  //print first batch of departure
  cursor_x = 50;
  cursor_y = 100;
  String departs = get_departures(info, 1, max_display_items);
  Serial.println(departs);
  write_string((GFXfont*)&FiraSans, departs.c_str(), &cursor_x, &cursor_y, NULL);

  //fetch extra departures
  int request_counter = 1;
  int items_count = info.count;
  time_t last_ts = info.last_ts;
  if (info.count > 0 && info.last_ts == info.departures[info.count - 1].scheduled_time) {
    last_ts += 60;
  }

  while (items_count < min_display_items && request_counter++ < max_request_count) {
    int items_to_fetch = max_display_items - items_count;
    json = request_station_info(station_id, last_ts);
    info = parse_station_info(json, platform_filter, items_to_fetch);
    if (info.name == "" || !info.last_ts || info.last_ts < last_ts) break;
    Serial.println("Extra station info:\n");
    log_station_info(info);

    cursor_x = 50;
    String departs = get_departures(info, items_count + 1, items_to_fetch);
    Serial.println(departs);
    write_string((GFXfont*)&FiraSans, departs.c_str(), &cursor_x, &cursor_y, NULL);

    items_count += info.count;
    last_ts = info.last_ts;
    if (info.count > 0 && info.last_ts == info.departures[info.count - 1].scheduled_time) {
      last_ts += 60;
    }
  }

  WiFi.disconnect(true);

  epd_poweroff_all();
  diagnosticRecord(DiagnosticType::DisplayEnd, DiagnosticOutcome::Ok);
  Serial.println("processButtonPress end");
  return true;
}

String get_battery_pct() {
  const float max_vol = 4.35;
  const float min_vol = 3.5;

  uint16_t v = analogRead(BATT_PIN);
  float battery_voltage = ((float)v / 4095.0) * 2.0 * 3.3 * (vref / 1000.0);
  Serial.printf("Battery voltage: %.2f\n", battery_voltage);

  int pct = (battery_voltage - min_vol) * 100 / (max_vol - min_vol);

#ifdef DEBUG_VOLTAGE
  int32_t cursor_x = EPD_WIDTH - 200;
  int32_t cursor_y = EPD_HEIGHT - 90;
  char data[32];
  sprintf(data, "%.2fV", battery_voltage);
  write_string((GFXfont*)&FiraSans, data, &cursor_x, &cursor_y, NULL);

  cursor_x = EPD_WIDTH - 200;
  cursor_y = EPD_HEIGHT - 50;
  sprintf(data, "UP: %i\%", pct);
  write_string((GFXfont*)&FiraSans, data, &cursor_x, &cursor_y, NULL);
#endif

  if (pct > 100) pct = 100;
  if (pct < 0) pct = 0;
  return String(pct) + "%";
}

String request_station_info(const char* station_id, time_t timestamp) {
  WiFiClientSecure tls;
  tls.setCACert(roots);
  tls.setHandshakeTimeout(8);
  HTTPClient http;
  http.useHTTP10(true);
  http.setConnectTimeout(8000);
  http.setTimeout(8000);

  char uri[256];
  int length = snprintf(uri, sizeof(uri),
    "https://webapi.vvo-online.de/dm?stopid=%s&format=json&limit=%u&time=%s",
    station_id, departures_per_request, get_iso_time(timestamp).c_str());
  if (length < 0 || static_cast<size_t>(length) >= sizeof uri || !http.begin(tls, uri)) return "";
  int httpCode = http.GET();
  int size = http.getSize();
  String payload;
  if (httpCode == HTTP_CODE_OK && size > 0 && size <= 32768) payload = http.getString();
  http.end();
  return payload;
}

StationInfo parse_station_info(const String& input, const char* platform_filter, int departures_to_parse) {
  StationInfo info;

  DynamicJsonDocument doc(16384);
  DeserializationError error = deserializeJson(doc, input);

  if (error) {
    Serial.print("deserializeJson() failed: ");
    Serial.println(error.c_str());
    return StationInfo{};
  }

  if (!validBusResponse(doc)) return StationInfo{};
  info.name = safeBusText(doc["Name"].as<const char*>());
  info.place = safeBusText(doc["Place"].as<const char*>());

  for (JsonObject departure : doc["Departures"].as<JsonArray>()) {
    if (info.count >= max_display_items || info.count >= static_cast<unsigned int>(departures_to_parse)) {
      break;
    }

    const time_t scheduled_time = convert_ms_timestamp(departure["ScheduledTime"]);
    if (scheduled_time) info.last_ts = scheduled_time;
    BusDepartureFields fields{};
    if (!parseBusDeparture(departure, platform_filter, fields)) continue;

    Departure dep;
    dep.platform = String(fields.platform ? fields.platform : "");
    dep.line_name = safeBusText(fields.line);
    dep.direction = safeBusText(fields.direction);
    dep.real_time = static_cast<time_t>(fields.actual);
    dep.scheduled_time = scheduled_time;
    dep.state = departure["State"].as<String>();

    info.departures[info.count++] = dep;
  }

  return info;
}

String get_station_title(const StationInfo& info) {
  char buf[128];
  snprintf(buf, sizeof(buf), "%s - %s", info.place.c_str(), info.name.c_str());
  return safeBusLine(buf, EPD_WIDTH - 10);
}

String get_departures(const StationInfo& info, unsigned int start_ind, unsigned int max_count) {
  char buf[1024];
  buf[0] = '\0';
  unsigned int bytes_written = 0;

  for (int i = 0; i < info.count && i < max_count; i++) {
    char line[260];
    snprintf(line, sizeof line, "%u) %s", i + start_ind, get_departure_info(info.departures[i]).c_str());
    String fitted = safeBusLine(line, EPD_WIDTH - 50);
    int written = snprintf(buf + bytes_written, sizeof(buf) - bytes_written, "%s\n", fitted.c_str());
    if (written < 0 || static_cast<size_t>(written) >= sizeof(buf) - bytes_written) {
      buf[bytes_written] = 0;
      break;
    }
    bytes_written += written;
  }

  return buf;
}

String get_departure_info(const Departure& dep) {
  String diffStr;
  int diff = (dep.real_time - dep.scheduled_time) / 60;
  if (dep.real_time != 0 && diff != 0) {
    diffStr = String(diff);

    if (diff > 0) {
      diffStr = '+' + diffStr;
    }

    diffStr += '\'';
  }

  char buf[256];
  if (diffStr.length() == 0) {
    snprintf(buf, sizeof(buf), "%s - %s: %s", dep.line_name.c_str(), dep.direction.c_str(), get_short_time_string(dep.scheduled_time).c_str());
  } else {
    snprintf(buf, sizeof(buf), "%s - %s: %s(%s)", dep.line_name.c_str(), dep.direction.c_str(), get_short_time_string(dep.scheduled_time).c_str(), diffStr.c_str());
  }
  return safeBusText(buf);
}

void log_station_info(const StationInfo& info) {
  Serial.printf("Station Place: %s\n", info.place.c_str());
  Serial.printf("Station Name: %s\n", info.name.c_str());
  Serial.printf("Station Last time: %s\n\n", get_time_string(info.last_ts).c_str());
  Serial.print("Departures\n");

  for (int i = 0; i < info.count; i++) {
    const Departure& dep = info.departures[i];

    Serial.printf("\tDeparture Line: %s\n", dep.line_name.c_str());
    Serial.printf("\tDeparture Direction: %s\n", dep.direction.c_str());
    Serial.printf("\tDeparture Platform: %s\n", dep.platform.c_str());
    Serial.printf("\tDeparture State: %s\n", dep.state.c_str());
    Serial.printf("\tDeparture Scheduled time: %s\n", get_time_string(dep.scheduled_time).c_str());
    Serial.printf("\tDeparture Real time: %s\n\n", get_time_string(dep.real_time).c_str());
  }
}

time_t convert_ms_timestamp(String ms_timestamp) {
  return static_cast<time_t>(busTimestamp(ms_timestamp.c_str()));
}

String get_iso_time(time_t ts) {
  tm* time = localtime(&ts);
  if (!time) return "";

  char time_buf[64];
  strftime(time_buf, sizeof(time_buf), "%FT%T", time);
  return time_buf;
}

String get_time_string(const time_t& seconds) {
  tm* time = localtime(&seconds);
  if (!time) return "";

  char time_buf[64];
  strftime(time_buf, sizeof(time_buf), "%b %d, %a %R", time);
  return time_buf;
}

String get_short_time_string(const time_t& seconds) {
  tm* time = localtime(&seconds);
  if (!time) return "";

  char time_buf[8];
  strftime(time_buf, sizeof(time_buf), "%R", time);
  return time_buf;
}

void loop() {
}
