#pragma once

#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// FiraSans advances for allowed version characters are at most 35 pixels.
// Keep each unscaled line within the 960-pixel rendering strip.
constexpr size_t setupVersionLineLength = 24;
inline void splitSetupVersion(const char* version, char (&first)[25], char (&second)[25]) {
  size_t length = version ? strlen(version) : 0;
  size_t count = length < setupVersionLineLength ? length : setupVersionLineLength;
  memset(first, 0, sizeof first);
  memset(second, 0, sizeof second);
  if (count) memcpy(first, version, count);
  if (length > count) {
    size_t rest = length - count;
    if (rest > setupVersionLineLength) rest = setupVersionLineLength;
    memcpy(second, version + count, rest);
  }
}

// The updater uses WiFiClient, so accept HTTP service origins only.
inline bool validServiceUrl(const char* url) {
  if (!url || strncmp(url, "http://", 7) != 0 || strlen(url) > 160) return false;
  const char* p = url + 7;
  const char* host = p;
  while (isalnum(static_cast<unsigned char>(*p)) || *p == '-' || *p == '.') ++p;
  if (p == host || *host == '.' || p[-1] == '.' || *host == '-' || p[-1] == '-') return false;
  if (*p == ':') {
    ++p;
    unsigned long port = 0;
    if (!isdigit(static_cast<unsigned char>(*p))) return false;
    while (isdigit(static_cast<unsigned char>(*p))) {
      port = port * 10 + (*p++ - '0');
      if (port > 65535) return false;
    }
    if (!port) return false;
  }
  return *p == '\0' || (*p == '/' && p[1] == '\0');
}

inline bool validWifiFields(const char* ssid, const char* password, const char* url, bool requireUrl = true) {
  return ssid && *ssid && strlen(ssid) <= 32 && password && strlen(password) <= 63 && url && (validServiceUrl(url) || (!requireUrl && !*url));
}

// Store the connection as one NVS value so a failed write cannot mix credentials.
struct ConnectionSettings {
  uint32_t version;
  char ssid[33];
  char password[64];
  char url[161];
  char reserved[2];
};

constexpr uint32_t connectionVersion = 0x4C475731UL;

inline bool copyConnectionField(char* out, size_t capacity, const char* value) {
  if (!value || strlen(value) >= capacity) return false;
  strcpy(out, value);
  return true;
}

inline bool validConnectionRecord(const ConnectionSettings& value) {
  return value.version == connectionVersion
    && memchr(value.ssid, 0, sizeof value.ssid)
    && memchr(value.password, 0, sizeof value.password)
    && memchr(value.url, 0, sizeof value.url);
}

inline bool makeConnection(ConnectionSettings& next, const ConnectionSettings& previous,
                           const char* ssid, const char* password, const char* url, bool requireUrl) {
  if (!validWifiFields(ssid, password, url, requireUrl)) return false;
  ConnectionSettings value{};
  value.version = connectionVersion;
  const char* selectedPassword = !*password && !strcmp(ssid, previous.ssid) ? previous.password : password;
  if (!copyConnectionField(value.ssid, sizeof value.ssid, ssid)
      || !copyConnectionField(value.password, sizeof value.password, selectedPassword)
      || !copyConnectionField(value.url, sizeof value.url, url)) return false;
  next = value;
  return true;
}


// The active slot changes only after both values have been written and verified.
template <typename Store>
bool stageSetup(Store& store, const ConnectionSettings& connection, const char* dashboard) {
  unsigned char target = store.activeSlot() == 0 ? 1 : 0;
  if (!store.writeConnection(target, connection) || !store.connectionMatches(target, connection)) return false;
  if (!store.writeDashboard(target, dashboard) || !store.dashboardMatches(target, dashboard)) return false;
  return store.activate(target);
}


enum class SetupWakeSource { Button, Timer };
inline SetupWakeSource setupWakeSource(bool buttonReleased) {
  return buttonReleased ? SetupWakeSource::Button : SetupWakeSource::Timer;
}

// Older Dashboard images read the original two Preferences keys after OTA.
// Restore both values on failure and never flash until they match.
template <typename Store>
bool syncLegacyWifi(Store& store, const ConnectionSettings& connection) {
  ConnectionSettings previous{};
  if (!store.readLegacy(previous)) return false;
  if (!strcmp(previous.ssid, connection.ssid) && !strcmp(previous.password, connection.password)) return true;
  if (store.writeLegacy("pass", connection.password) && store.writeLegacy("ssid", connection.ssid)) return true;
  store.writeLegacy("pass", previous.password);
  store.writeLegacy("ssid", previous.ssid);
  return false;
}
