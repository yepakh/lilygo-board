#include <WiFi.h>
#include <driver/rtc_io.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <WebServer.h>
#include <qrcode.h>
#include "utilities.h"
#include "roots.h"
#include "display.h"

constexpr int maxDepartures = 6;
RTC_DATA_ATTR int stop = 0;
RTC_DATA_ATTR time_t forecastAt = 0;
RTC_DATA_ATTR int degrees, rain, weatherCode;
Preferences prefs;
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
  for (auto k : {"LineName","Direction","State","RealTime","ScheduledTime","Mot"}) row[k] = true;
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
  String url = "https://api.open-meteo.com/v1/forecast?latitude=" + prefs.getString("lat")
    + "&longitude=" + prefs.getString("lon") + "&current=temperature_2m,precipitation_probability,weather_code";
  if (!fetch(url, data, filter)) return;
  auto current = data["current"];
  if (current["temperature_2m"].isNull() || current["precipitation_probability"].isNull()) return;
  degrees = roundf(current["temperature_2m"].as<float>());
  rain = current["precipitation_probability"];
  weatherCode = current["weather_code"];
  forecastAt = time(nullptr);
}

void showPage() {
  // GPIO0 doubles as the display shift-register strobe on the T5 S3.
  pinMode(0,OUTPUT);
  epd_poweron();
  epd_clear();
  epd_draw_grayscale_image(epd_full_screen(), page);
  epd_poweroff_all();
  pinMode(0,INPUT_PULLUP);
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
// The ESP32 encoder calls this synchronously for each setup code.
int qrCenter;
void drawSetupCode(esp_qrcode_handle_t code) {
  int size = esp_qrcode_get_size(code);
  int scale = 270 / size;
  int half = size * scale / 2;
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x)
      if (esp_qrcode_get_module(code, x, y))
        epd_fill_rect(qrCenter-half+x*scale, H/2-half+y*scale, scale, scale, 0, page);
}

String formValue(String value) {
  value.replace("&","&amp;");
  value.replace("\"","&quot;");
  value.replace("<","&lt;");
  value.replace(">","&gt;");
  return value;
}

void configureBoard() {
  WiFi.disconnect();
  memset(page,255,W*H/2);
  char pass[13];
  snprintf(pass,sizeof pass,"%08X%04X",esp_random(),esp_random() & 65535);
  WiFi.mode(WIFI_AP);
  WiFi.softAP("LilyGo-Setup", pass);
  esp_qrcode_config_t qr = ESP_QRCODE_CONFIG_DEFAULT();
  qr.display_func = drawSetupCode;
  qr.qrcode_ecc_level = ESP_QRCODE_ECC_MED;
  qrCenter = W/4;
  String wifiCode = "WIFI:T:WPA;S:LilyGo-Setup;P:" + String(pass) + ";;";
  esp_qrcode_generate(&qr, wifiCode.c_str());
  qrCenter = W*3/4;
  esp_qrcode_generate(&qr, "http://192.168.4.1/");
  epd_draw_vline(W/2, 32, H-64, 0, page);
  label(W/4,72,"1. Join Wi-Fi",100,1);
  label(W*3/4,72,"2. Open setup",100,1);
  label(W/4,467,"LilyGo-Setup",76,1);
  label(W/4,508,("Password: "+String(pass)).c_str(),64,1);
  label(W*3/4,467,"http://192.168.4.1",76,1);
  label(W*3/4,508,"Stay on LilyGo-Setup",64,1);
  showPage();
  WebServer server(80);
  server.on("/",HTTP_GET,[&](){
    String html = R"HTML(<!doctype html><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1">
<style>body{font:17px system-ui;max-width:430px;margin:2em auto;padding:0 16px}input,button{box-sizing:border-box;display:block;width:100%;padding:10px;font:inherit;margin:5px 0 16px}button{background:#123a38;color:white;border:0}</style>
<h2>LilyGo dashboard</h2><form method=post action=/save>
2.4 GHz Wi-Fi name<input name=ssid value="@ssid@" required maxlength=32>
Password (leave blank to keep saved password)<input name=pass type=password maxlength=63>
<h3>Stops and weather</h3>First VVO stop ID<input value="@a@" name=a required pattern="[0-9]+" inputmode=numeric>
Platform (optional)<input name=pa value="@pa@">
Second VVO stop ID<input value="@b@" name=b required pattern="[0-9]+" inputmode=numeric>
Platform (optional)<input name=pb value="@pb@">
Weather latitude<input name=lat type=number step=any required min=-90 max=90 value="@lat@">
Weather longitude<input name=lon type=number step=any required min=-180 max=180 value="@lon@">
<button>Save and restart</button></form>Weather by Open-Meteo. Coordinates default to Dresden.)HTML";
    for (auto k : {"a","b","pa","pb","lat","lon","ssid"}) {
      String fallback = !strcmp(k,"lat") ? "51.05" : !strcmp(k,"lon") ? "13.74" : "";
      html.replace("@"+String(k)+"@",formValue(prefs.getString(k,fallback)));
    }
    server.send(200,"text/html",html);
  });
  server.on("/save",HTTP_POST,[&](){
    for (auto k : {"ssid","a","b","lat","lon"}) {
      if (!server.arg(k).length()) { server.send(400,"text/plain","Missing field"); return; }
    }
    if (server.arg("pass").length() || server.arg("ssid") != prefs.getString("ssid"))
      prefs.putString("pass",server.arg("pass"));
    for (auto k : {"ssid","a","pa","b","pb","lat","lon"}) prefs.putString(k,server.arg(k));
    server.send(200,"text/plain","Saved. The board will restart.");
    delay(700);
    ESP.restart();
  });
  server.begin();
  while (!digitalRead(BUTTON_1) || !digitalRead(0)) delay(10);
  while (true) {
    server.handleClient();
    if ((!digitalRead(0) || !digitalRead(BUTTON_1)) && prefs.getString("ssid").length()) {
      while (!digitalRead(0) || !digitalRead(BUTTON_1)) delay(10);
      ESP.restart();
    }
    delay(5);
  }
}

