#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace nav {
constexpr int side = 466;
constexpr size_t frameBytes = side * side * sizeof(uint16_t);
// Two linear ranges meet at 50%. No interpolation between notifications.
constexpr float onsetFeet = 2000.0f, halfwayFeet = 500.0f;
static_assert(onsetFeet > halfwayFeet && halfwayFeet > 0);
constexpr int artworkSide = 135;
struct Distance {
  char number[10]{}, unit[3]{};
  float fraction = 0;
  bool valid() const { return *unit != 0; }
};
Distance parseDistance(const char *text);

enum class Status { Offline, Waiting, Reconnected, Guiding };
enum class Symbol { Straight, Left, Right, SlightLeft, SlightRight, SharpLeft,
                    SharpRight, Merge, UTurn, Roundabout, Text };
struct View {
  Status status = Status::Offline;
  Symbol symbol = Symbol::Text;
  char street[193]{};
  Distance distance;
  bool continuation = false;
  uint8_t opacity = 255;
  int minute = -1;
  bool operator==(const View &v) const {
    return distance.fraction == v.distance.fraction && opacity == v.opacity &&
           status == v.status && symbol == v.symbol && minute == v.minute &&
           !strcmp(street, v.street) && !strcmp(distance.number, v.distance.number) &&
           !strcmp(distance.unit, v.distance.unit);
  }
};
// Receives the bounded ASCII payload after LiveData validation.
View present(bool connected, const char *payload, bool awaitingFresh, int minute);
// Optional complete white opacity plane for this exact view, artworkSide squared.
bool render(uint16_t *pixels, const View &view, const uint8_t *alpha = nullptr);
} // namespace nav
