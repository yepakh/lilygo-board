#include <WiFi.h>
#include <HTTPClient.h>
#include <HTTPUpdate.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp_attr.h>
#include <driver/rtc_io.h>
#include <LilyGoSetup.h>

RTC_NOINIT_ATTR uint32_t setupRequest;
constexpr uint32_t setupRequestMagic = 0x4C475352UL;
bool setupButtonHeld();
void showUpdaterStatus(const char* message, int status = 0);

void retry(const char* message, int status = 0);

void retry(const char* message, int status) {
  Serial.println(message);
  showUpdaterStatus(message, status);
  unsigned long start = millis();
  while (millis() - start < 30000) {
    if (setupButtonHeld()) {
      // Preserve the request across restart even if the button is released.
      setupRequest = setupRequestMagic;
      ESP.restart();
      return;
    }
    delay(10);
  }
  ESP.restart();
}

constexpr int setupButton = 21;

void showPage() {
  pinMode(0, OUTPUT);
  epd_poweron();
  epd_clear();
  epd_draw_grayscale_image(epd_full_screen(), page);
  epd_poweroff_all();
  pinMode(0, INPUT_PULLUP);
}

RTC_NOINIT_ATTR uint32_t lastUpdaterNotice;

bool initUpdaterDisplay() {
  if (page && strip) return true;
  page = (uint8_t*)ps_malloc(W*H/2);
  strip = (uint8_t*)ps_malloc(W*stripHeight/2);
  if (!page || !strip) {
    free(page);
    free(strip);
    page = strip = nullptr;
    return false;
  }
  epd_init();
  return true;
}

void showUpdaterStatus(const char* message, int status) {
  if (!initUpdaterDisplay()) return;
  uint32_t key = 2166136261UL;
  for (const char* p = message; *p; ++p) key = (key ^ (uint8_t)*p) * 16777619UL;
  key = (key ^ (uint32_t)status) * 16777619UL;
  if (!key) key = 1;
  // A retry preserves the e-paper image across a software reset.
  if (esp_reset_reason() == ESP_RST_SW && lastUpdaterNotice == key) return;
  memset(page, 255, W*H/2);
  label(W/2,240,message,80,1);
  if (status) {
    char detail[32];
    snprintf(detail, sizeof detail, "HTTP status: %d", status);
    label(W/2,320,detail,64,1);
  }
  showPage();
  lastUpdaterNotice = key;
}
bool setupButtonHeld() {
  if (digitalRead(setupButton)) return false;
  unsigned long start = millis();
  while (!digitalRead(setupButton)) {
    if (millis() - start >= 2000) return true;
    delay(10);
  }
  return false;
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  rtc_gpio_deinit(GPIO_NUM_21);
  pinMode(setupButton, INPUT_PULLUP);
  pinMode(0, INPUT_PULLUP);
  WiFi.persistent(false);
  Preferences prefs;
  if (!prefs.begin("dashboard", false)) retry("Cannot open connection storage.");
  ConnectionSettings connection = readConnection(prefs);
  String ssid = connection.ssid;
  String password = connection.password;
  String manager = connection.url;
  bool requested = esp_reset_reason() == ESP_RST_SW && setupRequest == setupRequestMagic;
  setupRequest = 0;
  if (!requested) requested = setupButtonHeld();
  if (requested || !validWifiFields(ssid.c_str(), password.c_str(), manager.c_str())) {
    if (!initUpdaterDisplay()) retry("Cannot allocate setup display.");
    lastUpdaterNotice = 0;
    SetupResult result = runLilyGoSetup(prefs, "", nullptr, nullptr);
    memset(page, 255, W*H/2);
    if (result != SetupResult::Saved) {
      label(W/2,240,result == SetupResult::Failed ? "Setup failed" : "Setup timed out",100,1);
      label(W/2,320,"Hold station button for setup",78,1);
      showPage();
    }
    prefs.end();
    if (result != SetupResult::Saved) {
      // Avoid repeatedly reopening an unconfigured access point after timeout.
      unsigned long releasedAt = millis();
      while (!digitalRead(setupButton) && millis() - releasedAt < 500) delay(10);
      if (setupWakeSource(digitalRead(setupButton)) == SetupWakeSource::Button)
        esp_sleep_enable_ext1_wakeup(1ULL << setupButton, ESP_EXT1_WAKEUP_ANY_LOW);
      else
        esp_sleep_enable_timer_wakeup(30ULL * 1000000);
      esp_deep_sleep_start();
    }
    showUpdaterStatus("Settings saved. Restarting.");
    ESP.restart();
  }
  prefs.end();
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), password.c_str());
  Serial.println("Connecting to Wi-Fi...");
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) delay(100);
  if (WiFi.status() != WL_CONNECTED) retry("Wi-Fi connection failed; retrying.");
  if (manager.endsWith("/")) manager.remove(manager.length()-1);

  WiFiClient client;
  HTTPClient request;
  if (!request.begin(client, manager + "/api/deployment")) retry("Cannot open deployment request.");
  int status = request.GET();
  if (status != HTTP_CODE_OK) {
    Serial.printf("Deployment request failed (HTTP status %d)\n", status);
    request.end();
    retry("Deployment request failed; retrying.", status);
  }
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

  // Older target images read dashboard/ssid and dashboard/pass directly.
  if (!prefs.begin("dashboard", false)) retry("Cannot open legacy Wi-Fi storage.");
  LegacyWifiStore legacy{prefs};
  bool compatible = syncLegacyWifi(legacy, connection);
  prefs.end();
  if (!compatible) retry("Cannot prepare Wi-Fi settings for the target firmware.");
  Serial.println("Downloading firmware...");
  httpUpdate.rebootOnUpdate(false);
  String url = manager + "/api/deployments/" + String(id) + "/firmware.bin";
  t_httpUpdate_return result = httpUpdate.update(client, url);
  if (result == HTTP_UPDATE_OK) {
    Serial.println("Update installed; restarting.");
    ESP.restart();
  }
  Serial.printf("Update failed (code %d)\n", httpUpdate.getLastError());
  retry("Retrying update.");
}

void loop() { delay(1000); }
