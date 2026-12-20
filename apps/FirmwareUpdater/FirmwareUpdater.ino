#include <WiFi.h>
#include <HTTPClient.h>
#define ARDUINOJSON_USE_LONG_LONG 1
#include "deployment.h"
#include "base_firmware.h"
#include <memory>
#include <new>
#include <inttypes.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_attr.h>
#include <driver/rtc_io.h>
#include <LilyGoSetup.h>
#include <LilyGoDiagnostics.h>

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

void markUpdaterSleep() {
  *reinterpret_cast<volatile uint32_t*>(LILYGO_BOOT_TICKET_ADDRESS) = LILYGO_SETUP_SLEEP_MAGIC;
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_SLOW_MEM, ESP_PD_OPTION_ON);
}

void setup() {
  Serial.begin(115200);
  diagnosticBegin(DiagnosticApp::Updater);
  // Keep the updater compatibility marker in the image for release validation.
  Serial.println(baseImageMarker);
  delay(1000);
  rtc_gpio_deinit(GPIO_NUM_21);
  pinMode(setupButton, INPUT_PULLUP);
  pinMode(0, INPUT_PULLUP);
  WiFi.persistent(false);
  BaseState base;
  int baseRecord;
  if (!readBaseState(base, baseRecord)) retry("Cannot read base firmware storage.");
  int running = runningBaseSlot();
  bool trialWatchdog = false;
  if (base.phase == BASE_TRIAL && running == (int)base.candidate_slot) {
    esp_err_t status = esp_task_wdt_status(nullptr);
    if (status == ESP_ERR_INVALID_STATE && esp_task_wdt_init(30, true) == ESP_OK)
      status = esp_task_wdt_status(nullptr);
    if (status == ESP_ERR_NOT_FOUND) trialWatchdog = esp_task_wdt_add(nullptr) == ESP_OK;
  }
  const char* runningVersion = base.phase == BASE_TRIAL && running == (int)base.candidate_slot
      ? base.candidate_version : base.confirmed_version;
  diagnosticSetBase(runningVersion);
  if (base.notice == BASE_ROLLBACK)
    diagnosticRecord(DiagnosticType::Rollback, DiagnosticOutcome::Error, DiagnosticCode::Verification);
  if (base.phase == BASE_TRIAL && running == (int)base.candidate_slot)
    diagnosticRecord(DiagnosticType::TrialStart);
  Preferences prefs;
  if (!prefs.begin("dashboard", false)) retry("Cannot open connection storage.");
  ConnectionSettings connection = readConnection(prefs);
  String ssid = connection.ssid;
  String password = connection.password;
  String manager = connection.url;
  bool requested = (esp_reset_reason() == ESP_RST_SW && setupRequest == setupRequestMagic) ||
      (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT1 &&
       (esp_sleep_get_ext1_wakeup_status() & (1ULL << setupButton)));
  setupRequest = 0;
  if (!requested) requested = setupButtonHeld();
  bool validConnection = validWifiFields(ssid.c_str(), password.c_str(), manager.c_str());
  // Every handoff, including unchanged and offline boots, needs the legacy
  // keys to match the shared setup record.
  if (validConnection) {
    LegacyWifiStore legacy{prefs};
    bool compatible = syncLegacyWifi(legacy, connection);
    if (!compatible) retry("Cannot synchronize legacy Wi-Fi settings.");
  }
  prefs.end();
  Preferences state;
  if (!state.begin("updater", false)) retry("Cannot open updater storage.");
  InstalledDeployment installed{};
  if (!findInstalled(state, installed)) retry("Cannot record installed firmware.");
  std::unique_ptr<PendingDeployment> pending(new (std::nothrow) PendingDeployment{});
  if (!pending) retry("Cannot allocate updater storage.");

  // Finish a transaction interrupted after image validation before contacting
  // the manager. The old slot remains intact until the new one is selected.
  if (state.isKey("pending") && !readPending(state, *pending)) {
    state.end();
    retry("Cannot read pending deployment.");
  }
  bool recoveredDeployment = false;
  if (state.isKey("pending")) {
    if (deploymentAction(installed.identity, pending->installed.identity) == DeploymentAction::None) {
      PendingStore committed{state, *pending, installed};
      if (!finishCommittedDeployment(committed)) {
        state.end();
        retry("Cannot reconcile completed deployment.");
      }
      recoveredDeployment = true;
    } else {
      PendingStore store{state, *pending, installed};
      DeploymentCompletion result = verifiedOtaSlot(pending->installed.slot)
          ? completeDeployment(store) : rollbackDeployment(store);
      if (result == DeploymentCompletion::RecoveryRequired) {
        state.end();
        retry("Deployment recovery required.");
      }
      if (result == DeploymentCompletion::Installed) {
        installed = pending->installed;
        recoveredDeployment = true;
      } else {
        Serial.println("Pending deployment rolled back.");
        diagnosticRecord(DiagnosticType::Rollback, DiagnosticOutcome::Error, DiagnosticCode::Verification);
      }
    }
  }

  // Confirm only after local storage and any application journal are healthy.
  // Network access is deliberately not a prerequisite for confirmation.
  if (base.phase == BASE_TRIAL && running == (int)base.candidate_slot) {
    if (!baseConfirm(&base, running) || !saveBaseState(base)) {
      state.end();
      retry("Cannot confirm base firmware.");
    }
    diagnosticRecord(DiagnosticType::Confirm, DiagnosticOutcome::Ok);
  }
  if (trialWatchdog) esp_task_wdt_delete(nullptr);
  if (base.notice != BASE_NO_NOTICE && initUpdaterDisplay()) {
    memset(page, 255, W*H/2);
    label(W/2,240,base.notice == BASE_SUCCESS ? "Base firmware updated" : "Base firmware rolled back",80,1);
    char first[24];
    snprintf(first, sizeof first, "%.23s", base.confirmed_version);
    label(W/2,320,first,64,1);
    if (strlen(base.confirmed_version) > 23) label(W/2,355,base.confirmed_version + 23,64,1);
    showPage();
    delay(2000);
    base.notice = BASE_NO_NOTICE;
    saveBaseState(base);
  }
  if (requested || !validConnection) {
    state.end();
    if (!prefs.begin("dashboard", false)) retry("Cannot open connection storage.");
    if (!initUpdaterDisplay()) retry("Cannot allocate setup display.");
    lastUpdaterNotice = 0;
    SetupResult result = runLilyGoSetup(prefs, "", nullptr, nullptr, true, runningVersion);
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
      markUpdaterSleep();
      esp_deep_sleep_start();
    }
    showUpdaterStatus("Settings saved. Restarting.");
    ESP.restart();
    return;
  }
  auto fallback = [&]() {
    state.end();
    startInstalled(installed);
  };

  diagnosticRecord(DiagnosticType::WifiStart);
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), password.c_str());
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) delay(100);
  diagnosticRecord(DiagnosticType::WifiEnd,
      WiFi.status() == WL_CONNECTED ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
      WiFi.status() == WL_CONNECTED ? DiagnosticCode::None : DiagnosticCode::Network);
  if (WiFi.status() != WL_CONNECTED) {
    fallback();
    retry("Wi-Fi connection failed; retrying.");
  }
  if (manager.endsWith("/")) manager.remove(manager.length()-1);
  diagnosticFlush(manager.c_str());
  checkBaseSelection(manager, base);
  if (recoveredDeployment) {
    fallback();
    retry("Cannot start installed firmware.");
  }

  WiFiClient client;
  HTTPClient request;
  request.setConnectTimeout(10000);
  request.setTimeout(15000);
  if (!request.begin(client, manager + "/api/deployment")) {
    diagnosticRecord(DiagnosticType::UpdaterSelect, DiagnosticOutcome::Error, DiagnosticCode::Network);
    fallback();
    retry("Cannot open deployment request.");
  }
  int status = request.GET();
  if (status != HTTP_CODE_OK) {
    diagnosticRecord(DiagnosticType::UpdaterSelect,
        status == 404 ? DiagnosticOutcome::None : DiagnosticOutcome::Error,
        status == 404 ? DiagnosticCode::Unavailable : status <= 0 ? DiagnosticCode::Network : DiagnosticCode::Http);
    Serial.printf("Deployment request failed (HTTP status %d)\n", status);
    request.end();
    fallback();
    retry("Deployment request failed; retrying.", status);
  }
  DynamicJsonDocument deployment(8192);
  DeserializationError error = deserializeJson(deployment, request.getStream());
  request.end();
  if (error || !deployment["id"].is<uint64_t>() || !deployment["config"].is<const char*>()) {
    diagnosticRecord(DiagnosticType::UpdaterSelect, DiagnosticOutcome::Error, DiagnosticCode::Invalid);
    fallback();
    retry("Invalid deployment; retrying.");
  }
  DeploymentIdentity next{deployment["id"].as<uint64_t>(), deployment["image_uploaded_at"].as<uint64_t>()};
  String config = deployment["config"].as<String>();
  if (!next.id || config.length() > maxDeploymentConfig) {
    diagnosticRecord(DiagnosticType::UpdaterSelect, DiagnosticOutcome::Error, DiagnosticCode::Invalid);
    fallback();
    retry("Invalid configuration; retrying.");
  }
  diagnosticRecord(DiagnosticType::UpdaterSelect, DiagnosticOutcome::Ok);

  DeploymentAction action = deploymentAction(installed.identity, next);
  if (action == DeploymentAction::None) {
    fallback();
    retry("Cannot start installed firmware.");
  }

  int slot = installed.slot;
  if (action == DeploymentAction::Install) {
    slot = nextOtaSlot(installed.slot);
    char idText[24];
    snprintf(idText, sizeof idText, "%" PRIu64, next.id);
    String url = manager + "/api/deployments/" + idText + "/firmware.bin";
    Serial.println("Downloading firmware...");
    bool downloaded = false;
    diagnosticRecord(DiagnosticType::DownloadStart);
    if (!downloadSlot(url, slot, downloaded)) {
      if (!downloaded)
        diagnosticRecord(DiagnosticType::DownloadEnd, DiagnosticOutcome::Error, DiagnosticCode::Network);
      fallback();
      retry("Firmware download failed; retrying.");
    }
  }

  if (!stageDeployment(state, *pending, next, slot, config)) {
    diagnosticRecord(DiagnosticType::Stage, DiagnosticOutcome::Error, DiagnosticCode::Storage);
    fallback();
    retry("Cannot stage deployment; retrying.");
  }
  diagnosticRecord(DiagnosticType::Stage, DiagnosticOutcome::Ok);
  PendingStore store{state, *pending, installed};
  DeploymentCompletion result = completeDeployment(store);
  if (result == DeploymentCompletion::RecoveryRequired) {
    state.end();
    retry("Deployment recovery required.");
  }
  if (result == DeploymentCompletion::RolledBack) {
    diagnosticRecord(DiagnosticType::Rollback, DiagnosticOutcome::Error, DiagnosticCode::Storage);
    fallback();
    retry("Cannot complete deployment; retrying.");
  }
  installed = pending->installed;
  fallback();
  retry("Cannot start installed firmware.");
}

void loop() { delay(1000); }
