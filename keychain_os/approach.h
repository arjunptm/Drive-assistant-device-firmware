#pragma once
#include "navigation.h"

namespace nav {
// Android checks ownership and unabridged instructions. Independently require
// a previously rendered, nearby named turn on this exact K4 connection.
class Approach {
  uint32_t epoch = 0, revision = 0, asset = 0, since = 0;
  Symbol symbol = Symbol::Text;
  char street[193]{};
  float position = 0;
  bool holding = false;

 public:
  static constexpr uint32_t recentMs = 5000, holdMs = 3000, fadeMs = 2000;

  // Call with a fresh present() result. Missing digits always stay missing.
  void update(View &v, uint32_t link, uint32_t rev, uint32_t image, uint32_t now) {
    if (v.status != Status::Guiding || !rev || !image || !*v.street ||
        (v.symbol != Symbol::Left && v.symbol != Symbol::Right)) {
      reset();
      return;
    }
    const bool same = epoch == link && asset == image && symbol == v.symbol &&
                      !strcmp(street, v.street);
    if (v.distance.valid()) {
      if (v.distance.fraction < .8f || v.distance.fraction >= 1.f) {
        reset();
        return;
      }
      if (same && revision == rev && !holding) return;
      epoch = link;
      revision = rev;
      asset = image;
      symbol = v.symbol;
      memset(street, 0, sizeof(street));
      strcpy(street, v.street);
      position = v.distance.fraction;
      since = now;
      holding = false;
      return;
    }
    // A skipped revision could hide a replacement or invalidation. Fail closed.
    if (!v.continuation || !same || !(rev == revision + 1 || (holding && rev == revision))) {
      reset();
      return;
    }
    revision = rev;
    if (!holding) {
      if (now - since > recentMs) { reset(); return; }
      since = now;
      holding = true;
    }
    const uint32_t age = now - since;
    if (age >= holdMs + fadeMs) { reset(); return; }
    v.distance.fraction = position;
    // At most 40 visual changes, independent of duplicate posts and frame rate.
    if (age > holdMs)
      v.opacity = uint8_t(255 - ((age - holdMs) / 50) * 255 / (fadeMs / 50));
  }

  void reset() {
    if (asset) *this = Approach{};
  }
};
} // namespace nav
