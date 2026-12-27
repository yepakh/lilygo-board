#include <cassert>
#include <cstring>
#include <set>
#include <string>
#include "../daily_schedule.h"
#include "../daily_model.h"

static int64_t utc(int y, int m, int d, int h = 0, int min = 0) {
  return weatherCivilDays(y, m, d) * daySeconds + h * 3600 + min * 60;
}

int main() {
  assert(dailyRefreshTarget(weatherCivilDays(2026, 3, 29), 2 * 60 + 30) == utc(2026, 3, 29, 1));
  assert(dailyRefreshTarget(weatherCivilDays(2026, 10, 25), 2 * 60 + 30) == utc(2026, 10, 25, 0, 30));
  auto next = dailySchedule(utc(2026, 3, 28, 23, 30), 7 * 60, -1);
  assert(next.clockValid && next.target == utc(2026, 3, 29, 5));
  auto after = dailySchedule(utc(2026, 3, 29, 5, 1), 7 * 60, -1);
  assert(after.target == utc(2026, 3, 30, 5));
  assert(!dailySchedule(0, 420, -1).clockValid);
  assert(dailyScheduledWake(utc(2026, 3, 29, 6), utc(2026, 3, 29, 5), -1));
  assert(!dailyScheduledWake(utc(2026, 3, 29, 6), utc(2026, 3, 29, 5), weatherCivilDays(2026, 3, 29)));
  assert(!dailyScheduledWake(utc(2026, 3, 29, 4, 59), utc(2026, 3, 29, 5), -1));
  assert(dailyRefreshTarget(weatherCivilDays(2026, 12, 31), 1439) == utc(2026, 12, 31, 22, 59));
  assert(dailySchedule(utc(2026, 12, 31, 23), 0, -1).target == utc(2027, 1, 1, 23));
  assert(!dailySchedule(utc(2026, 1, 1), 1440, -1).clockValid);
  assert(dailyNextScreen(0) == 1 && dailyNextScreen(1) == 0);
  assert(dailyNextScreen(-1) == 0 && dailyNextScreen(2) == 0);

  assert(dailyPhraseCount == 366);
  std::set<std::string> phrases;
  int attributed = 0;
  for (const auto& phrase : dailyPhrases) {
    assert(*phrase.text && strlen(phrase.text) <= 80);
    phrases.insert(phrase.text);
    if (*phrase.attribution) ++attributed;
  }
  assert(phrases.size() == 366 && attributed == 4);
  assert(dailyPhraseIndex(0) == 0);
  int64_t first = utc(2028, 2, 28, 12);
  std::set<size_t> indexes;
  for (int i = 0; i < 366; ++i) {
    size_t index = dailyPhraseIndex(first + i * daySeconds);
    assert(index == dailyPhraseIndex(first + i * daySeconds + 3600));
    indexes.insert(index);
  }
  assert(indexes.size() == 366);
  assert(dailyPhraseIndex(utc(2028, 2, 29, 12)) != dailyPhraseIndex(utc(2028, 3, 1, 12)));
}