// Only the dedicated station button can interrupt a display update.
volatile bool switchRequested = false;
void IRAM_ATTR switchPressed() { switchRequested = true; }

void setup() {
  const uint64_t wakePins = esp_sleep_get_ext1_wakeup_status();
  rtc_gpio_deinit(GPIO_NUM_21);
  rtc_gpio_deinit(GPIO_NUM_0);
  Serial.begin(115200);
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
  page = (uint8_t*)ps_malloc(W*H/2);
  strip = (uint8_t*)ps_malloc(W*stripHeight/2);
  if (!page || !strip) return;
  memset(page,255,W*H/2);
  epd_init();
  pinMode(0,INPUT_PULLUP);
  if (setupHeld || !prefs.getString("ssid").length()) configureBoard();
  switchRequested = (wakePins & (1ULL<<BUTTON_1)) || !digitalRead(BUTTON_1);
  bool refreshRequested = wakePins & 1ULL;
  attachInterrupt(BUTTON_1,switchPressed,FALLING);
  ids[0]=prefs.getString("a"); ids[1]=prefs.getString("b");
  platforms[0]=prefs.getString("pa"); platforms[1]=prefs.getString("pb");
  do {
    bool change = switchRequested;
    bool manual = change || refreshRequested;
    if (manual) {
      unsigned long pressed = millis();
      while (!digitalRead(BUTTON_1) || !digitalRead(0)) {
        if (!digitalRead(BUTTON_1) && millis()-pressed >= 2000) configureBoard();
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
    WiFi.mode(WIFI_STA);
    WiFi.begin(prefs.getString("ssid").c_str(),prefs.getString("pass").c_str());
    unsigned long start = millis();
    while (WiFi.status()!=WL_CONNECTED && millis()-start<12000 && !switchRequested) delay(50);
    if (WiFi.status()==WL_CONNECTED) {
      configTzTime("CET-1CEST,M3.5.0,M10.5.0/3","pool.ntp.org","time.google.com");
      tm local;
      if (getLocalTime(&local,10000)) { departures(); weather(); }
      else status = "Clock sync failed";
    } else status = "Wi-Fi offline";
    WiFi.mode(WIFI_OFF);
    if (!switchRequested) {
      memset(page,255,W*H/2);
      render(battery);
      Serial.printf("Rendered stop %d, %d buses\n", stop+1, countBus);
    }
  } while (switchRequested);
  prefs.end();
  detachInterrupt(BUTTON_1);
  Serial.println("Sleeping until a button is pressed");
  Serial.flush();
  for (auto pin : {GPIO_NUM_21,GPIO_NUM_0}) {
    rtc_gpio_init(pin);
    rtc_gpio_set_direction(pin,RTC_GPIO_MODE_INPUT_ONLY);
    rtc_gpio_pulldown_dis(pin);
    rtc_gpio_pullup_en(pin);
  }
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);
  esp_sleep_enable_ext1_wakeup((1ULL<<BUTTON_1)|1ULL, ESP_EXT1_WAKEUP_ANY_LOW);
  esp_deep_sleep_start();
}
void loop() { delay(1000); }
