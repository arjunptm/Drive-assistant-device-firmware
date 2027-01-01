#pragma once
#include "navigation.h"

namespace face {
struct Glyph { uint16_t offset; int8_t x, y; uint8_t w, h, advance; };
struct Font {
  const Glyph *glyphs;
  const uint8_t *mask;
  int first, last;
  const Glyph &get(int c) const { return glyphs[c >= first && c <= last ? c - first : 0]; }
};
extern const Font &headlineFont, &labelFont, &detailFont;

inline int width(const Font &font, const char *s, int length = 193) {
  int w = 0;
  while (length-- > 0 && *s) w += font.get(*s++).advance;
  return w;
}
inline void text(uint16_t *p, const Font &font, const char *s, int x, int baseline, uint16_t color) {
  for (; *s; ++s) {
    const auto &g = font.get(*s);
    const auto *mask = font.mask + g.offset;
    int k = 0;
    for (int j = 0; j < g.h; ++j) {
      for (int i = 0; i < g.w; ++i, ++k) {
        const int a = (k & 1) ? mask[k / 2] & 15 : mask[k / 2] >> 4;
        const int px = x + g.x + i, py = baseline + g.y + j;
        if (!a || unsigned(px) >= nav::side || unsigned(py) >= nav::side) continue;
        p[py * nav::side + px] = uint16_t((((color >> 11) * a / 15) << 11) |
            ((((color >> 5) & 63) * a / 15) << 5) | ((color & 31) * a / 15));
      }
    }
    x += g.advance;
  }
}
inline void center(uint16_t *p, const Font &font, const char *s, int y, uint16_t color = 0xffff) {
  text(p, font, s, (nav::side - width(font, s)) / 2, y, color);
}

} // namespace face
