#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_image_format.h>
#include <esp_flash_encrypt.h>
#include <mbedtls/sha256.h>
#include <BaseFirmwarePolicy.h>
#include <LilyGoDiagnostics.h>

constexpr size_t maxBaseImage = 3 * 1024 * 1024;
constexpr char baseImageMarker[] = BASE_IMAGE_MARKER;

inline const esp_partition_t* basePartition(int slot) {
  if (slot != 0 && slot != 1) return nullptr;
  return esp_partition_find_first(ESP_PARTITION_TYPE_APP,
      slot ? ESP_PARTITION_SUBTYPE_APP_TEST : ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
}
inline int runningBaseSlot() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  for (int slot = 0; slot < 2; ++slot) {
    const esp_partition_t* part = basePartition(slot);
    if (part && running && part->address == running->address) return slot;
  }
  return -1;
}
inline const esp_partition_t* baseStatePartition() {
  const esp_partition_t* part = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "base_state");
  return part && part->address == BASE_STATE_OFFSET && part->size >= 2 * BASE_STATE_SECTOR ? part : nullptr;
}
inline bool readBaseState(BaseState& state, int& index) {
  const esp_partition_t* part = baseStatePartition();
  if (!part) return false;
  BaseState records[2];
  bool valid[2];
  for (int i = 0; i < 2; ++i) {
    if (esp_partition_read(part, i * BASE_STATE_SECTOR, &records[i], sizeof records[i]) != ESP_OK) return false;
    valid[i] = baseRecordValid(&records[i]);
  }
  index = baseNewestRecord(records, valid);
  state = index < 0 ? baseInitialState() : records[index];
  return true;
}
inline bool saveBaseState(BaseState& state) {
  const esp_partition_t* part = baseStatePartition();
  BaseState previous;
  int index;
  if (!part || !readBaseState(previous, index)) return false;
  int next = index == 0 ? 1 : 0;
  state.sequence = previous.sequence + 1;
  baseSeal(&state);
  size_t offset = next * BASE_STATE_SECTOR;
  if (esp_partition_erase_range(part, offset, BASE_STATE_SECTOR) != ESP_OK ||
      esp_partition_write(part, offset, &state, sizeof state) != ESP_OK) return false;
  BaseState check;
  return esp_partition_read(part, offset, &check, sizeof check) == ESP_OK &&
      baseRecordValid(&check) && !memcmp(&check, &state, sizeof state);
}
inline int baseHex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}
inline bool baseVersionValid(const char* version) {
  if (!version || !*version || strlen(version) >= BASE_VERSION_BYTES) return false;
  for (size_t i = 0; version[i]; ++i) {
    char c = version[i];
    bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    if (!alnum && (!i || (c != '.' && c != '_' && c != '+' && c != '-'))) return false;
  }
  return true;
}
inline bool baseContainsMarker(const uint8_t* bytes, size_t length) {
  for (size_t i = 0; i + sizeof baseImageMarker - 1 <= length; ++i)
    if (!memcmp(bytes + i, baseImageMarker, sizeof baseImageMarker - 1)) return true;
  return false;
}

// Test and factory partitions are outside the application's OTA sequence.
// Write only the inactive updater, and publish its selection after verification.
inline bool downloadBase(const String& url, int slot, size_t expected, const uint8_t hash[32], bool& downloaded) {
  const esp_partition_t* part = basePartition(slot);
  if (esp_flash_encryption_enabled() || !part || slot == runningBaseSlot() || !expected ||
      expected > maxBaseImage || expected > part->size) return false;
  WiFiClient client;
  HTTPClient request;
  request.setConnectTimeout(10000);
  request.setTimeout(15000);
  if (!request.begin(client, url)) return false;
  int status = request.GET();
  if (status != HTTP_CODE_OK || request.getSize() != (int)expected) { request.end(); return false; }
  if (esp_partition_erase_range(part, 0, (expected + 4095) & ~size_t(4095)) != ESP_OK) {
    request.end(); return false;
  }
  WiFiClient* stream = request.getStreamPtr();
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  bool ok = stream && mbedtls_sha256_starts_ret(&sha, 0) == 0;
  uint8_t buffer[1024 + sizeof baseImageMarker];
  size_t offset = 0, carry = 0;
  bool marked = false;
  unsigned long progress = millis();
  while (ok && offset < expected) {
    int available = stream->available();
    if (available > 0) {
      size_t count = (size_t)available;
      if (count > 1024) count = 1024;
      if (count > expected - offset) count = expected - offset;
      int n = stream->read(buffer + carry, count);
      if (n <= 0 || esp_partition_write(part, offset, buffer + carry, n) != ESP_OK ||
          mbedtls_sha256_update_ret(&sha, buffer + carry, n) != 0) { ok = false; break; }
      marked |= baseContainsMarker(buffer, carry + n);
      size_t total = carry + n;
      carry = total < sizeof baseImageMarker - 2 ? total : sizeof baseImageMarker - 2;
      memmove(buffer, buffer + total - carry, carry);
      offset += n;
      progress = millis();
    } else {
      if (!stream->connected() || millis() - progress >= 15000) { ok = false; break; }
      delay(1);
    }
  }
  if (ok && offset == expected) {
    downloaded = true;
    diagnosticRecord(DiagnosticType::DownloadEnd, DiagnosticOutcome::Ok);
    diagnosticRecord(DiagnosticType::VerifyStart);
  }
  uint8_t actual[32];
  if (mbedtls_sha256_finish_ret(&sha, actual) != 0) ok = false;
  mbedtls_sha256_free(&sha);
  request.end();
  auto verification = [](bool valid) {
    diagnosticRecord(DiagnosticType::VerifyEnd, valid ? DiagnosticOutcome::Ok : DiagnosticOutcome::Error,
                     valid ? DiagnosticCode::None : DiagnosticCode::Verification);
    return valid;
  };
  if (!ok || offset != expected || !marked || memcmp(actual, hash, 32))
    return downloaded ? verification(false) : false;
  esp_image_header_t header;
  esp_image_metadata_t metadata{};
  esp_app_desc_t desc;
  if (esp_partition_read(part, 0, &header, sizeof header) != ESP_OK || header.magic != 0xe9 ||
      header.chip_id != 9 || esp_ota_get_partition_description(part, &desc) != ESP_OK) return verification(false);
  esp_partition_pos_t position{part->address, part->size};
  return verification(esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &position, &metadata) == ESP_OK);
}

