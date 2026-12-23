#pragma once

#include <WiFi.h>
#include <LilyGoSetupConfig.h>
#include <LilyGoWeatherFlow.h>
#include <lwip/dns.h>
#include <lwip/sockets.h>
#include <lwip/tcpip.h>
#include <errno.h>
#include <stdlib.h>
#include "daily_clock.h"
#include "daily_time_exchange.h"

// The manager is the configured trusted-LAN HTTP origin. All network stages
// share one deadline, including DNS and a slow or incomplete HTTP response.
struct DailyDnsState {
  portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
  bool pending = false;
  uint32_t address = 0;
  char host[161]{};
};
inline DailyDnsState& dailyDnsState() { static DailyDnsState state; return state; }
inline void dailyDnsFound(const char*, const ip_addr_t* address, void* context) {
  auto& state = *static_cast<DailyDnsState*>(context);
  uint32_t value = address && IP_IS_V4(address) ? ip4_addr_get_u32(ip_2_ip4(address)) : 0;
  portENTER_CRITICAL(&state.lock);
  state.address = value;
  state.pending = false;
  portEXIT_CRITICAL(&state.lock);
}
// lwIP DNS operations run on the TCP/IP thread. The state and hostname
// remain alive until the callback completes, including after a timeout.
inline void dailyDnsBegin(void* context) {
  auto& state = *static_cast<DailyDnsState*>(context);
  ip_addr_t address;
  err_t status = dns_gethostbyname_addrtype(state.host, &address, dailyDnsFound, &state, LWIP_DNS_ADDRTYPE_IPV4);
  if (status != ERR_INPROGRESS) dailyDnsFound(state.host, status == ERR_OK ? &address : nullptr, &state);
}
inline bool dailyTimeRemaining(uint32_t start, uint32_t timeout) {
  return dailyDeadlineRemaining(start, millis(), timeout);
}
inline bool dailyResolveManager(const char* host, uint32_t start, uint32_t timeout, IPAddress& result) {
  if (result.fromString(host)) return true;
  auto& state = dailyDnsState();
  portENTER_CRITICAL(&state.lock);
  bool busy = state.pending;
  if (!busy) { state.pending = true; state.address = 0; strcpy(state.host, host); }
  portEXIT_CRITICAL(&state.lock);
  if (busy) return false;
  if (tcpip_try_callback(dailyDnsBegin, &state) != ERR_OK) dailyDnsFound(host, nullptr, &state);
  while (dailyTimeRemaining(start, timeout)) {
    portENTER_CRITICAL(&state.lock);
    bool pending = state.pending;
    uint32_t resolved = state.address;
    portEXIT_CRITICAL(&state.lock);
    if (!pending) {
      if (!resolved) return false;
      result = IPAddress(resolved);
      return true;
    }
    delay(1);
  }
  // The DNS callback owns the static state until it completes. Never reuse
  // it while pending, even after this attempt has timed out.
  return false;
}

struct DailyTimeTransport {
  IPAddress address;
  WiFiClient client;
  uint32_t now() { return millis(); }
  bool resolve(const char* host, uint32_t start, uint32_t timeout) {
    return dailyResolveManager(host, start, timeout, address);
  }
  bool connect(uint16_t port, uint32_t remaining) { return client.connect(address, port, remaining); }
  int write(const char* data, size_t size) {
    int n = send(client.fd(), data, size, MSG_DONTWAIT);
    return n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) ? 0 : n;
  }
  int read(char& value) {
    int n = recv(client.fd(), &value, 1, MSG_DONTWAIT);
    return n < 0 ? (errno == EAGAIN || errno == EWOULDBLOCK ? -1 : -2) : n;
  }
  void pause() { delay(1); }
  void close() { client.stop(); }
};

inline DailyTimeReply requestDailyTime(const char* origin, bool validRtc) {
  if (!validServiceUrl(origin)) return {DailyTimeStatus::Invalid, 0};
  char host[161];
  const char* first = origin + 7;
  const char* end = first;
  while (*end && *end != ':' && *end != '/') ++end;
  size_t hostLength = size_t(end - first);
  if (!hostLength || hostLength >= sizeof host) return {DailyTimeStatus::Invalid, 0};
  memcpy(host, first, hostLength); host[hostLength] = 0;
  uint16_t port = *end == ':' ? uint16_t(strtoul(end + 1, nullptr, 10)) : 80;
  DailyTimeTransport transport;
  return dailyExchangeTime(transport, host, port, validRtc);
}
