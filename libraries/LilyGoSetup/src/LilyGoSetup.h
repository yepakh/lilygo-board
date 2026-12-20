#pragma once

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <qrcode.h>
#include "LilyGoDisplay.h"
#include "LilyGoSetupConfig.h"

// Optional local build default. This file is ignored and is never required.
#if __has_include("LilyGoSetupLocal.h")
#include "LilyGoSetupLocal.h"
#endif
#ifndef LILYGO_DEFAULT_SERVICE_URL
#define LILYGO_DEFAULT_SERVICE_URL ""
#endif

void showPage();

inline String setupHtmlValue(String value) {
  value.replace("&", "&amp;");
  value.replace("\"", "&quot;");
  value.replace("<", "&lt;");
  value.replace(">", "&gt;");
  return value;
}

struct SetupStore {
  Preferences& prefs;
  bool exists() { return prefs.isKey("setupsel"); }
  unsigned char activeSlot() { return prefs.getUChar("setupsel", 0) == 1 ? 1 : 0; }
  const char* connectionKey(unsigned char slot) { return slot ? "setupc1" : "setupc0"; }
  const char* dashboardKey(unsigned char slot) { return slot ? "setupd1" : "setupd0"; }
  bool writeConnection(unsigned char slot, const ConnectionSettings& value) {
    return prefs.putBytes(connectionKey(slot), &value, sizeof value) == sizeof value;
  }
  bool connectionMatches(unsigned char slot, const ConnectionSettings& value) {
    ConnectionSettings check{};
    return prefs.getBytes(connectionKey(slot), &check, sizeof check) == sizeof check
      && !memcmp(&value, &check, sizeof value);
  }
  bool writeDashboard(unsigned char slot, const char* value) {
    prefs.putString(dashboardKey(slot), value);
    return prefs.isKey(dashboardKey(slot));
  }
  bool dashboardMatches(unsigned char slot, const char* value) {
    return prefs.getString(dashboardKey(slot)) == value;
  }
  bool activate(unsigned char slot) {
    return prefs.putUChar("setupsel", slot) == sizeof(unsigned char)
      && prefs.getUChar("setupsel", 2) == slot;
  }
};

inline ConnectionSettings readConnection(Preferences& prefs) {
  SetupStore store{prefs};
  ConnectionSettings value{};
  if (store.exists() && prefs.getBytesLength(store.connectionKey(store.activeSlot())) == sizeof value
      && prefs.getBytes(store.connectionKey(store.activeSlot()), &value, sizeof value) == sizeof value
      && validConnectionRecord(value)) return value;

  // Read the original Dashboard keys until the first shared setup save.
  value = ConnectionSettings{};
  value.version = connectionVersion;
  copyConnectionField(value.ssid, sizeof value.ssid, prefs.getString("ssid").c_str());
  copyConnectionField(value.password, sizeof value.password, prefs.getString("pass").c_str());
  copyConnectionField(value.url, sizeof value.url, prefs.getString("serviceurl", LILYGO_DEFAULT_SERVICE_URL).c_str());
  return value;
}

inline String readSetupDashboard(Preferences& prefs) {
  SetupStore store{prefs};
  return store.exists() ? prefs.getString(store.dashboardKey(store.activeSlot())) : "";
}

inline bool saveSetup(Preferences& prefs, const ConnectionSettings& connection, const char* dashboard) {
  SetupStore store{prefs};
  return stageSetup(store, connection, dashboard);
}

struct LegacyWifiStore {
  Preferences& prefs;
  bool readLegacy(ConnectionSettings& value) {
    return copyConnectionField(value.ssid, sizeof value.ssid, prefs.getString("ssid").c_str())
      && copyConnectionField(value.password, sizeof value.password, prefs.getString("pass").c_str());
  }
  bool writeLegacy(const char* key, const char* value) {
    prefs.putString(key, value);
    return prefs.isKey(key) && prefs.getString(key) == value;
  }
};
static int setupQrCenter;
inline void drawSetupCode(esp_qrcode_handle_t code) {
  int size = esp_qrcode_get_size(code);
  int scale = 270 / size;
  if (!scale) return;
  int half = size * scale / 2;
  for (int y = 0; y < size; ++y)
    for (int x = 0; x < size; ++x)
      if (esp_qrcode_get_module(code, x, y))
        epd_fill_rect(setupQrCenter-half+x*scale, H/2-half+y*scale, scale, scale, 0, page);
}

