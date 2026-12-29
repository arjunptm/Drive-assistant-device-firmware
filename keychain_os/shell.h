#pragma once
#include "navigation.h"

enum Page { Home, Navigation, Music, Settings, Drawer };

namespace shell {
struct Tile { Page page; const char *label; };
constexpr Tile apps[] = {
  {Navigation,"Navigation"}, {Music,"Music"}, {Settings,"Settings"}, {Home,"Home"}
};
constexpr int count = sizeof(apps) / sizeof(*apps);
constexpr int pitch = 166, travel = nav::side;
constexpr int limit(int items) {
  return travel + (items > 4 ? ((items - 3) / 2) * pitch : 0);
}
constexpr int column(int i) { return 144 + (i % 2) * 178; }
constexpr int row(int i, int position) { return 148 + (i / 2) * pitch + travel - position; }
int hit(int x, int y, int position, int items = count);
int estimate(int millivolts);

struct HomeData {
  int minute = -1, battery = -1;
  // Only populate with a verified local calendar/charger source.
  const char *date = nullptr;
  bool charging = false;
};
struct Ring {
  float fill = -1;
  bool operator==(Ring other) const { return fill == other.fill; }
  void paint(uint16_t *pixels) const;
};
inline Ring mirror(const nav::View &view) {
  return {view.status == nav::Status::Guiding && view.distance.valid()
            ? view.distance.fraction : -1.0f};
}

// Position runs continuously from Home through the drawer into extra rows.
// No application state or notification content lives in the gesture recognizer.
struct Motion {
  int position = 0, pressed = -1;
  bool tap = false;
  bool moving() const { return settling || tracking; }
  void reset(Page page, bool block = false);
  // Contact -1 means a failed sample. Returns a selected cell only on release.
  int sample(uint32_t now, int contact, int x, int y, bool drawer, int items = count);
 private:
  int startX = 0, startY = 0, initial = 0, from = 0, target = 0;
  uint32_t began = 0, last = 0;
  bool tracking = false, dragging = false, blocked = false, settling = false, canTap = false;
  void settle(uint32_t now, int destination);
  void advance(uint32_t now);
};
void render(uint16_t *pixels, const HomeData &data, const Motion &motion, Ring ring);
} // namespace shell
