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
#include "daily_time_response.h"

// The manager is the configured trusted-LAN HTTP origin. All network stages
// share one deadline, including DNS and a slow or incomplete HTTP response.
constexpr uint32_t dailyManagerTimeTimeoutMs = 900;
constexpr uint32_t dailyRtcRefreshTimeoutMs = 300;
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
  uint32_t start = millis();
  uint32_t timeout = validRtc ? dailyRtcRefreshTimeoutMs : dailyManagerTimeTimeoutMs;
  IPAddress address;
  if (!dailyResolveManager(host, start, timeout, address))
    return {dailyTimeRemaining(start, timeout) ? DailyTimeStatus::Network : DailyTimeStatus::Timeout, 0};
  uint32_t elapsed = uint32_t(millis() - start);
  if (elapsed >= timeout) return {DailyTimeStatus::Timeout, 0};
  WiFiClient client;
  if (!client.connect(address, port, timeout - elapsed))
    return {dailyTimeRemaining(start, timeout) ? DailyTimeStatus::Network : DailyTimeStatus::Timeout, 0};
  char request[256];
  int size = snprintf(request, sizeof request,
      "GET /api/time HTTP/1.1\r\nHost: %s:%u\r\nConnection: close\r\nAccept: application/json\r\n\r\n", host, unsigned(port));
  if (size <= 0 || size_t(size) >= sizeof request) { client.stop(); return {DailyTimeStatus::Invalid, 0}; }
  size_t sent = 0;
  while (sent < size_t(size) && dailyTimeRemaining(start, timeout)) {
    int n = send(client.fd(), request + sent, size_t(size) - sent, MSG_DONTWAIT);
    if (n > 0) sent += size_t(n);
    else if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) break;
    else delay(1);
  }
  if (sent != size_t(size)) {
    client.stop();
    return {dailyTimeRemaining(start, timeout) ? DailyTimeStatus::Network : DailyTimeStatus::Timeout, 0};
  }
  DailyTimeResponse response(millis());
  DailyTimeStatus status = DailyTimeStatus::Network;
  while (dailyTimeRemaining(start, timeout)) {
    char c;
    int n = recv(client.fd(), &c, 1, MSG_DONTWAIT);
    if (n == 0) break;
    if (n < 0) {
      if (errno != EAGAIN && errno != EWOULDBLOCK) break;
      delay(1); continue;
    }
    DailyTimeResponseState state = response.feed(c, millis());
    if (state == DailyTimeResponseState::Complete) {
      client.stop(); return {DailyTimeStatus::Ok, response.seconds};
    }
    if (state == DailyTimeResponseState::Http) { status = DailyTimeStatus::Http; break; }
    if (state == DailyTimeResponseState::Invalid) { status = DailyTimeStatus::Invalid; break; }
  }
  if (!dailyTimeRemaining(start, timeout)) status = DailyTimeStatus::Timeout;
  client.stop();
  return {status, 0};
}
