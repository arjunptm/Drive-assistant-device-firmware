#pragma once
#include "navigation.h"

enum Page { Home, Navigation, Music, Settings };

namespace shell {
struct Tile { Page page; const char *label; };
constexpr Tile apps[] = {
  {Navigation,"Navigation"}, {Music,"Media"}, {Settings,"Settings"}, {Home,"Home"}
};
constexpr int count = sizeof(apps) / sizeof(*apps);
constexpr int travel = nav::side, pitch = 178;
constexpr int limit(int items) { return items > 4 ? (items-3)/2*pitch : 0; }
// Preserve D1 reading order. Each additional pair fills a new column.
constexpr int column(int i) { return 144 + (i<4 ? i%2 : i/2)*pitch; }
constexpr int row(int i) { return 148 + (i<4 ? i/2 : i%2)*166; }
int hit(int x, int y, int scroll, int items = count);
int estimate(int millivolts);

struct HomeData {
  int minute = -1, battery = -1;
  // Only populate with a verified local calendar/charger source.
  const char *date = nullptr;
  bool charging = false;
};
struct Ring {
  float fill = -1;
  uint8_t opacity = 255;
  bool operator==(Ring other) const { return fill == other.fill && opacity == other.opacity; }
  void paint(uint16_t *pixels) const;
};
inline Ring mirror(const nav::View &view) {
  return {view.status == nav::Status::Guiding && (view.distance.valid() || view.distance.fraction > 0)
            ? view.distance.fraction : -1.0f, view.opacity};
}

// One signed vertical displacement. The app remains live under either surface.
enum class Route { App, Categories, Modal };
struct Motion {
  int position=0, scroll=0, category=0, offset=0, pressed=-1;
  int startX=0, startY=0, x=0, y=0;
  bool tap=false;
  bool moving() const { return tracking || animating; }
  bool touching() const { return tracking || blocked; }
  void show(int destination, uint32_t now, bool block=false);
  int sample(uint32_t now,int contact,int px,int py,Route route,int items=count);
 private:
  enum Axis { Pending, Vertical, Horizontal, Ignore } axis=Pending;
  int origin=0, initial=0, prior=0, coast=0;
  uint32_t last=0, began=0;
  bool tracking=false, blocked=false, animating=false, paging=false;
  int from=0, target=0;
  void settle(uint32_t now,int destination);
  void advance(uint32_t now);
};

enum class Dialog { None, Clock, Confirm, Pair, Guide };
struct Target {
  int y, width, height;
  bool contains(int x,int row) const {
    return x>233-width/2 && x<233+width/2 && row>y-height/2 && row<y+height/2;
  }
};
constexpr Target phoneEntry{290,260,82}, phoneConfirm{374,188,70};

struct Panel {
  Dialog dialog=Dialog::None;
  int hour=0, minute=0, level=0, feedback=0;
  bool enrolled=false, linked=false, enrolling=false, failed=false;
};
// App pixels already present for Navigation and Music. Extra tiles only in host fixtures.
void render(uint16_t *pixels,Page page,const HomeData &data,const Motion &motion,
            Ring ring,const Panel &panel,const Tile *tiles=apps,int items=count);
} // namespace shell
