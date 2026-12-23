#pragma once

#include <stdint.h>
#include <string.h>
#include <LilyGoWeatherModel.h>

enum class DailyTimeStatus { Ok, Http, Invalid, Network, Timeout };
struct DailyTimeReply { DailyTimeStatus status; int64_t seconds; };
enum class DailyClockSource { Manager, Rtc, Ntp, Unavailable };
enum class DailyClockStep { Manager, Rtc, Ntp };
constexpr char dailyTimezone[] = "CET-1CEST,M3.5.0,M10.5.0/3";
template<class Configure> void dailyStartNtp(Configure configure) {
  configure(dailyTimezone, "pool.ntp.org", "time.google.com");
}

inline bool dailyDeadlineRemaining(uint32_t start, uint32_t now, uint32_t timeout) {
  return uint32_t(now - start) < timeout;
}

// Match the manager's small JSON response exactly. Reject partial values,
// overflow and trailing data before touching the system clock.
inline bool dailyParseTime(const char* json, int64_t& seconds) {
  if (!json) return false;
  const char* p = json;
  auto space = [&]() { while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') ++p; };
  space();
  if (*p++ != '{') return false;
  space();
  const char key[] = "\"unix_seconds\"";
  if (strncmp(p, key, sizeof key - 1)) return false;
  p += sizeof key - 1; space();
  if (*p++ != ':') return false;
  space();
  if (*p < '1' || *p > '9') return false;
  int64_t value = 0;
  while (*p >= '0' && *p <= '9') {
    value = value * 10 + (*p++ - '0');
    if (value > 4102444800LL) return false;
  }
  space();
  if (*p++ != '}') return false;
  space();
  if (*p || value < 1700000000LL) return false;
  seconds = value;
  return true;
}

// Refresh from the manager even when a plausible RTC has drifted. If it is
// unavailable, start SNTP in the background for a valid RTC and wait only
// when there is no usable clock.
template<class Request, class SetClock, class Ntp, class Report>
DailyClockSource dailySyncClock(int64_t initial, Request request, SetClock setClock,
                                Ntp ntp, Report report) {
  DailyTimeReply reply = request();
  if (reply.status == DailyTimeStatus::Ok) {
    if (reply.seconds < 1700000000LL || reply.seconds > 4102444800LL || !setClock(reply.seconds))
      reply.status = DailyTimeStatus::Invalid;
  }
  report(DailyClockStep::Manager, reply.status);
  if (reply.status == DailyTimeStatus::Ok) return DailyClockSource::Manager;
  bool rtc = weatherClockValid(initial);
  bool synced = ntp(!rtc);
  if (rtc) {
    report(DailyClockStep::Rtc, DailyTimeStatus::Ok);
    return DailyClockSource::Rtc;
  }
  report(DailyClockStep::Ntp, synced ? DailyTimeStatus::Ok : DailyTimeStatus::Timeout);
  return synced ? DailyClockSource::Ntp : DailyClockSource::Unavailable;
}
