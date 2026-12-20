#pragma once
#include <Arduino.h>
#include "epd_driver.h"
#include "firasans.h"

// Dashboard renderer. All coordinates are in landscape panel pixels.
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
  // Scan only the rendered label, retaining a glyph overhang margin.
  const int scanWidth = min(W, int(x) + 50);
  int first = W, last = -1;
  for (int j = 0; j < stripHeight; ++j)
    for (int i = 0; i < scanWidth; ++i)
      if (shade(i,j) < 15) {
        first = min(first,i);
        last = max(last,i);
      }
  if (last < first) return;
  percent = min(percent, 100 * (W - 2*margin) / (last-first+1));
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
      if (gray < 15) {
        int px = left+i, py = base+j-baseline*percent/100;
        if (px < 0 || px >= W || py < 0 || py >= H) continue;
        int background = (page[py*(W/2)+px/2] >> (4*(px&1))) & 15;
        epd_draw_pixel(px, py, min(gray,background)*17, page);
      }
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
