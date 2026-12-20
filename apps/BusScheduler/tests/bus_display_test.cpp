#include "../bus_display.h"
#include <cassert>
#include <string>
#include <vector>

struct Call { int x, y; std::string text; };

int main() {
  tm local{};
  local.tm_year = 125; local.tm_mon = 0; local.tm_mday = 1; local.tm_isdst = -1;
  time_t now = mktime(&local);
  BusRow rows[maxBusDepartures]{};
  strcpy(rows[0].line, "66"); strcpy(rows[0].direction, "Hauptbahnhof");
  rows[0].scheduled = now + 8 * 3600 + 5 * 60;
  rows[0].actual = rows[0].scheduled + 3 * 60;
  strcpy(rows[1].line, "3"); strcpy(rows[1].direction, "Sued");
  rows[1].scheduled = now + 9 * 3600;
  std::vector<Call> calls;
  auto draw = [&](int x, int y, const char* text) { calls.push_back({x, y, text}); };
  drawOriginalBusBoard(draw, "Dresden - Suedhoehe", rows, 2, now, "85%", 50);
  assert(calls.size() == 5);
  assert(calls[0].x == 10 && calls[0].y == 40 && calls[0].text == "Dresden - Suedhoehe");
  assert(calls[1].x == 10 && calls[1].y == 530 && calls[1].text == "Jan 01, Wed 00:00");
  assert(calls[2].x == 860 && calls[2].y == 530 && calls[2].text == "85%");
  assert(calls[3].x == 50 && calls[3].y == 100 && calls[3].text == "1) 66 - Hauptbahnhof: 08:05(+3')");
  assert(calls[4].x == 50 && calls[4].y == 150 && calls[4].text == "2) 3 - Sued: 09:00");
}
