#pragma once
#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <LilyGoWeatherFlow.h>
#include <ArduinoJson.h>
#include "roots.h"
#include "daily_chunks.h"
#include "daily_fetch_dns.h"

// Bound both the total response size and elapsed time, including trickle feeds.
struct DailyReader {
  WiFiClientSecure& client;
  uint32_t started;
  size_t received, position, length, limit;
  bool chunked;
  DailyChunkDecoder decoder;
  uint8_t buffer[512];
  DailyReader(WiFiClientSecure& c, size_t maxBytes, bool chunks)
      : client(c), started(millis()), received(0), position(0), length(0), limit(maxBytes), chunked(chunks) {}
  int readRaw() {
    size_t rawLimit = limit + (chunked ? 16384 : 0);
    if (uint32_t(millis() - started) >= 15000 || received >= rawLimit) return -1;
    if (position == length) {
      while (uint32_t(millis() - started) < 15000) {
        if (client.available() > 0) {
          int n = client.read(buffer, min(size_t(sizeof buffer), rawLimit - received));
          if (n > 0) { position = 0; length = size_t(n); break; }
        }
        if (!client.connected()) return -1;
        delay(1);
      }
      if (position == length) return -1;
    }
    ++received;
    return buffer[position++];
  }
  int read() {
    return chunked ? decoder.read([this]() { return readRaw(); }, limit) : readRaw();
  }
  size_t readBytes(char* out, size_t size) {
    size_t n = 0;
    while (n < size) {
      int c = read();
      if (c < 0) break;
      out[n++] = char(c);
    }
    return n;
  }
};

inline bool dailyRequest(const char* host, const char* request, size_t limit,
                         JsonDocument& data, JsonDocument& filter) {
  WiFiClientSecure tls;
  tls.setCACert(roots);
  tls.setHandshakeTimeout(8);
  tls.setTimeout(8);
  IPAddress address;
  // Pass the original hostname to preserve SNI and certificate verification.
  bool connected = dailyResolveFetch(host, address) &&
                   tls.connect(address, 443, host, roots, nullptr, nullptr);
  // Capture internal heap and fragmentation while the TLS client is alive.
  // Hosts here are fixed public data providers and contain no configuration.
  Serial.printf("Daily TLS %s connected=%d heap=%u largest=%u min=%u psram=%u\n", host, connected,
                ESP.getFreeHeap(), ESP.getMaxAllocHeap(), ESP.getMinFreeHeap(), ESP.getFreePsram());
  if (!connected) return false;
  size_t size = strlen(request);
  if (tls.write(reinterpret_cast<const uint8_t*>(request), size) != size) { tls.stop(); return false; }
  WeatherHeaders headers(millis(), true);
  WeatherHeaderResult result = WeatherHeaderResult::Reading;
  while (result == WeatherHeaderResult::Reading && uint32_t(millis() - headers.started) < WeatherHeaders::timeoutMs) {
    if (tls.available() > 0) {
      int c = tls.read();
      if (c >= 0) result = headers.feed(char(c), millis());
    } else if (!tls.connected()) break;
    else delay(1);
  }
  bool ok = false;
  if (result == WeatherHeaderResult::Complete) {
    DailyReader reader(tls, limit, headers.chunked);
    ok = !deserializeJson(data, reader, DeserializationOption::Filter(filter));
  }
  tls.stop();
  return ok;
}
