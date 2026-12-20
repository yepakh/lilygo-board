#pragma once
#include <Arduino.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_image_format.h>
#include <LilyGoSetup.h>
#include <DeploymentPolicy.h>
#include <UpdaterBootPolicy.h>
#include <LilyGoDiagnostics.h>

constexpr size_t maxDeploymentConfig = 2048;
constexpr size_t maxDeploymentImage = 3 * 1024 * 1024;
constexpr uint32_t deploymentRecordMagic = 0x4C474431;

struct InstalledDeployment {
  uint32_t magic;
  int32_t slot;
  DeploymentIdentity identity;
};

struct PendingDeployment {
  InstalledDeployment installed;
  bool hadConfig;
  char config[maxDeploymentConfig + 1];
  char previousConfig[maxDeploymentConfig + 1];
};

inline const esp_partition_t* otaSlot(int slot) {
  if (slot != 0 && slot != 1) return nullptr;
  return esp_partition_find_first(ESP_PARTITION_TYPE_APP,
      slot == 0 ? ESP_PARTITION_SUBTYPE_APP_OTA_0 : ESP_PARTITION_SUBTYPE_APP_OTA_1, nullptr);
}

inline bool validOtaSlot(int slot) {
  const esp_partition_t* part = otaSlot(slot);
  esp_app_desc_t desc;
  return part && esp_ota_get_partition_description(part, &desc) == ESP_OK;
}

inline bool verifiedOtaSlot(int slot) {
  const esp_partition_t* part = otaSlot(slot);
  if (!part) return false;
  esp_partition_pos_t position{part->address, part->size};
  esp_image_metadata_t metadata{};
  return esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &position, &metadata) == ESP_OK;
}

struct OtaVerifier {
  bool verify(int slot) { return verifiedOtaSlot(slot); }
};

inline bool readInstalled(Preferences& prefs, InstalledDeployment& installed) {
  if (prefs.getBytesLength("installed") != sizeof installed ||
      prefs.getBytes("installed", &installed, sizeof installed) != sizeof installed ||
      installed.magic != deploymentRecordMagic ||
      (installed.slot != -1 && !verifiedOtaSlot(installed.slot))) return false;
  return true;
}

// During migration retain the previously selected OTA image as a fallback.
inline bool findInstalled(Preferences& prefs, InstalledDeployment& installed) {
  if (readInstalled(prefs, installed)) return true;
  installed = InstalledDeployment{};
  installed.magic = deploymentRecordMagic;
  installed.slot = -1;
  const esp_partition_t* boot = esp_ota_get_boot_partition();
  int preferred = -1;
  for (int slot = 0; slot < 2; ++slot) if (boot == otaSlot(slot)) preferred = slot;
  OtaVerifier verifier;
  installed.slot = findVerifiedSlot(verifier, preferred);
  // Record even an empty installation before writing an OTA slot. An interrupted
  // first download must never be mistaken for an installed app on the next boot.
  return prefs.putBytes("installed", &installed, sizeof installed) == sizeof installed;
}

inline bool setBootSlot(int slot) {
  const esp_partition_t* part = otaSlot(slot);
  return part && (esp_ota_get_boot_partition() == part || esp_ota_set_boot_partition(part) == ESP_OK);
}

inline void startInstalled(const InstalledDeployment& installed) {
  if (!validOtaSlot(installed.slot) || !setBootSlot(installed.slot)) return;
  diagnosticRecord(DiagnosticType::Handoff, DiagnosticOutcome::Ok);
  *reinterpret_cast<volatile uint32_t*>(LILYGO_BOOT_TICKET_ADDRESS) = LILYGO_BOOT_TICKET_MAGIC;
  ESP.restart();
}

inline bool writeIncomingConfig(const char* config) {
  Preferences incoming;
  if (!incoming.begin("fwconfig", false)) return false;
  incoming.putString("config", config);
  bool ok = incoming.isKey("config") && incoming.getString("config") == config;
  incoming.end();
  return ok;
}

