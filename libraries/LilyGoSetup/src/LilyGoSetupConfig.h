#pragma once

#include <ctype.h>
#include <stddef.h>
#include <string.h>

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

// Preserve the legacy dashboard ssid/pass keys and blank-password behavior.
template <typename Store>
bool saveConnection(Store& store, const char* ssid, const char* password, const char* url, bool sameSsid, bool requireUrl = true) {
  if (!validWifiFields(ssid, password, url, requireUrl)) return false;
  if (!store.writeAndVerify("serviceurl", url)) return false;
  if ((*password || !sameSsid) && !store.writeAndVerify("pass", password)) return false;
  return store.writeAndVerify("ssid", ssid);
}
