#pragma once
#include <stdio.h>
#include <time.h>
#include "bus_response.h"

// Each original batch ended with a newline. write_string also processes the
// empty final line, leaving one font advance before the next batch.
inline void appendBusBatch(BusRow (&rows)[maxBusDepartures], int& count, int& nextLine,
                           const BusRow (&batch)[maxBusDepartures], int batchCount) {
  for (int i = 0; i < batchCount && i < maxBusDepartures && count < maxBusDepartures; ++i) {
    rows[count] = batch[i];
    rows[count++].displayLine = nextLine++;
  }
  ++nextLine;
}

// Preserve the original FiraSans positions and text formatting.
template <typename Draw>
void drawOriginalBusBoard(Draw draw, const char* title,
                          const BusRow (&rows)[maxBusDepartures], int count,
                          time_t now, const char* battery, int fontAdvance) {
  char clock[64] = "";
  tm* local = localtime(&now);
  if (local) strftime(clock, sizeof clock, "%b %d, %a %R", local);
  draw(10, 40, title);
  draw(10, 540 - 10, clock);
  draw(960 - 100, 540 - 10, battery);
  for (int i = 0; i < count && i < maxBusDepartures; ++i) {
    char scheduled[8] = "";
    local = localtime(&rows[i].scheduled);
    if (local) strftime(scheduled, sizeof scheduled, "%R", local);
    char delay[32] = "";
    if (rows[i].actual) {
      long long diff = (static_cast<long long>(rows[i].actual) - rows[i].scheduled) / 60;
      if (diff) snprintf(delay, sizeof delay, "(%+lld')", diff);
    }
    char text[256];
    snprintf(text, sizeof text, "%d) %s - %s: %s%s", i + 1, rows[i].line,
             rows[i].direction, scheduled, delay);
    draw(50, 100 + rows[i].displayLine * fontAdvance, text);
  }
}
