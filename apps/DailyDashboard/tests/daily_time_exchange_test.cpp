#include <cassert>
#include <string>
#include "../daily_time_exchange.h"

struct FakeTransport {
  uint32_t tick = 0, dnsMs = 0, connectMs = 0, writeMs = 0, readMs = 0, lastMs = 0;
  bool dnsOk = true, connectOk = true, closed = false, connected = false;
  size_t position = 0;
  std::string input, sent;
  uint32_t now() { return tick; }
  bool resolve(const char*, uint32_t, uint32_t) { tick += dnsMs; return dnsOk; }
  bool connect(uint16_t, uint32_t remaining) { connected = true; assert(remaining); tick += connectMs; return connectOk; }
  int write(const char* data, size_t size) { tick += writeMs; sent.append(data, size); return int(size); }
  int read(char& c) {
    if (position == input.size()) return -1;
    tick += readMs;
    c = input[position++];
    if (position == input.size()) tick += lastMs;
    return 1;
  }
  void pause() { ++tick; }
  void close() { closed = true; }
};

static std::string response() {
  std::string body = "{\"unix_seconds\": 1767225600}";
  return "HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}
static DailyTimeReply exchange(FakeTransport& transport, bool rtc) {
  auto result = dailyExchangeTime(transport, "manager", 8081, rtc);
  assert(transport.closed);
  return result;
}

int main() {
  for (bool rtc : {false, true}) {
    const uint32_t limit = rtc ? dailyRtcRefreshTimeoutMs : dailyManagerTimeTimeoutMs;
    FakeTransport success; success.input = response(); success.dnsMs = limit - 2; success.lastMs = 1;
    auto good = exchange(success, rtc);
    assert(good.status == DailyTimeStatus::Ok && good.seconds == 1767225600);
    assert(success.sent.find("GET /api/time HTTP/1.1") == 0);
    FakeTransport last; last.input = response(); last.dnsMs = limit - 1; last.lastMs = 1;
    auto late = exchange(last, rtc);
    assert(late.status == DailyTimeStatus::Timeout);
    FakeTransport dns; dns.dnsMs = limit;
    assert(exchange(dns, rtc).status == DailyTimeStatus::Timeout && !dns.connected);
    FakeTransport connect; connect.dnsMs = limit - 10; connect.connectMs = 10;
    assert(exchange(connect, rtc).status == DailyTimeStatus::Timeout && connect.sent.empty());
    FakeTransport trickle; trickle.input = response(); trickle.readMs = 20;
    assert(exchange(trickle, rtc).status == DailyTimeStatus::Timeout);
    FakeTransport partial; partial.input = response().substr(0, 20);
    assert(exchange(partial, rtc).status == DailyTimeStatus::Timeout);
    FakeTransport absent; absent.dnsOk = false;
    assert(exchange(absent, rtc).status == DailyTimeStatus::Network);
    FakeTransport old; old.input = "HTTP/1.1 404 Not Found\r\n\r\n";
    assert(exchange(old, rtc).status == DailyTimeStatus::Http);
    FakeTransport malformed; malformed.input = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}";
    assert(exchange(malformed, rtc).status == DailyTimeStatus::Invalid);
    bool waited = false;
    auto source = dailySyncClock(rtc ? 1767225500 : 0, [&]() { return late; },
      [](int64_t) { assert(false); return false; },
      [&](bool wait) { waited = wait; return true; }, [](DailyClockStep, DailyTimeStatus) {});
    assert(waited == !rtc && source == (rtc ? DailyClockSource::Rtc : DailyClockSource::Ntp));
  }
  FakeTransport wrap; wrap.tick = UINT32_MAX - 100; wrap.input = response(); wrap.lastMs = 200;
  assert(exchange(wrap, true).status == DailyTimeStatus::Ok);
}