inline void checkBaseSelection(const String& manager, BaseState& state) {
  if (state.phase != BASE_IDLE || runningBaseSlot() != (int)state.confirmed_slot) return;
  WiFiClient client;
  HTTPClient request;
  request.setConnectTimeout(10000);
  request.setTimeout(15000);
  if (!request.begin(client, manager + "/api/base/selection")) {
    diagnosticRecord(DiagnosticType::UpdaterSelect, DiagnosticOutcome::Error, DiagnosticCode::Network);
    return;
  }
  int status = request.GET();
  DynamicJsonDocument data(1024);
  bool parsed = status == HTTP_CODE_OK && !deserializeJson(data, request.getStream());
  request.end();
  if (status != HTTP_CODE_OK) {
    diagnosticRecord(DiagnosticType::UpdaterSelect,
        status == 404 ? DiagnosticOutcome::None : DiagnosticOutcome::Error,
        status == 404 ? DiagnosticCode::Unavailable : status <= 0 ? DiagnosticCode::Network : DiagnosticCode::Http);
    return;
  }
  auto invalid = []() {
    diagnosticRecord(DiagnosticType::UpdaterSelect, DiagnosticOutcome::Error, DiagnosticCode::Invalid);
  };
  if (!parsed || !data["id"].is<uint64_t>() || !data["version"].is<const char*>() ||
      !data["sha256"].is<const char*>() || !data["size"].is<size_t>() ||
      strcmp(data["compatibility"] | "", "lilygo-base-v1") || strcmp(data["chip"] | "", "esp32s3")) {
    invalid(); return;
  }
  const char* version = data["version"];
  const char* digest = data["sha256"];
  size_t size = data["size"].as<size_t>();
  uint64_t id = data["id"].as<uint64_t>();
  if (!id || !baseVersionValid(version) || strlen(digest) != 64 || !size || size > maxBaseImage) {
    invalid(); return;
  }
  uint8_t hash[32];
  for (int i = 0; i < 32; ++i) {
    int high = baseHex(digest[2*i]), low = baseHex(digest[2*i+1]);
    if (high < 0 || low < 0) { invalid(); return; }
    hash[i] = (high << 4) | low;
  }
  diagnosticRecord(DiagnosticType::UpdaterSelect, DiagnosticOutcome::Ok);
  if (!baseMayInstall(&state, id, version, hash)) return;
  int slot = 1 - state.confirmed_slot;
  String url = manager + "/api/base/releases/" + version + "/firmware.bin";
  diagnosticRecord(DiagnosticType::DownloadStart);
  bool downloaded = false;
  if (!downloadBase(url, slot, size, hash, downloaded)) {
    if (!downloaded) diagnosticRecord(DiagnosticType::DownloadEnd, DiagnosticOutcome::Error, DiagnosticCode::Network);
    Serial.println("Base firmware download failed."); return;
  }
  if (!baseStage(&state, id, version, hash)) {
    diagnosticRecord(DiagnosticType::Stage, DiagnosticOutcome::Error, DiagnosticCode::Invalid);
    return;
  }
  if (!saveBaseState(state)) {
    diagnosticRecord(DiagnosticType::Stage, DiagnosticOutcome::Error, DiagnosticCode::Storage);
    return;
  }
  diagnosticRecord(DiagnosticType::Stage, DiagnosticOutcome::Ok);
  ESP.restart();
}
