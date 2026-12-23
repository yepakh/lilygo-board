#include <cassert>
#include <cstring>
#include <initializer_list>
#include "../daily_clock.h"

int main() {
  assert(!strcmp(dailyTimezone, "CET-1CEST,M3.5.0,M10.5.0/3"));
  for (int path = 0; path < 3; ++path) {
    const char* zone = dailyTimezone;
    int configured = 0;
    auto source = dailySyncClock(path == 1 ? 1767225500 : 0,
      [&]() -> DailyTimeReply { return {path == 0 ? DailyTimeStatus::Ok : DailyTimeStatus::Http, 1767225600}; },
      [](int64_t) { return true; },
      [&](bool wait) {
        assert(wait == (path == 2));
        dailyStartNtp([&](const char* tz, const char*, const char*) { zone = tz; ++configured; });
        return true;
      }, [](DailyClockStep, DailyTimeStatus) {});
    assert(!strcmp(zone, dailyTimezone));
    assert(configured == (path != 0));
    assert(source == (path == 0 ? DailyClockSource::Manager : path == 1 ? DailyClockSource::Rtc : DailyClockSource::Ntp));
  }
  assert(dailyDeadlineRemaining(100, 399, 300));
  assert(!dailyDeadlineRemaining(100, 400, 300));
  assert(dailyDeadlineRemaining(UINT32_MAX - 100, 50, 300));
  assert(!dailyDeadlineRemaining(UINT32_MAX - 100, 200, 300));
  int64_t value = 0;
  assert(dailyParseTime("{\"unix_seconds\": 1767225600}", value) && value == 1767225600);
  for (const char* invalid : {"{}", "{\"unix_seconds\":true}", "{\"unix_seconds\":-1}",
       "{\"unix_seconds\":1699999999}", "{\"unix_seconds\":4102444801}",
       "{\"unix_seconds\":1767225600.5}", "{\"unix_seconds\":1767225600}junk",
       "{\"unix_seconds\":999999999999999999999}"}) assert(!dailyParseTime(invalid, value));

  auto run = [](int64_t initial, DailyTimeReply reply, bool setOk, bool ntpOk,
                DailyClockSource expected, bool waitNtp, int expectedNtp) {
    int sets = 0, ntps = 0, reports = 0;
    auto result = dailySyncClock(initial, [&]() { return reply; },
      [&](int64_t seconds) { ++sets; assert(seconds == 1767225600); return setOk; },
      [&](bool wait) { ++ntps; assert(wait == waitNtp); return ntpOk; },
      [&](DailyClockStep, DailyTimeStatus) { ++reports; });
    assert(result == expected && ntps == expectedNtp && reports == (expectedNtp ? 2 : 1));
    assert(sets == (reply.status == DailyTimeStatus::Ok ? 1 : 0));
  };
  DailyTimeReply good{DailyTimeStatus::Ok, 1767225600};
  run(0, good, true, false, DailyClockSource::Manager, false, 0);
  run(1767225500, good, true, false, DailyClockSource::Manager, false, 0);
  for (auto error : {DailyTimeStatus::Http, DailyTimeStatus::Invalid,
                     DailyTimeStatus::Network, DailyTimeStatus::Timeout}) {
    run(1767225500, {error, 0}, false, false, DailyClockSource::Rtc, false, 1);
    run(0, {error, 0}, false, true, DailyClockSource::Ntp, true, 1);
    run(0, {error, 0}, false, false, DailyClockSource::Unavailable, true, 1);
  }
  run(0, good, false, true, DailyClockSource::Ntp, true, 1);
}
