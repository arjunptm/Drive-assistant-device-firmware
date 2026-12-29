#ifndef KEYCHAIN_M7_SHELL
#include "navigation.h"
#include "perimeter.h"
#include <stdio.h>
#include <ctype.h>
#include <algorithm>

namespace nav {
Distance parseDistance(const char *s) {
  Distance result;
  while (*s == ' ') ++s;
  const char *begin = s;
  float value = 0, scale = 1;
  int decimals = 0;
  if (!isdigit(*s)) return {};
  while (isdigit(*s)) {
    if (s - begin >= 6) return {};
    value = value * 10 + (*s++ - '0');
  }
  if (*s == ',' || *s == '.') {
    ++s;
    if (!isdigit(*s)) return {};
    while (isdigit(*s)) {
      if (s - begin >= int(sizeof(result.number)) - 1) return {};
      ++decimals;
      scale *= .1f;
      value += (*s++ - '0') * scale;
    }
  }
  memcpy(result.number, begin, s - begin);
  while (*s == ' ') ++s;
  int n = 0;
  while (isalpha(*s) && n < 2) result.unit[n++] = *s++;
  while (*s == ' ') ++s;
  if (*s) return {};
  const int a = tolower(result.unit[0]), b = tolower(result.unit[1]);
  // A group like "1,000 ft" could also be decimal notation. Avoid a
  // false imminent turn for ambiguous whole-unit distances.
  if (decimals == 3 && value >= 1 && (a == 'f' || !b)) return {};
  float feet;
  if (a == 'f' && b == 't') feet = value;
  else if (a == 'm' && b == 'i') feet = value * 5280;
  else if (a == 'm' && !b) feet = value / .3048f;
  else if (a == 'k' && b == 'm') feet = value * 1000 / .3048f;
  else return {};
  const float fraction = feet > halfwayFeet
      ? .5f * (onsetFeet - feet) / (onsetFeet - halfwayFeet)
      : 1.f - .5f * feet / halfwayFeet;
  result.fraction = std::clamp(fraction, 0.f, 1.f);
  return result;
}

View present(bool connected, const char *payload, bool awaitingFresh, int minute) {
  View v;
  v.minute = minute;
  if (!connected) return v;
  v.status = awaitingFresh ? Status::Reconnected : Status::Waiting;
  if (!*payload) return v;
  char buffer[193]{};
  strncpy(buffer, payload, sizeof(buffer) - 1);
  char *distance = strchr(buffer, '|');
  if (!distance) return v;
  *distance++ = 0;
  char *street = strchr(distance, '|');
  if (!street) return v;
  *street++ = 0;
  const struct { const char *token; Symbol symbol; } tokens[] = {
    {"straight", Symbol::Straight}, {"turn-left", Symbol::Left}, {"turn-right", Symbol::Right},
    {"slight-left", Symbol::SlightLeft}, {"slight-right", Symbol::SlightRight},
    {"sharp-left", Symbol::SharpLeft}, {"sharp-right", Symbol::SharpRight},
    {"merge", Symbol::Merge}, {"uturn", Symbol::UTurn}, {"roundabout", Symbol::Roundabout}
  };
  for (auto &entry : tokens)
    if (!strcmp(entry.token, buffer)) v.symbol = entry.symbol;

  v.distance = parseDistance(distance);
  strcpy(v.street, street);
  if (v.symbol != Symbol::Text || *street || v.distance.valid()) {
    v.status = Status::Guiding;
    v.minute = -1;
  }
  return v;
}

namespace {
constexpr uint16_t white = 0xffff, gray = edge::rgb(188, 199, 207);
struct Glyph { uint16_t offset; int8_t x, y; uint8_t w, h, advance; };
struct Font {
  const Glyph *glyphs;
  const uint8_t *mask;
  int first, last;
  const Glyph &get(int c) const { return glyphs[c >= first && c <= last ? c - first : 0]; }
};
#include "nav_font.h"

int width(const Font &font, const char *s, int length = 193) {
  int w = 0;
  while (length-- > 0 && *s) w += font.get(*s++).advance;
  return w;
}
void text(uint16_t *p, const Font &font, const char *s, int x, int baseline, uint16_t color) {
  for (; *s; ++s) {
    const auto &g = font.get(*s);
    const auto *mask = font.mask + g.offset;
    int k = 0;
    for (int j = 0; j < g.h; ++j) {
      for (int i = 0; i < g.w; ++i, ++k) {
        const int a = (k & 1) ? mask[k / 2] & 15 : mask[k / 2] >> 4;
        const int px = x + g.x + i, py = baseline + g.y + j;
        if (!a || unsigned(px) >= side || unsigned(py) >= side) continue;
        p[py * side + px] = uint16_t((((color >> 11) * a / 15) << 11) |
            ((((color >> 5) & 63) * a / 15) << 5) | ((color & 31) * a / 15));
      }
    }
    x += g.advance;
  }
}
void center(uint16_t *p, const Font &font, const char *s, int y, uint16_t color = white) {
  text(p, font, s, (side - width(font, s)) / 2, y, color);
}

struct Layout {
  const Font *font;
  int lines, first, spacing;
};
constexpr Layout layouts[] = {
  {&large, 1, 106, 0}, {&large, 2, 84, 43}, {&medium, 3, 66, 34},
  {&small, 4, 53, 28}
};
// Reserve the whole line box inside a smaller circle than the perimeter.
int capacity(const Layout &layout, int row) {
  const int ascent = layout.font == &large ? 32 : layout.font == &medium ? 26 : 21;
  const int dy = side / 2 - (layout.first + row * layout.spacing - ascent);
  return 2 * int(sqrtf(float(215 * 215 - dy * dy))) - 6;
}

struct Rows { char line[4][193]{}; };
bool wrap(const char *s, const Layout &layout, Rows &rows, bool lastResort) {
  const auto &font = *layout.font;
  for (int row = 0; row < layout.lines; ++row) {
    while (*s == ' ') ++s;
    if (!*s) return true;
    int limit = capacity(layout, row), used = 0, end = 0, space = -1;
    while (s[end] && used + font.get(s[end]).advance <= limit) {
      if (s[end] == ' ') space = end;
      used += font.get(s[end++]).advance;
    }
    char *out = rows.line[row];
    if (s[end] && lastResort && row == layout.lines - 1) {
      // Keep the end and indicate an actual omission, even for an
      // unbroken token. Never present the two fragments as a single name.
      strcpy(out, "... ");
      limit -= width(font, out);
      const char *tail = s + strlen(s);
      while (tail > s && font.get(tail[-1]).advance <= limit)
        limit -= font.get(*--tail).advance;
      const char *word = strchr(tail, ' ');
      if (tail > s && tail[-1] != ' ' && word && width(font, word + 1) > 120) tail = word + 1;
      strcat(out, tail);
      return true;
    }
    if (s[end] && s[end] != ' ') {
      if (space > 0) end = space;
      else if (!lastResort) return false;
    }
    memcpy(out, s, end);
    out[end] = 0;
    s += end;
  }
  return !*s;
}
void instruction(uint16_t *p, const char *s) {
  for (const Layout &layout : layouts) {
    Rows rows;
    if (!wrap(s, layout, rows, layout.lines == 4)) continue;
    for (int i = 0; i < layout.lines; ++i)
      center(p, *layout.font, rows.line[i], layout.first + i * layout.spacing);
    return;
  }
}

// Rounded strokes and solid arrowheads, mirrored around the display center.
// Each primitive touches only its bounding box.
struct Path {
  uint16_t *p;
  bool left;
  void pixel(int x, int y, float coverage) {
    if (coverage <= 0 || unsigned(x) >= side || unsigned(y) >= side) return;
    uint16_t &dest = p[y * side + (left ? side - 1 - x : x)];
    const int c = coverage >= 1 ? 255 : int(255 * coverage);
    dest = std::max(dest, edge::rgb(c, c, c));
  }
  void stroke(float x, float y, float x2, float y2, float radius = 16) {
    float dx = x2 - x, dy = y2 - y, inv = 1 / (dx * dx + dy * dy);
    int xmax = int(fmaxf(x, x2) + radius + 1), ymax = int(fmaxf(y, y2) + radius + 1);
    for (int j = int(fminf(y, y2) - radius - 1); j <= ymax; ++j)
      for (int i = int(fminf(x, x2) - radius - 1); i <= xmax; ++i) {
        float t = std::clamp(((i - x) * dx + (j - y) * dy) * inv, 0.f, 1.f);
        float u = i - x - dx * t, v = j - y - dy * t;
        pixel(i, j, radius + .5f - sqrtf(u * u + v * v));
      }
  }
  void curve(float x, float y, float radius, int from, int to, float pen = 16) {
    float a = from * .017453293f;
    float u = x + radius * cosf(a), v = y + radius * sinf(a);
    for (int i = from + 15; i <= to; i += 15) {
      a = i * .017453293f;
      float nx = x + radius * cosf(a), ny = y + radius * sinf(a);
      stroke(u, v, nx, ny, pen);
      u = nx; v = ny;
    }
  }
  void head(int x, int y, float dx, float dy, int length = 68) {
    for (int j = y - length - 18; j <= y + length + 18; ++j)
      for (int i = x - length - 18; i <= x + length + 18; ++i) {
        float back = (x - i) * dx + (y - j) * dy;
        if (back < 0 || back > length) continue;
        float across = fabsf((x - i) * dy - (y - j) * dx);
        pixel(i, j, back * .79f - across + .5f);
      }
  }
};

void maneuver(uint16_t *pixels, Symbol m) {
  Path a{pixels, m == Symbol::Left || m == Symbol::SlightLeft || m == Symbol::SharpLeft};
  constexpr float diagonal = .70710678f;
  switch (m) {
    case Symbol::Straight:
      a.stroke(232.5f, 300, 232.5f, 220);
      a.head(233, 155, 0, -1);
      break;
    case Symbol::Left: case Symbol::Right:
      a.stroke(167, 298, 167, 252);
      a.curve(211, 252, 44, 180, 270);
      a.stroke(211, 208, 248, 208);
      a.head(317, 208, 1, 0, 69);
      break;
    case Symbol::SlightLeft: case Symbol::SlightRight:
      a.stroke(185, 300, 185, 268);
      a.curve(236, 268, 51, 180, 225);
      a.stroke(200, 232, 242, 190);
      a.head(277, 155, diagonal, -diagonal, 65);
      break;
    case Symbol::SharpLeft: case Symbol::SharpRight:
      a.stroke(164, 301, 164, 219);
      a.curve(205, 219, 41, 180, 315);
      a.stroke(234, 190, 263, 219);
      a.head(313, 269, diagonal, diagonal, 73);
      break;
    case Symbol::UTurn:
      // Neither the legacy token nor the absence of art implies a return side.
      center(pixels, large, "U-turn", 248);
      break;
    case Symbol::Merge:
      a.stroke(179, 299, 233, 238, 14);
      a.stroke(287, 299, 233, 238, 14);
      a.stroke(233, 238, 233, 208, 14);
      a.head(233, 155, 0, -1, 60);
      break;
    case Symbol::Roundabout:
      // No direction of circulation or exit field. Neutral loop and caption.
      a.curve(232.5f, 216, 48, 0, 360, 12);
      center(pixels, medium, "Roundabout", 315);
      break;
    case Symbol::Text:
      center(pixels, medium, "Direction unavailable", 248, gray);
      break;
  }
}

// Crop transparent margins and scale proportionally onto the black RGB565
// surface. Bilinear opacity preserves dim branches and anti-aliased edges.
bool artwork(uint16_t *pixels, const uint8_t *alpha) {
  int x0 = artworkSide, y0 = artworkSide, x1 = -1, y1 = -1;
  for (int y = 0; y < artworkSide; ++y)
    for (int x = 0; x < artworkSide; ++x)
      if (alpha[y * artworkSide + x]) {
        x0 = std::min(x0, x);
        y0 = std::min(y0, y);
        x1 = std::max(x1, x);
        y1 = std::max(y1, y);
      }
  if (x0 >= x1 || y0 >= y1) return false;
  constexpr int size = 166;
  static_assert(size >= artworkSide && artworkSide <= 256);
  const int w = x1 - x0 + 1, h = y1 - y0 + 1, span = std::max(w, h);
  const int cols = (w * size + span / 2) / span;
  const int rows = (h * size + span / 2) / span;
  // Q8 source coordinates. Size exceeds artworkSide, so both axes
  // have at least two samples. Endpoints map exactly to source pixels.
  uint16_t column[size];
  for (int x = 0; x < cols; ++x)
    column[x] = uint16_t(x0 * 256 + x * (w - 1) * 256 / (cols - 1));
  for (int y = 0; y < rows; ++y) {
    const int sy = y0 * 256 + y * (h - 1) * 256 / (rows - 1), fy = sy & 255;
    const auto top = alpha + (sy >> 8) * artworkSide;
    const auto bottom = top + (y == rows - 1 ? 0 : artworkSide);
    auto dst = pixels + ((side - rows) / 2 + y) * side + (side - cols) / 2;
    for (int x = 0; x < cols; ++x) {
      const int sx = column[x], fx = sx & 255;
      const int left = sx >> 8, right = std::min(left + 1, x1);
      const int a = top[left] * (256 - fx) + top[right] * fx;
      const int b = bottom[left] * (256 - fx) + bottom[right] * fx;
      const int c = (a * (256 - fy) + b * fy + 32768) >> 16;
      dst[x] = edge::rgb(c, c, c);
    }
  }
  return true;
}
} // namespace

bool render(uint16_t *p, const View &v, const uint8_t *alpha) {
  if (!p) return false;
  memset(p, 0, frameBytes);
  if (v.status != Status::Guiding) {
    if (v.status == Status::Offline) edge::paint(p, side, 0, edge::mutedRed);
    if (v.status == Status::Reconnected) edge::paint(p, side, 0, edge::amber);
    char clock[8] = "--:--";
    if (v.minute >= 0 && v.minute < 1440)
      snprintf(clock, sizeof(clock), "%02d:%02d", v.minute / 60, v.minute % 60);
    center(p, digits, clock, 230);
    center(p, medium, v.status == Status::Offline ? "Phone disconnected" :
           v.status == Status::Reconnected ? "Waiting for fresh guidance" : "Waiting for guidance", 285, gray);
    return true;
  }
  const auto &d = v.distance;
  edge::paint(p, side, d.fraction);
  instruction(p, v.street);
  if (!alpha || !artwork(p, alpha)) maneuver(p, v.symbol);
  if (d.valid()) {
    const Font &font = width(digits, d.number) <= 213 ? digits : large;
    const int numberWidth = width(font, d.number);
    const int x = (side - numberWidth - 11 - width(medium, d.unit)) / 2;
    text(p, font, d.number, x, 395, white);
    text(p, medium, d.unit, x + numberWidth + 11, 395, gray);
  }
  return true;
}
} // namespace nav
#endif
