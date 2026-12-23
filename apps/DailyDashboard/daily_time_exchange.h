#pragma once
#include <stdio.h>
#include <string.h>
#include "daily_time_response.h"

constexpr uint32_t dailyManagerTimeTimeoutMs = 900;
constexpr uint32_t dailyRtcRefreshTimeoutMs = 300;

// Transport operations are bounded or nonblocking. Check the original budget
// after every operation, including the final read and response parsing.
template<class Transport>
DailyTimeReply dailyExchangeTime(Transport& transport, const char* host, uint16_t port, bool validRtc) {
  struct Close { Transport& transport; ~Close() { transport.close(); } } close{transport};
  uint32_t start = transport.now();
  uint32_t timeout = validRtc ? dailyRtcRefreshTimeoutMs : dailyManagerTimeTimeoutMs;
  auto expired = [&]() { return !dailyDeadlineRemaining(start, transport.now(), timeout); };
  auto networkFailure = [&]() -> DailyTimeReply {
    return {expired() ? DailyTimeStatus::Timeout : DailyTimeStatus::Network, 0};
  };
  if (!transport.resolve(host, start, timeout) || expired()) return networkFailure();
  uint32_t elapsed = uint32_t(transport.now() - start);
  if (elapsed >= timeout || !transport.connect(port, timeout - elapsed) || expired()) return networkFailure();
  char request[256];
  int size = snprintf(request, sizeof request,
      "GET /api/time HTTP/1.1\r\nHost: %s:%u\r\nConnection: close\r\nAccept: application/json\r\n\r\n", host, unsigned(port));
  if (size <= 0 || size_t(size) >= sizeof request) return {DailyTimeStatus::Invalid, 0};
  size_t sent = 0;
  while (sent < size_t(size)) {
    if (expired()) return {DailyTimeStatus::Timeout, 0};
    int n = transport.write(request + sent, size_t(size) - sent);
    if (expired()) return {DailyTimeStatus::Timeout, 0};
    if (n < 0 || size_t(n) > size_t(size) - sent) return networkFailure();
    if (n) sent += size_t(n); else transport.pause();
  }
  DailyTimeResponse response(transport.now());
  while (!expired()) {
    char c;
    int n = transport.read(c);  // -1 means no data yet, 0 means closed.
    if (expired()) return {DailyTimeStatus::Timeout, 0};
    if (n == 0 || n < -1) return networkFailure();
    if (n == -1) { transport.pause(); continue; }
    DailyTimeResponseState state = response.feed(c, transport.now());
    if (expired()) return {DailyTimeStatus::Timeout, 0};
    if (state == DailyTimeResponseState::Complete) return {DailyTimeStatus::Ok, response.seconds};
    if (state == DailyTimeResponseState::Http) return {DailyTimeStatus::Http, 0};
    if (state == DailyTimeResponseState::Invalid) return {DailyTimeStatus::Invalid, 0};
  }
  return {DailyTimeStatus::Timeout, 0};
}
