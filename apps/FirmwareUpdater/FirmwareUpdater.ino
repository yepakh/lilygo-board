#include <WiFi.h>
#include <HTTPUpdate.h>
#include "config.h"

void setup() {
  Serial.begin(115200);
  delay(1000);
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.println("Connecting to Wi-Fi...");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) delay(100);
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Wi-Fi connection failed; restarting in 30 seconds.");
    delay(30000);
    ESP.restart();
  }
  Serial.println("Downloading firmware...");
  WiFiClient client;
  httpUpdate.rebootOnUpdate(false);
  t_httpUpdate_return result = httpUpdate.update(client, FIRMWARE_URL);
  if (result == HTTP_UPDATE_OK) {
    Serial.println("Update installed; restarting.");
    ESP.restart();
  }
  Serial.printf("Update failed (%d): %s\n", httpUpdate.getLastError(), httpUpdate.getLastErrorString().c_str());
  Serial.println("Retrying in 30 seconds.");
  delay(30000);
  ESP.restart();
}

void loop() { delay(1000); }
