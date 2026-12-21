#pragma once

#include <LilyGoDisplay.h>
#include <LilyGoWeatherModel.h>

enum class WeatherView { Fresh, Stale, Unavailable };

inline void weatherLabel(int x, int base, const char* text, int scale, int width, int align = 0, bool bold = false) {
  // Measure before writing into the fixed-width font strip.
  int32_t pen = 0, line = baseline, left, top, w, h;
  get_text_bounds(&FiraSans, text, &pen, &line, &left, &top, &w, &h, nullptr);
  if (w <= 0 || w > W - 10) return;
  scale = min(scale, width * 100 / int(w));
  if (scale > 0) {
    label(x, base, text, scale, align);
    if (bold) label(x + (scale >= 100 ? 2 : 1), base, text, scale, align);
  }
}

struct WeatherIcon {
  int x, y, scale;
  int dx(int n) const { return x + n * scale / 100; }
  int dy(int n) const { return y + n * scale / 100; }
  void line(int x1, int y1, int x2, int y2, uint8_t c = 0) const {
    epd_draw_line(dx(x1), dy(y1), dx(x2), dy(y2), c, page);
    epd_draw_line(dx(x1) + 1, dy(y1), dx(x2) + 1, dy(y2), c, page);
    epd_draw_line(dx(x1), dy(y1) + 1, dx(x2), dy(y2) + 1, c, page);
  }
  void circle(int cx, int cy, int r, uint8_t c) const {
    epd_fill_circle(dx(cx), dy(cy), max(1, r * scale / 100), c, page);
  }
  void sun(bool daylight, bool partly = false) const {
    int sx = partly ? -13 : 0, sy = partly ? -12 : 0;
    if (!daylight) {
      circle(sx, sy, 10, 0); circle(sx + 5, sy - 4, 9, 255);
      return;
    }
    circle(sx, sy, 9, 0); circle(sx, sy, 6, 255);
    for (int i = 0; i < 8; ++i) {
      double angle = i * PI / 4;
      line(sx + int(12 * cos(angle)), sy + int(12 * sin(angle)),
           sx + int(17 * cos(angle)), sy + int(17 * sin(angle)));
    }
  }
  void cloud() const {
    for (int inset : {0, 3}) {
      uint8_t c = inset ? 255 : 0;
      circle(-12, 4, 9 - inset, c); circle(0, -2, 14 - inset, c);
      circle(13, 4, 9 - inset, c);
      epd_fill_rect(dx(-12 + inset), dy(3), max(1, (26 - 2*inset) * scale / 100),
                    max(1, (10 - inset) * scale / 100), c, page);
    }
  }
};

inline void drawWeatherIcon(int x, int y, int scale, int code, int daylight = 1) {
  WeatherIcon icon{x, y, scale};
  WeatherKind kind = weatherKind(code);
  if (kind == WeatherKind::Clear || kind == WeatherKind::MostlyClear) { icon.sun(daylight == 1); return; }
  if (kind == WeatherKind::Unknown) {
    weatherLabel(x, y + 7, "?", 55 * scale / 100, 25 * scale / 100, 1);
    return;
  }
  if (kind == WeatherKind::PartlyCloudy) icon.sun(daylight == 1, true);
  icon.cloud();
  if (kind == WeatherKind::Rain || kind == WeatherKind::Drizzle) {
    for (int i = -10; i <= 10; i += 10) icon.line(i, 17, i - 4, 23);
  } else if (kind == WeatherKind::Snow) {
    for (int i : {-8, 8}) {
      icon.line(i - 4, 19, i + 4, 19); icon.line(i, 15, i, 23);
      icon.line(i - 3, 16, i + 3, 22); icon.line(i - 3, 22, i + 3, 16);
    }
  } else if (kind == WeatherKind::Fog) {
    icon.line(-17, 18, 17, 18); icon.line(-12, 23, 12, 23);
  } else if (kind == WeatherKind::Storm) {
    icon.line(1, 13, -5, 20); icon.line(-5, 20, 2, 20); icon.line(2, 20, -3, 26);
  }
}

