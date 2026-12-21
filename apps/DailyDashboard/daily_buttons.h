#pragma once
#include <stdint.h>

enum class DailyButtonAction { None, NextScreen, Refresh, Unknown };

inline DailyButtonAction dailyButtonAction(bool ext1, uint64_t pins) {
  if (!ext1) return DailyButtonAction::None;
  // Screen-facing middle is BOOT/GPIO0. Prefer it on simultaneous wakes
  // so a screen-selection press never starts an unintended refresh.
  if (pins & 1ULL) return DailyButtonAction::NextScreen;
  if (pins & (1ULL << 21)) return DailyButtonAction::Refresh;
  return DailyButtonAction::Unknown;
}
