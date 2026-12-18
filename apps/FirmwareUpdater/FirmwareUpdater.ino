#include <WiFi.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include "config.h"

void retry(const char* message) {
  Serial.println(message);
  delay(30000);
  ESP.restart();
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.println("Connecting to Wi-Fi...");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) delay(100);
  if (WiFi.status() != WL_CONNECTED) retry("Wi-Fi connection failed; retrying.");

  WiFiClient client;
  HTTPClient request;
  if (!request.begin(client, String(SERVICE_URL) + "/api/deployment")) retry("Cannot open deployment request.");
  int status = request.GET();
  if (status != HTTP_CODE_OK) { request.end(); retry("No deployment available; retrying."); }
  DynamicJsonDocument deployment(8192);
  DeserializationError error = deserializeJson(deployment, request.getStream());
  request.end();
  if (error || !deployment["id"].is<unsigned long>() || !deployment["config"].is<const char*>()) retry("Invalid deployment; retrying.");
  unsigned long id = deployment["id"].as<unsigned long>();
  String config = deployment["config"].as<String>();
  if (!id || config.length() > 2048) retry("Invalid configuration; retrying.");

  // Store configuration before flashing; the updater itself does not consume it.
  Preferences preferences;
  if (!preferences.begin("fwconfig", false)) retry("Cannot open configuration storage.");
  preferences.putString("config", config);
  bool saved = preferences.isKey("config") && preferences.getString("config") == config;
  preferences.end();
  if (!saved) retry("Cannot save configuration; retrying.");

  Serial.println("Downloading firmware...");
  httpUpdate.rebootOnUpdate(false);
  String url = String(SERVICE_URL) + "/api/deployments/" + String(id) + "/firmware.bin";
  t_httpUpdate_return result = httpUpdate.update(client, url);
  if (result == HTTP_UPDATE_OK) {
    Serial.println("Update installed; restarting.");
    ESP.restart();
  }
  Serial.printf("Update failed (%d): %s\n", httpUpdate.getLastError(), httpUpdate.getLastErrorString().c_str());
  retry("Retrying update.");
}

void loop() { delay(1000); }