inline void weatherTemperature(char* out, size_t size, int value, bool celsius = false) {
  if (value == weatherUnknown) snprintf(out, size, "--");
  else snprintf(out, size, "%d°%s", value, celsius ? "C" : "");
}
inline void weatherPercent(char* out, size_t size, int value) {
  if (value == weatherUnknown) snprintf(out, size, "--");
  else snprintf(out, size, "%d%%", value);
}
inline void weatherPair(char* out, size_t size, int high, int low) {
  char a[16], b[16];
  weatherTemperature(a, sizeof a, high); weatherTemperature(b, sizeof b, low);
  snprintf(out, size, "%s / %s", a, b);
}
inline const char* weatherMonth(int month) {
  static const char* names[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  return month >= 1 && month <= 12 ? names[month-1] : "?";
}
inline const char* weatherWeekdayName(int day) {
  static const char* names[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  return names[(day + 7) % 7];
}

// Used unchanged by the board and desktop renderer. The snapshot owns all times,
// including when it is stale and the current date has advanced.
inline void renderWeather(const WeatherLocation& location, const WeatherSnapshot* data,
                          WeatherView view, int battery) {
  constexpr int edge = 26, span = W - 2*edge;
  char text[64], a[32], b[32];
  weatherLabel(edge, 51, location.name, 105, 320);
  if (data) {
    WeatherDate d = weatherLocalDate(data->fetched);
    int weekday = weatherWeekday(weatherLocalDay(data->fetched));
    snprintf(text, sizeof text, "%s, %d %s · %s %02d:%02d", weatherWeekdayName(weekday), d.day,
             weatherMonth(d.month), view == WeatherView::Stale ? "Offline" : "Updated", d.hour, d.minute);
    weatherLabel(850, 48, text, 48, 510, 2);
  } else weatherLabel(850, 48, "Weather unavailable", 48, 400, 2);
  epd_draw_rect(873, 30, 25, 16, 0, page);
  epd_fill_rect(898, 35, 3, 6, 0, page);
  if (battery >= 0 && battery <= 100) {
    if (battery) epd_fill_rect(876, 33, max(1, 19*battery/100), 10, 0, page);
    snprintf(text, sizeof text, "%d%%", battery);
  } else strcpy(text, "--");
  weatherLabel(934, 46, text, 44, 32, 2);
  for (int y : {66, 197, 357}) epd_fill_rect(edge, y, span, 1, 0, page);
  if (!data || view == WeatherView::Unavailable) {
    weatherLabel(W/2, 249, "Weather unavailable", 95, 550, 1);
    weatherLabel(W/2, 297, "Connect to Wi-Fi and press refresh", 54, 700, 1);
    return;
  }

  drawWeatherIcon(66, 130, 145, data->current.code, data->current.daylight);
  weatherTemperature(text, sizeof text, data->current.temperature, true);
  // Keep the actual and apparent fields separated even at extreme values.
  weatherLabel(112, 145, text, 165, 132, 0, true);
  const char* description = weatherDescription(data->current.code);
  if (strlen(description) <= 16) weatherLabel(112, 177, description, 50, 138);
  else {
    char first[32];
    strncpy(first, description, sizeof first - 1); first[sizeof first - 1] = 0;
    char* split = strchr(first + 12, ' ');
    if (!split) split = strrchr(first, ' ');
    if (split) {
      size_t pos = size_t(split - first);
      *split = 0;
      weatherLabel(112, 165, first, 39, 138);
      weatherLabel(112, 187, description + pos + 1, 39, 138);
    } else weatherLabel(112, 177, description, 43, 138);
  }
  weatherLabel(315, 113, "Feels like", 47, 104, 1);
  weatherTemperature(text, sizeof text, data->current.apparent);
  weatherLabel(315, 157, text, 85, 108, 1);
  const int centers[] = {481, 658, 837};
  const char* headings[] = {"Today", "Feels like", "Rain/snow"};
  weatherPair(a, sizeof a, data->high, data->low);
  weatherPair(b, sizeof b, data->apparentHigh, data->apparentLow);
  weatherPercent(text, sizeof text, data->precipitation);
  const char* values[] = {a, b, text};
  for (int i = 0; i < 3; ++i) {
    int divider = i == 0 ? 393 : (centers[i-1] + centers[i]) / 2;
    epd_fill_rect(divider, 88, 1, 81, 0xAA, page);
    weatherLabel(centers[i], 113, headings[i], 47, 153, 1);
    weatherLabel(centers[i], 158, values[i], 83, 163, 1, true);
  }

  for (int i = 0; i < weatherHours; ++i) {
    const WeatherHour& hour = data->hours[i];
    int x = edge + (2*i+1)*span/(2*weatherHours);
    if (i) epd_fill_rect(edge + i*span/weatherHours, 215, 1, 123, 0xAA, page);
    WeatherDate d = weatherLocalDate(hour.time);
    snprintf(text, sizeof text, "%02d:%02d", d.hour, d.minute);
    weatherLabel(x, 225, text, 43, 69, 1);
    drawWeatherIcon(x, 258, 80, hour.code, hour.daylight);
    weatherTemperature(text, sizeof text, hour.temperature);
    weatherLabel(x, 309, text, 70, 69, 1, true);
    weatherPercent(text, sizeof text, hour.precipitation);
    weatherLabel(x, 338, text, 43, 69, 1);
  }
  for (int i = 0; i < weatherDays; ++i) {
    const WeatherDay& day = data->days[i];
    int x = edge + (2*i+1)*span/(2*weatherDays);
    if (i) epd_fill_rect(edge + i*span/weatherDays, 376, 1, 144, 0xAA, page);
    int year = day.date / 10000, month = day.date / 100 % 100, date = day.date % 100;
    int weekday = weatherWeekday(weatherCivilDays(year, month, date));
    snprintf(text, sizeof text, "%s %d", weatherWeekdayName(weekday), date);
    weatherLabel(x, 402, text, 52, 150, 1);
    drawWeatherIcon(x, 438, 95, day.code);
    weatherPair(text, sizeof text, day.high, day.low);
    weatherLabel(x, 486, text, 72, 165, 1, true);
    weatherPercent(text, sizeof text, day.precipitation);
    weatherLabel(x, 519, text, 48, 150, 1);
  }
}
