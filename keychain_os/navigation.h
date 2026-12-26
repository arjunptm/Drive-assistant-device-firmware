#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

namespace nav {
constexpr int side = 466;
constexpr size_t frameBytes = side * side * sizeof(uint16_t);
constexpr float proximityFeet = 1000.0f;
// No original distance or maneuver ID on this wire. The 2 mi mode crossover
// applies only when a future sender can establish both.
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
  int minute = -1;
  bool operator==(const View &v) const {
    return status == v.status && symbol == v.symbol && minute == v.minute &&
           !strcmp(street, v.street) && !strcmp(distance.number, v.distance.number) &&
           !strcmp(distance.unit, v.distance.unit);
  }
};
// Receives the bounded ASCII payload after LiveData validation.
View present(bool connected, const char *payload, bool awaitingFresh, int minute);
bool render(uint16_t *pixels, const View &view);
} // namespace nav
