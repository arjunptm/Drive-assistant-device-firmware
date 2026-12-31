#pragma once
#include <math.h>
#include <initializer_list>
#include <stdint.h>

namespace edge {
constexpr uint16_t rgb(int r, int g, int b) {
  return uint16_t((r >> 3) << 11 | (g >> 2) << 5 | (b >> 3));
}
constexpr uint16_t track = rgb(35, 46, 54);
constexpr uint16_t ice = rgb(101, 206, 255);
constexpr uint16_t amber = rgb(220, 155, 69);
constexpr uint16_t mutedRed = rgb(178, 77, 74);
constexpr float transition = 0.75f;
// Measure inward from the 466 px panel circle. No stroke lost to overscan.
constexpr float thickness = 13.0f;

inline uint16_t gradient(float turn) {
  if (turn <= transition) return ice;
  const float t = (turn - transition) / (1 - transition);
  return rgb(101 + int(t * 154), 206 - int(t * 28), 255 - int(t * 184));
}

// Clockwise from north. Only visit the narrow annulus. The fixed angular
// palette is independent of the current endpoint, including during retreat.
inline void paint(uint16_t *pixels, int side, float progress, uint16_t warning = 0,
                  uint8_t opacity = 255) {
  const float center = (side - 1) * .5f, outer = side * .5f;
  const float inner = outer - thickness;
  const float angle = 6.28318531f * progress;
  const float sx = sinf(angle), cy = cosf(angle);
  for (int y = 0; y < side; ++y) {
    const float dy = y - center;
    const int start = int(ceilf(center - sqrtf(outer * outer - dy * dy)));
    const int gap = int(ceilf(center - sqrtf(fmaxf(0, inner * inner - dy * dy))));
    for (int i = start < 0 ? 0 : start; i < gap; ++i) {
      for (int x : {i, side - 1 - i}) {
        const float dx = x - center;
        const bool before = dx * cy + dy * sx <= 0;
        const bool lit = progress >= 1 || (progress > 0 &&
            (progress <= .5f ? dx >= 0 && before : dx >= 0 || before));
        uint16_t color = track;
        if (warning) color = warning;
        else if (lit) color = dx < 0 && dy < 0
            ? gradient(1 + atan2f(dx, -dy) / 6.28318531f) : ice;
        if (lit && !warning && opacity != 255) {
          auto blend = [=](int shift, int mask) {
            int base = (track >> shift) & mask;
            int tip = (color >> shift) & mask;
            return (base + ((tip - base) * opacity + 127) / 255) << shift;
          };
          color = uint16_t(blend(11,31) | blend(5,63) | blend(0,31));
        }
        pixels[y * side + x] = color;
      }
    }
  }
}
} // namespace edge