struct PendingStore {
  Preferences& prefs;
  PendingDeployment& pending;
  const InstalledDeployment& previous;
  bool writeConfig() { return writeIncomingConfig(pending.config); }
  bool selectBoot() { return setBootSlot(pending.installed.slot); }
  bool saveInstalled() {
    return prefs.putBytes("installed", &pending.installed, sizeof pending.installed) == sizeof pending.installed;
  }
  bool clearPending() {
    return prefs.remove("pending") && !prefs.isKey("pending");
  }
  bool restoreBoot() {
    if (previous.slot >= 0) return setBootSlot(previous.slot);
    const esp_partition_t* factory = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
    return factory && (esp_ota_get_boot_partition() == factory || esp_ota_set_boot_partition(factory) == ESP_OK);
  }
  bool restoreConfig() {
    Preferences incoming;
    if (!incoming.begin("fwconfig", false)) return false;
    bool ok;
    if (pending.hadConfig) {
      incoming.putString("config", pending.previousConfig);
      ok = incoming.isKey("config") && incoming.getString("config") == pending.previousConfig;
    } else {
      if (incoming.isKey("config")) incoming.remove("config");
      ok = !incoming.isKey("config");
    }
    incoming.end();
    return ok;
  }
};

inline bool readPending(Preferences& prefs, PendingDeployment& pending) {
  return prefs.getBytesLength("pending") == sizeof pending &&
      prefs.getBytes("pending", &pending, sizeof pending) == sizeof pending &&
      pending.installed.magic == deploymentRecordMagic &&
      pending.config[maxDeploymentConfig] == 0 && pending.previousConfig[maxDeploymentConfig] == 0 &&
      (pending.installed.slot == 0 || pending.installed.slot == 1);
}

inline bool stageDeployment(Preferences& prefs, PendingDeployment& pending,
                            DeploymentIdentity identity, int slot, const String& config) {
  if (config.length() > maxDeploymentConfig || !validOtaSlot(slot)) return false;
  memset(&pending, 0, sizeof pending);
  pending.installed.magic = deploymentRecordMagic;
  pending.installed.slot = slot;
  pending.installed.identity = identity;
  memcpy(pending.config, config.c_str(), config.length());
  Preferences incoming;
  if (!incoming.begin("fwconfig", false)) return false;
  pending.hadConfig = incoming.isKey("config");
  String previous = incoming.getString("config");
  incoming.end();
  if (previous.length() > maxDeploymentConfig) return false;
  memcpy(pending.previousConfig, previous.c_str(), previous.length());
  return prefs.putBytes("pending", &pending, sizeof pending) == sizeof pending;
}

inline bool downloadSlot(const String& url, int slot, bool& downloaded) {
  const esp_partition_t* part = otaSlot(slot);
  if (!part || part->size < maxDeploymentImage) return false;
  WiFiClient client;
  HTTPClient request;
  request.setConnectTimeout(10000);
  request.setTimeout(15000);
  if (!request.begin(client, url)) return false;
  int status = request.GET();
  int length = request.getSize();
  if (status != HTTP_CODE_OK || length <= 0 || (size_t)length > maxDeploymentImage) {
    request.end();
    return false;
  }
  esp_ota_handle_t handle;
  if (esp_ota_begin(part, length, &handle) != ESP_OK) {
    request.end();
    return false;
  }
  WiFiClient* stream = request.getStreamPtr();
  uint8_t buffer[1024];
  int remaining = length;
  unsigned long lastProgress = millis();
  bool ok = stream != nullptr;
  while (ok && remaining > 0) {
    int available = stream->available();
    if (available > 0) {
      size_t count = (size_t)available;
      if (count > sizeof buffer) count = sizeof buffer;
      if (count > (size_t)remaining) count = remaining;
      int read = stream->read(buffer, count);
      if (read <= 0 || esp_ota_write(handle, buffer, read) != ESP_OK) { ok = false; break; }
      remaining -= read;
      lastProgress = millis();
    } else {
      if (!stream->connected() || millis() - lastProgress >= 15000) { ok = false; break; }
      delay(1);
    }
  }
  request.end();
  if (!ok || remaining) {
    esp_ota_abort(handle);
    return false;
  }
  downloaded = true;
  diagnosticRecord(DiagnosticType::DownloadEnd, DiagnosticOutcome::Ok);
  diagnosticRecord(DiagnosticType::VerifyStart);
  bool verified = esp_ota_end(handle) == ESP_OK;
  diagnosticRecord(DiagnosticType::VerifyEnd, verified ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
                   verified ? DiagnosticCode::None : DiagnosticCode::Verification);
  return verified;
}
