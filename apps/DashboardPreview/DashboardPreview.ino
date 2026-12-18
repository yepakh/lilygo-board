#include <Arduino.h>
#include "epd_driver.h"
#include "firasans.h"

// Static single-stop preview. All coordinates are in landscape panel pixels.
constexpr int W = EPD_WIDTH, H = EPD_HEIGHT, margin = 28, rightEdge = W - margin;
constexpr int stripHeight = 60, baseline = 42;
uint8_t *page, *strip;

int shade(int x, int y) {
  return (strip[y * (W / 2) + x / 2] >> (4 * (x & 1))) & 15;
}

// Render the built-in font once per label, then scale its antialiased pixels.
// Alignment uses the actual ink edges, independent of the font's side bearings.
void label(int anchor, int base, const char* value, int percent, int align = 0) {
  memset(strip, 255, W * stripHeight / 2);
  int32_t x = 5, y = baseline;
  writeln(&FiraSans, value, &x, &y, strip);
  int first = W, last = -1;
  for (int j = 0; j < stripHeight; ++j)
    for (int i = 0; i < W; ++i)
      if (shade(i,j) < 15) {
        first = min(first,i);
        last = max(last,i);
      }
  if (last < first) return;
  int width = ((last - first + 1) * percent + 99) / 100;
  int left = anchor - width * align / 2;  // 0 left, 1 centered, 2 right
  for (int j = 0; j < (stripHeight - 1) * percent / 100; ++j) {
    int sy = j * 100 / percent, fy = j * 100 % percent;
    for (int i = 0; i < width; ++i) {
      int sx = first + i * 100 / percent, fx = i * 100 % percent;
      int next = min(sx + 1, W - 1);
      int a = shade(sx,sy) * (percent-fx) + shade(next,sy) * fx;
      int b = shade(sx,sy+1) * (percent-fx) + shade(next,sy+1) * fx;
      int gray = (a * (percent-fy) + b * fy) / (percent * percent);
      if (gray < 15) epd_draw_pixel(left+i, base+j-baseline*percent/100, gray*17, page);
    }
  }
}

void cloud(int x, int y) {
  for (int inset : {0, 3}) {
    uint8_t color = inset ? 255 : 0;
    epd_fill_circle(x-12, y+3, 10-inset, color, page);
    epd_fill_circle(x, y-2, 15-inset, color, page);
    epd_fill_circle(x+13, y+3, 10-inset, color, page);
    epd_fill_rect(x-12, y+2, 26, 12-inset, color, page);
  }
}

void setup() {
  page = (uint8_t*)ps_malloc(W * H / 2);
  strip = (uint8_t*)ps_malloc(W * stripHeight / 2);
  if (!page || !strip) return;
  memset(page, 255, W * H / 2);
  label(margin, 46, "08:42", 88);
  label(152, 46, "Friday, 18 Dec", 72);
  cloud(688, 35);
  label(730, 46, "6°C", 76);
  label(rightEdge, 46, "82%", 72, 2);
  epd_draw_rect(818, 25, 36, 21, 0, page);
  epd_draw_rect(819, 26, 34, 19, 0, page);
  epd_fill_rect(854, 31, 4, 9, 0, page);
  epd_fill_rect(822, 29, 23, 13, 0, page);
  for (int line : {71, H-71})
    epd_fill_rect(margin, line, W-2*margin, 2, 0, page);

  label(margin, 137, "Stop A", 124);
  label(rightEdge, 136, "Leave at 08:50", 96, 2);
  const char* times[] = {"08:51", "09:03", "09:11", "09:23"};
  for (int i = 0; i < 4; ++i) {
    int row = 211 + 72*i;
    label(margin, row, i%2 ? "85" : "62", 96);
    label(122, row, i%2 ? "Main station" : "City centre", 94);
    label(rightEdge, row, times[i], 100, 2);
    if (!i) label(rightEdge-135, row, "+2 min", 72, 2);
  }
  label(margin, H-26, "Stop 1 of 2", 72);
  label(W/2, H-26, "Rain 30%", 72, 1);
  label(rightEdge, H-26, "Updated 08:40", 72, 2);
  for (int dot : {275, 656}) epd_fill_circle(dot, H-36, 4, 0, page);

  epd_init();
  epd_poweron();
  epd_clear();
  epd_draw_grayscale_image(epd_full_screen(), page);
  epd_poweroff_all();
  free(strip);
  free(page);
}

void loop() { delay(1000); }
