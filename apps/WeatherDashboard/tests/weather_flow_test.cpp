#include <assert.h>
#include <stdio.h>
#include <string>
#include <vector>
#include "../weather_flow.h"

static WeatherHeaderResult headers(const std::string& data, uint32_t step = 0, uint32_t start = 0) {
  WeatherHeaders parser(start);
  WeatherHeaderResult result = WeatherHeaderResult::Reading;
  uint32_t now = start;
  for (char c : data) {
    result = parser.feed(c, now);
    if (result != WeatherHeaderResult::Reading) break;
    now += step;
  }
  return result;
}

static void testHeaders() {
  using R = WeatherHeaderResult;
  assert(headers("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 42000\r\n\r\n") == R::Complete);
  assert(headers("HTTP/1.0 503 Unavailable\r\n") == R::HttpError);
  assert(headers("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n") == R::Invalid);
  assert(headers("HTTP/1.1 200 OK\r\nContent-Encoding: gzip\r\n\r\n") == R::Invalid);
  assert(headers("HTTP/1.1 200 OK\r\nTransfer-Encoding : chunked\r\n\r\n") == R::Invalid);
  assert(headers("HTTP/1.1 200 OK\r\nBad Name: value\r\n\r\n") == R::Invalid);
  assert(headers("HTTP/1.1 200 OK\r\nContent-Length: 131073\r\n\r\n") == R::Invalid);
  assert(headers("HTTP/1.1 200 OK\r\nX: " + std::string(600, 'x')) == R::Invalid);
  std::string many = "HTTP/1.1 200 OK\r\n";
  for (int i=0; i<900; ++i) many += "X: 12345\r\n";
  assert(headers(many) == R::Invalid);
  // Every byte arrives before an idle timeout, but the total deadline wins.
  assert(headers("HTTP/1.1 200 OK\r\nX: " + std::string(150, 'x'), 100, UINT32_MAX-4000) == R::Timeout);
  assert(headers("HTTP/1.1 200 OK\r\nX: unterminated", 0) == R::Reading);
  assert(headers("HTTP/1.1 200 OK\r\nX: " + std::string(200, 'x'), 100) == R::Timeout);
}

static void testButtonAndDeadline() {
  uint32_t tick = UINT32_MAX-1000;
  bool released = false, driven = false;
  bool ready = weatherWaitForBoot([&]() { return tick; }, [&]() { return released; },
                                 [&]() { tick += 10; });
  if (ready) driven = true;
  assert(!ready && !driven && uint32_t(tick - (UINT32_MAX-1000)) == 5000);
  // A press after startup is checked again immediately before display drive.
  released = true;
  assert(weatherWaitForBoot([&]() { return tick; }, [&]() { return released; }, [&]() { ++tick; }));
  released = false;
  assert(!weatherWaitForBoot([&]() { return tick; }, [&]() { return released; }, [&]() { tick += 100; }));

  int64_t day = weatherCivilDays(2026, 12, 20);
  int64_t morning = weatherMorning(day), last = -1;
  auto pending = weatherSchedule(morning-1, last); // manual wake before the key wait
  auto next = weatherFinishSchedule(pending, morning+2, last); // key released after 06:00
  assert(next.target == morning && next.seconds == 1);
  assert(weatherScheduledAttempt(WeatherWake::Scheduled, morning+3, next.target, last));
  last = weatherLocalDay(next.target);
  assert(!weatherScheduledAttempt(WeatherWake::Scheduled, morning+4, next.target, last));
  assert(weatherFinishSchedule(next, morning+4, last).target == weatherMorning(day+1));
}

static void testSleep() {
  std::vector<std::string> events;
  bool buttonOk = true, firstTimer = true, secondTimer = true;
  int timers = 0;
  auto run = [&](uint64_t pins, uint64_t seconds, bool held) {
    events.clear(); timers = 0;
    weatherEnterSleep(pins, seconds, held, true,
      [&](uint64_t p) { assert(p == pins); events.push_back("buttons"); return buttonOk; },
      [&](uint64_t s) { events.push_back("timer:" + std::to_string(s)); return timers++ ? secondTimer : firstTimer; },
      [&](WeatherWakeRegistration r) { events.push_back(r.healthy() ? "report:ok" : "report:error"); },
      [&]() { events.push_back("sleep"); }, [&]() { events.push_back("restart"); });
  };
  run(3, 3600, false);
  assert((events == std::vector<std::string>{"buttons", "timer:3600", "report:ok", "sleep"}));
  buttonOk = false; run(3, 3600, false);
  assert((events == std::vector<std::string>{"buttons", "timer:30", "report:error", "sleep"}));
  buttonOk = true; firstTimer = false; run(3, 3600, false);
  assert((events == std::vector<std::string>{"buttons", "timer:3600", "timer:30", "report:error", "sleep"}));
  secondTimer = false; run(3, 3600, false);
  assert((events == std::vector<std::string>{"buttons", "timer:3600", "timer:30", "report:error", "sleep"}));
  buttonOk = false; run(3, 3600, false);
  assert((events == std::vector<std::string>{"buttons", "timer:30", "timer:30", "report:error", "restart"}));
  firstTimer = true; run(0, 3600, true);
  assert((events == std::vector<std::string>{"timer:30", "report:error", "sleep"}));
  events.clear(); buttonOk = false;
  weatherEnterSleep(3, weatherClockRetrySeconds, false, false,
    [&](uint64_t) { return buttonOk; },
    [&](uint64_t s) { assert(s == weatherClockRetrySeconds); return true; },
    [&](WeatherWakeRegistration r) { assert(!r.healthy() && !r.retry); }, []() {}, []() { assert(false); });
}

int main() {
  testHeaders(); testButtonAndDeadline(); testSleep();
  puts("Weather HTTP bounds, display safety, deadline and sleep transition tests passed");
}
