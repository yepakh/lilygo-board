#pragma once
#include <LilyGoWeatherRender.h>
#include "daily_model.h"
#include "daily_schedule.h"
#include "daily_weather.h"

inline void dailyRule(int x, int y, int width, uint8_t gray = 0xBB) {
  epd_fill_rect(x, y, width, 1, gray, page);
}
inline void dailyVertical(int x, int y, int height, uint8_t gray = 0xBB) {
  epd_fill_rect(x, y, 1, height, gray, page);
}
inline int dailyTextWidth(const char* text, int scale) {
  int32_t x = 0, y = baseline, left, top, width, height;
  get_text_bounds(&FiraSans, text, &x, &y, &left, &top, &width, &height, nullptr);
  return height > 0 ? (int(width) * scale + 99) / 100 : 0;
}
inline void dailyFitted(int x, int y, const char* text, int scale, int width, int align = 0, bool bold = false) {
  char safe[100];
  copyBusLabel(safe, sizeof safe, text);
  int minimum = scale * 70 / 100;
  while (scale > minimum && dailyTextWidth(safe, scale) > width) --scale;
  if (dailyTextWidth(safe, scale) > width) {
    int available = width * 100 / scale - dailyTextWidth("...", 100);
    fitBusText(safe, available, [](const char* value) { return dailyTextWidth(value, 100); });
    if (strlen(safe) + 3 < sizeof safe) strcat(safe, "...");
  }
  if (*safe) {
    label(x, y, safe, scale, align);
    if (bold) label(x + 1, y, safe, scale, align);
  }
}
inline void dailyStamp(char* out, size_t size, int64_t stamp, const char* prefix) {
  if (!weatherClockValid(stamp)) { snprintf(out, size, "%s --", prefix); return; }
  WeatherDate d = weatherLocalDate(stamp);
  snprintf(out, size, "%s %d %s %02d:%02d", prefix, d.day, weatherMonth(d.month), d.hour, d.minute);
}

// Wrap at words using the same font metrics as the panel. A single long word
// is split when necessary, so every line stays inside the left column.
inline int dailyWrap(const char* phrase, int scale, char lines[5][80], int maxWidth) {
  int count = 0;
  const char* p = phrase;
  while (*p && count < 5) {
    while (*p == ' ') ++p;
    if (!*p) break;
    size_t n = 0, lastSpace = 0;
    while (p[n] && n < 79) {
      char candidate[80];
      memcpy(candidate, p, n + 1); candidate[n+1] = 0;
      if (dailyTextWidth(candidate, scale) > maxWidth) break;
      if (p[n] == ' ') lastSpace = n;
      ++n;
    }
    if (p[n] && n < 79 && lastSpace) n = lastSpace;
    if (!n) n = 1;
    memcpy(lines[count], p, n); lines[count][n] = 0;
    p += n;
    ++count;
  }
  return *p ? 6 : count;
}
inline void dailyQuote(int64_t now) {
  const DailyPhrase& phrase = dailyPhrases[dailyPhraseIndex(now)];
  char lines[5][80]{};
  int scale = 68, limit = *phrase.attribution ? 3 : 4;
  int count = dailyWrap(phrase.text, scale, lines, 342);
  while (count > limit && scale > 44) {
    scale -= 4;
    count = dailyWrap(phrase.text, scale, lines, 342);
  }
  if (count > 5) count = 5;
  int spacing = scale >= 60 ? 28 : 23;
  int total = count * spacing + (*phrase.attribution ? 19 : 0);
  int y = 390 + (126 - total) / 2 + spacing - 4;
  for (int i = 0; i < count; ++i, y += spacing) label(206, y, lines[i], scale, 1);
  if (*phrase.attribution) dailyFitted(206, y - 3, phrase.attribution, 43, 342, 1);
}

struct DailyHeaderTime {
  int64_t transit, weather;
  bool transitSaved, weatherSaved;
};

inline bool dailySameMinute(int64_t a, int64_t b) {
  return weatherClockValid(a) && weatherClockValid(b) && a / 60 == b / 60;
}

// Only a timestamp from today's Berlin date belongs beside today's date.
inline void dailyConsiderHeader(DailyHeaderTime& header, int64_t stamp, DailySource view, int64_t now, bool weather) {
  if (view == DailySource::Unavailable || !weatherClockValid(now) || !weatherClockValid(stamp)
      || weatherLocalDay(stamp) != weatherLocalDay(now)) return;
  if (weather) { header.weather = stamp; header.weatherSaved = view == DailySource::Saved; }
  else { header.transit = stamp; header.transitSaved = view == DailySource::Saved; }
}

inline bool dailyPanelStampNeeded(int64_t stamp, DailySource view, const DailyHeaderTime& header, bool weather) {
  return view != DailySource::Unavailable && !dailySameMinute(stamp, weather ? header.weather : header.transit);
}

