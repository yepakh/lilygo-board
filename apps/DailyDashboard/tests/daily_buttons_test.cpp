#include <cassert>
#include "../daily_buttons.h"

int main() {
  const uint64_t middle = 1ULL, left = 1ULL << 21;
  assert(dailyButtonAction(false, left) == DailyButtonAction::None);
  assert(dailyButtonAction(true, left) == DailyButtonAction::Refresh);
  assert(dailyButtonAction(true, middle) == DailyButtonAction::NextScreen);
  assert(dailyButtonAction(true, middle | left) == DailyButtonAction::NextScreen);
  assert(dailyButtonAction(true, 0) == DailyButtonAction::Unknown);
  assert(dailyButtonAction(true, 1ULL << 12) == DailyButtonAction::Unknown);
}
