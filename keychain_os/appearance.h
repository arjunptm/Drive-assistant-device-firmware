#pragma once
#include <stdint.h>

namespace appearance {
constexpr uint8_t levels[] = {24, 64, 112, 160, 208, 255};
constexpr uint8_t count = sizeof(levels) / sizeof(*levels);
constexpr uint8_t fallback = 1;
struct Brightness {
  uint8_t index = fallback, saved = fallback;
  bool failed = false;
  uint32_t changed = 0;
  void restore(uint8_t value) {
    for (uint8_t i = 0; i < count; ++i)
      if (levels[i] == value) index = saved = i;
  }
  uint8_t value() const { return levels[index]; }
  bool step(int x, int y, uint32_t now) {
    if (y < 202 || y > 252 || x < 64 || x > 402) return false;
    if (x <= 160 && index > 0) --index;
    else if (x >= 306 && index + 1 < count) ++index;
    else return false;
    changed = now;
    failed = false;
    return true;
  }
  bool due(uint32_t now) const {
    return index != saved && !failed && now - changed >= 1500;
  }
};
} // namespace appearance