// Both screens use the same local date and update text in the top header.
inline void renderDailyHeader(int64_t now, const DailyHeaderTime& header, int battery, bool forecast) {
  char text[80];
  if (weatherClockValid(now)) {
    WeatherDate d = weatherLocalDate(now);
    int n = snprintf(text, sizeof text, "%s, %d %s", weatherWeekdayName(weatherWeekday(weatherLocalDay(now))),
                     d.day, weatherMonth(d.month));
    if (n > 0 && size_t(n) < sizeof text && header.transit && header.weather
        && (!dailySameMinute(header.transit, header.weather) || header.transitSaved != header.weatherSaved)) {
      WeatherDate t = weatherLocalDate(header.transit), w = weatherLocalDate(header.weather);
      snprintf(text + n, sizeof text - n, " · Transit %02d:%02d%s · Weather %02d:%02d%s%s",
               t.hour, t.minute, header.transitSaved && !header.weatherSaved ? " (Saved)" : "",
               w.hour, w.minute, header.weatherSaved && !header.transitSaved ? " (Saved)" : "",
               header.transitSaved && header.weatherSaved ? " · Saved" : "");
    } else if (n > 0 && size_t(n) < sizeof text && (header.transit || header.weather)) {
      WeatherDate u = weatherLocalDate(header.transit ? header.transit : header.weather);
      snprintf(text + n, sizeof text - n, " · Updated %02d:%02d%s", u.hour, u.minute,
               header.transitSaved || header.weatherSaved ? " · Saved" : "");
    }
  } else strcpy(text, "Clock unavailable");
  dailyFitted(29, 39, text, 54, 700);
  // Leave extra space before the percentage on the forecast screen.
  int iconX = forecast ? 850 : 866;
  epd_draw_rect(iconX, 20, 25, 16, 0, page); epd_fill_rect(iconX + 25, 25, 3, 6, 0, page);
  if (battery >= 0 && battery <= 100) {
    if (battery) epd_fill_rect(iconX + 3, 23, max(1, 19*battery/100), 10, 0, page);
    snprintf(text, sizeof text, "%d%%", battery);
  } else strcpy(text, "--");
  dailyFitted(934, 36, text, 43, forecast ? 48 : 42, 2);
  dailyRule(26, 48, 908, 0);
}

inline void renderDailyForecast(const DailySettings& settings, const DailyWeather* weather,
                                DailySource view, int64_t now, int battery, const DailyHeaderTime& header) {
  char text[80];
  renderDailyHeader(now, header, battery, true);
  dailyFitted(29, 76, settings.location.name, 55, 400, 0, true);
  if (weather && dailyPanelStampNeeded(weather->snapshot.fetched, view, header, true)) {
    dailyStamp(text, sizeof text, weather->snapshot.fetched, view == DailySource::Saved ? "Saved" : "Updated");
    dailyFitted(934, 76, text, 42, 221, 2);
  }
  dailyRule(28, 88, 905);
  dailyRule(28, 303, 905);
  for (int col = 1; col < 5; ++col) {
    int x = 28 + col * 905 / 5;
    dailyVertical(x, 101, 194);
    dailyVertical(x, 321, 189);
  }
  static const char* weekdays[] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  bool clockValid = weatherClockValid(now);
  for (int i = 0; i < dailyForecastDays; ++i) {
    int col = i % 5, row = i / 5, x = 28 + (2*col + 1)*905/10, y = row*215;
    int64_t day = clockValid ? weatherLocalDay(now) + i : 0;
    if (clockValid) {
      WeatherDate d = weatherUtcDate(day * daySeconds);
      snprintf(text, sizeof text, "%s %d", weekdays[weatherWeekday(day)], d.day);
    } else strcpy(text, "--");
    dailyFitted(x, 116 + y, text, 64, 158, 1, true);
    const WeatherDay* forecast = weather && view != DailySource::Unavailable && clockValid
        ? dailyForecastFor(*weather, dailyDateKey(day)) : nullptr;
    if (!forecast) {
      dailyFitted(x, 192 + y, "Unavailable", 51, 154, 1);
      continue;
    }
    drawWeatherIcon(x, 165 + y, 155, forecast->code);
    weatherPair(text, sizeof text, forecast->high, forecast->low);
    dailyFitted(x, 246 + y, text, 77, 160, 1, true);
    char rain[16]; weatherPercent(rain, sizeof rain, forecast->precipitation);
    snprintf(text, sizeof text, "%s precip.", rain);
    dailyFitted(x, 279 + y, text, 52, 160, 1);
  }
}

