#pragma once

#include <LilyGoWeatherModel.h>

// HTTPClient's header reader restarts its idle timeout for each byte. This
// parser also limits total time, total bytes and individual line length.
enum class WeatherHeaderResult { Reading, Complete, Invalid, Timeout, HttpError };
struct WeatherHeaders {
  static constexpr uint32_t timeoutMs = 12000;
  static constexpr size_t maxBytes = 8192, maxLine = 512, maxBody = 131072;
  uint32_t started;
  size_t bytes = 0, length = 0;
  size_t bodyLength = 0;
  bool cr = false, statusRead = false;
  bool allowChunked = false, chunked = false, hasLength = false;
  char line[maxLine]{};
  explicit WeatherHeaders(uint32_t now, bool allowChunks = false) : started(now), allowChunked(allowChunks) {}

  static bool equalName(const char* a, const char* b) {
    while (*a && *b) {
      char x = *a++, y = *b++;
      if (x >= 'A' && x <= 'Z') x += 'a' - 'A';
      if (y >= 'A' && y <= 'Z') y += 'a' - 'A';
      if (x != y) return false;
    }
    return !*a && !*b;
  }
  static bool fieldNameChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
        || (c >= '0' && c <= '9') || strchr("!#$%&'*+-.^_`|~", c);
  }
  WeatherHeaderResult feed(char c, uint32_t now) {
    if (uint32_t(now - started) >= timeoutMs) return WeatherHeaderResult::Timeout;
    if (++bytes > maxBytes) return WeatherHeaderResult::Invalid;
    if (cr) {
      if (c != '\n') return WeatherHeaderResult::Invalid;
      cr = false; line[length] = 0;
      if (!statusRead) {
        if (length < 12 || strncmp(line, "HTTP/1.", 7) || (line[7] != '0' && line[7] != '1')
            || line[8] != ' ' || line[9] < '0' || line[9] > '9'
            || line[10] < '0' || line[10] > '9' || line[11] < '0' || line[11] > '9'
            || (length > 12 && line[12] != ' ')) return WeatherHeaderResult::Invalid;
        if (strncmp(line + 9, "200", 3)) return WeatherHeaderResult::HttpError;
        statusRead = true;
      } else if (!length) return WeatherHeaderResult::Complete;
      else {
        char* colon = strchr(line, ':');
        if (!colon || colon == line) return WeatherHeaderResult::Invalid;
        for (char* p = line; p < colon; ++p)
          if (!fieldNameChar(*p)) return WeatherHeaderResult::Invalid;
        *colon++ = 0;
        while (*colon == ' ' || *colon == '\t') ++colon;
        char* end = colon + strlen(colon);
        while (end > colon && (end[-1] == ' ' || end[-1] == '\t')) *--end = 0;
        if (equalName(line, "transfer-encoding")) {
          if (equalName(colon, "chunked") && allowChunked && !chunked && !hasLength) chunked = true;
          else if (!equalName(colon, "identity")) return WeatherHeaderResult::Invalid;
        }
        if (equalName(line, "content-encoding") && !equalName(colon, "identity"))
          return WeatherHeaderResult::Invalid;
        if (equalName(line, "content-length")) {
          if (chunked || hasLength) return WeatherHeaderResult::Invalid;
          hasLength = true;
          if (!*colon) return WeatherHeaderResult::Invalid;
          size_t size = 0;
          for (const char* p = colon; *p; ++p) {
            if (*p < '0' || *p > '9' || size > maxBody / 10) return WeatherHeaderResult::Invalid;
            size = size * 10 + size_t(*p - '0');
            if (size > maxBody) return WeatherHeaderResult::Invalid;
          }
          bodyLength = size;
        }
      }
      length = 0;
      return WeatherHeaderResult::Reading;
    }
    if (c == '\r') { cr = true; return WeatherHeaderResult::Reading; }
    if ((uint8_t(c) < 32 && c != '\t') || c == 127 || length + 1 >= maxLine)
      return WeatherHeaderResult::Invalid;
    line[length++] = c;
    return WeatherHeaderResult::Reading;
  }
};

// Check at the point of use, since BOOT may be pressed during networking.
template<class Clock, class Released, class Pause>
bool weatherWaitForBoot(Clock clock, Released released, Pause pause) {
  uint32_t start = clock();
  while (!released()) {
    if (uint32_t(clock() - start) >= 5000) return false;
    pause();
  }
  return true;
}

inline WeatherSchedule weatherFinishSchedule(WeatherSchedule before, int64_t now, int64_t lastDay) {
  if (before.clockValid && before.target <= now && weatherLocalDay(before.target) != lastDay)
    return {true, before.target, 1, false};
  return weatherSchedule(now, lastDay);
}

struct WeatherWakeRegistration {
  bool buttons, timer, retry, buttonsFailed, held;
  uint64_t seconds;
  bool canSleep() const { return buttons || timer; }
  bool healthy() const { return timer && !retry && !buttonsFailed && !held; }
};

// Retry a failed registration with a short timer. If only buttons remain,
// sleep is still recoverable. With no wake source, restart after a bounded wait.
template<class Buttons, class Timer, class Report, class Sleep, class Restart>
void weatherEnterSleep(uint64_t pins, uint64_t seconds, bool held, bool clockValid,
                       Buttons buttons, Timer timer, Report report, Sleep sleep, Restart restart) {
  WeatherWakeRegistration result{};
  result.buttons = pins && buttons(pins);
  result.buttonsFailed = pins && !result.buttons;
  result.held = held;
  // An invalid clock must keep the low-frequency recovery interval if only
  // button registration failed.
  result.retry = held || (result.buttonsFailed && clockValid);
  result.seconds = result.retry && seconds > 30 ? 30 : seconds;
  result.timer = timer(result.seconds);
  if (!result.timer) {
    result.retry = true;
    result.seconds = 30;
    result.timer = timer(result.seconds);
  }
  report(result);
  if (result.canSleep()) sleep();
  else restart();
}