inline bool showSetupScreen(const char* baseVersion = nullptr) {
  WiFi.disconnect();
  WiFi.mode(WIFI_AP);
  char pass[13];
  snprintf(pass, sizeof pass, "%08X%04X", esp_random(), esp_random() & 65535);
  if (!WiFi.softAP("LilyGo-Setup", pass)) return false;
  String address = "http://" + WiFi.softAPIP().toString();
  String wifiCode = "WIFI:T:WPA;S:LilyGo-Setup;P:" + String(pass) + ";;";
  memset(page, 255, W*H/2);
  esp_qrcode_config_t qr = ESP_QRCODE_CONFIG_DEFAULT();
  qr.display_func = drawSetupCode;
  qr.qrcode_ecc_level = ESP_QRCODE_ECC_MED;
  setupQrCenter = W/4;
  if (esp_qrcode_generate(&qr, wifiCode.c_str()) != ESP_OK) return false;
  setupQrCenter = W*3/4;
  if (esp_qrcode_generate(&qr, address.c_str()) != ESP_OK) return false;
  epd_draw_vline(W/2, baseVersion ? 110 : 32, H - (baseVersion ? 142 : 64), 0, page);
  label(W/4,baseVersion ? 100 : 72,"1. Join Wi-Fi",100,1);
  label(W*3/4,baseVersion ? 100 : 72,"2. Open setup",100,1);
  label(W/4,467,"LilyGo-Setup",76,1);
  label(W/4,508,("Password: "+String(pass)).c_str(),64,1);
  label(W*3/4,467,address.c_str(),76,1);
  label(W*3/4,508,"Stay on LilyGo-Setup",64,1);
  if (baseVersion) {
    char first[25], second[25];
    splitSetupVersion(baseVersion, first, second);
    label(W/4,40,"Base firmware",42,1);
    label(W*3/4,second[0] ? 25 : 40,first,42,1);
    if (second[0]) label(W*3/4,50,second,42,1);
  }
  showPage();
  return true;
}

// Extra fields and their save handler let Dashboard retain its own settings.
// The exit callback is polled only after the setup button has been released.
enum class SetupResult { Saved, Exit, Timeout, Failed };
inline SetupResult runLilyGoSetup(Preferences& prefs, const String& extraFields,
                                  bool (*prepareExtra)(WebServer&, String&), bool (*exitRequested)(),
                                  bool requireUrl = true, const char* baseVersion = nullptr) {
  if (!showSetupScreen(baseVersion)) { WiFi.mode(WIFI_OFF); return SetupResult::Failed; }
  ConnectionSettings current = readConnection(prefs);
  String dashboard = readSetupDashboard(prefs);
  WebServer server(80);
  unsigned long lastActivity = millis();
  bool saved = false;
  server.on("/", HTTP_GET, [&]() {
    lastActivity = millis();
    String html = R"HTML(<!doctype html><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1">
<style>body{font:17px system-ui;max-width:430px;margin:2em auto;padding:0 16px}input,button{box-sizing:border-box;display:block;width:100%;padding:10px;font:inherit;margin:5px 0 16px}button{background:#123a38;color:white;border:0}</style>
<h2>LilyGo setup</h2><form method=post action=/save>
2.4 GHz Wi-Fi name<input name=ssid value="@ssid@" required maxlength=32>
Password (leave blank to keep saved password for the same Wi-Fi)<input name=pass type=password maxlength=63 autocomplete=new-password>
Firmware manager URL (HTTP)<input name=url type=url @required@ maxlength=160 value="@url@">
@extra@
<button>Save and restart</button></form>)HTML";
    html.replace("@required@", requireUrl ? "required" : "");
    html.replace("@ssid@", setupHtmlValue(current.ssid));
    html.replace("@url@", setupHtmlValue(current.url));
    html.replace("@extra@", extraFields);
    server.send(200, "text/html", html);
  });
  server.on("/save", HTTP_POST, [&]() {
    lastActivity = millis();
    String ssid = server.arg("ssid"), pass = server.arg("pass"), url = server.arg("url");
    if (!validWifiFields(ssid.c_str(), pass.c_str(), url.c_str(), requireUrl)) {
      server.send(400, "text/plain", "Invalid Wi-Fi name or HTTP service URL"); return;
    }
    String nextDashboard = dashboard;
    if (prepareExtra && !prepareExtra(server, nextDashboard)) {
      server.send(400, "text/plain", "Invalid application settings"); return;
    }
    ConnectionSettings next{};
    if (!makeConnection(next, current, ssid.c_str(), pass.c_str(), url.c_str(), requireUrl)
        || !saveSetup(prefs, next, nextDashboard.c_str())) {
      server.send(500, "text/plain", "Could not save connection settings"); return;
    }
    server.send(200, "text/plain", "Saved. The board will restart.");
    saved = true;
  });
  server.begin();
  constexpr unsigned long timeoutMs = 5UL * 60 * 1000;
  SetupResult result = SetupResult::Timeout;
  while (millis() - lastActivity < timeoutMs) {
    server.handleClient();
    if (saved) { delay(700); result = SetupResult::Saved; break; }
    if (exitRequested && exitRequested()) { result = SetupResult::Exit; break; }
    delay(10);
  }
  server.stop();
  WiFi.mode(WIFI_OFF);
  return result;
}