inline void renderDaily(const DailySettings& settings, const DailyTransit* transit, DailySource transitView,
                        const WeatherSnapshot* weather, DailySource weatherView, int64_t now, int battery,
                        int screen = 0, const DailyWeather* forecast = nullptr) {
  char text[80], a[24], b[24];
  DailyHeaderTime header{};
  if (screen == 1) {
    if (weather) dailyConsiderHeader(header, weather->fetched, weatherView, now, true);
    renderDailyForecast(settings, forecast, weatherView, now, battery, header); return;
  }
  if (transit) dailyConsiderHeader(header, transit->fetched, transitView, now, false);
  if (weather) dailyConsiderHeader(header, weather->fetched, weatherView, now, true);
  renderDailyHeader(now, header, battery, false);
  dailyVertical(411, 66, 449, 0);
  dailyRule(26, 118, 359);
  dailyRule(26, 375, 359, 0);

  const char* stop = transit && transit->name[0] ? transit->name :
      !strcmp(settings.stopId, "33000736") ? "Bannewitzer Straße" : settings.stopId;
  dailyFitted(31, 99, stop, 92, 274, 0, true);
  epd_draw_rect(320, 66, 62, 39, 0, page);
  dailyFitted(351, 96, settings.line, 76, 52, 1, true);
  if (!transit || transitView == DailySource::Unavailable) {
    dailyFitted(206, 226, "Transit unavailable", 73, 350, 1, true);
    dailyFitted(206, 259, "Refresh with left button", 50, 350, 1);
  } else if (!transit->count) {
    dailyFitted(206, 226, "No departures", 73, 350, 1, true);
  } else {
    dailyVertical(205, 127, 227);
    for (int row = 1; row < 3; ++row) {
      dailyRule(31, 125 + row * 77, 165);
      dailyRule(217, 125 + row * 77, 163);
    }
    for (int i = 0; i < transit->count && i < dailyDepartureCount; ++i) {
      const DailyDeparture& dep = transit->departures[i];
      WeatherDate d = weatherLocalDate(dep.scheduled);
      int x = i % 2 ? 298 : 113, y = 175 + (i / 2) * 77;
      snprintf(text, sizeof text, "%02d:%02d", d.hour, d.minute);
      dailyFitted(x, y, text, 113, 156, 1, true);
      if (dep.hasDelta && dep.delta) {
        snprintf(text, sizeof text, "%+d min", dep.delta);
        dailyFitted(x, y + 22, text, 48, 150, 1);
      }
    }
  }
  if (transit && dailyPanelStampNeeded(transit->fetched, transitView, header, false)) {
    dailyStamp(text, sizeof text, transit->fetched, transitView == DailySource::Saved ? "Saved" : "Updated");
    dailyFitted(383, 369, text, 40, 170, 2);
  }
  dailyQuote(now);

  dailyFitted(438, 93, settings.location.name, 88, 257, 0, true);
  if (weather && dailyPanelStampNeeded(weather->fetched, weatherView, header, true)) {
    dailyStamp(text, sizeof text, weather->fetched, weatherView == DailySource::Saved ? "Saved" : "Updated");
    dailyFitted(934, 91, text, 42, 221, 2);
  }
  if (!weather || weatherView == DailySource::Unavailable) {
    dailyFitted(685, 230, "Weather unavailable", 80, 460, 1, true);
    dailyFitted(685, 270, "Refresh with left button", 55, 460, 1);
    return;
  }
  drawWeatherIcon(469, 133, 140, weather->current.code, weather->current.daylight);
  weatherTemperature(text, sizeof text, weather->current.temperature, true);
  dailyFitted(511, 136, text, 120, 157, 0, true);
  dailyFitted(510, 161, weatherDescription(weather->current.code), 47, 207);
  dailyFitted(829, 121, "Feels like", 48, 160, 1);
  weatherTemperature(text, sizeof text, weather->current.apparent);
  dailyFitted(829, 156, text, 83, 160, 1, true);
  dailyRule(433, 172, 502);
  const int centers[] = {518, 686, 854};
  const char* titles[] = {"Today", "Feels like", "Rain/snow"};
  weatherPair(a, sizeof a, weather->high, weather->low);
  weatherPair(b, sizeof b, weather->apparentHigh, weather->apparentLow);
  weatherPercent(text, sizeof text, weather->precipitation);
  const char* values[] = {a, b, text};
  for (int i = 0; i < 3; ++i) {
    if (i) dailyVertical((centers[i-1] + centers[i]) / 2, 179, 55);
    dailyFitted(centers[i], 196, titles[i], 47, 151, 1);
    dailyFitted(centers[i], 232, values[i], 80, 158, 1, true);
  }
  dailyRule(433, 246, 502, 0);
  dailyRule(433, 382, 502);
  for (int i = 0; i < weatherHours; ++i) {
    const WeatherHour& hour = weather->hours[i];
    int col = i % 6, row = i / 6, x = 433 + (2*col + 1)*502/12, y = row*137;
    if (col) dailyVertical(433 + col*502/6, 255 + y, 113);
    WeatherDate d = weatherLocalDate(hour.time);
    snprintf(text, sizeof text, "%02d:%02d", d.hour, d.minute);
    dailyFitted(x, 273 + y, text, 43, 74, 1);
    drawWeatherIcon(x, 300 + y, 65, hour.code, hour.daylight);
    weatherTemperature(text, sizeof text, hour.temperature);
    dailyFitted(x, 341 + y, text, 72, 76, 1, true);
    weatherPercent(text, sizeof text, hour.precipitation);
    dailyFitted(x, 368 + y, text, 43, 74, 1);
  }
}
