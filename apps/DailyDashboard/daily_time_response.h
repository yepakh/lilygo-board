#pragma once

#include <LilyGoWeatherFlow.h>
#include "daily_clock.h"

enum class DailyTimeResponseState { Reading, Complete, Http, Invalid };

// The manager returns a small, uncompressed response with Content-Length.
// The caller enforces the total network deadline, including partial responses.
struct DailyTimeResponse {
  WeatherHeaders headers;
  DailyTimeResponseState state = DailyTimeResponseState::Reading;
  bool readingBody = false;
  char body[65]{};
  size_t count = 0;
  int64_t seconds = 0;
  explicit DailyTimeResponse(uint32_t now) : headers(now) {}
  DailyTimeResponseState feed(char c, uint32_t now) {
    if (state != DailyTimeResponseState::Reading) return state;
    if (!readingBody) {
      WeatherHeaderResult result = headers.feed(c, now);
      if (result == WeatherHeaderResult::HttpError) state = DailyTimeResponseState::Http;
      else if (result == WeatherHeaderResult::Invalid || result == WeatherHeaderResult::Timeout)
        state = DailyTimeResponseState::Invalid;
      else if (result == WeatherHeaderResult::Complete) {
        if (!headers.hasLength || headers.chunked || !headers.bodyLength || headers.bodyLength >= sizeof body)
          state = DailyTimeResponseState::Invalid;
        else readingBody = true;
      }
    } else {
      if (!c) return state = DailyTimeResponseState::Invalid;
      body[count++] = c;
      if (count == headers.bodyLength) {
        body[count] = 0;
        state = dailyParseTime(body, seconds) ? DailyTimeResponseState::Complete : DailyTimeResponseState::Invalid;
      }
    }
    return state;
  }
};
