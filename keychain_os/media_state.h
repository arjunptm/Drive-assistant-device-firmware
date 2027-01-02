#pragma once
#include <stdint.h>

namespace media {
enum class Layout { A, B, C };
constexpr int controlY(Layout l) { return l==Layout::B ? 238 : 292; }
constexpr int controlX(int i) { return 114+119*i; }

// Keep the full 108 px disc inside the middle target. Separate the three
// regions with gutters, leaving a continuous lower strip before the drawer.
inline int hit(Layout l,int x,int y) {
  for (int i=0;i<3;++i) {
    int dx=x-controlX(i), dy=y-controlY(l);
    int rx=i==1 ? 58 : 51, ry=i==1 ? 64 : 54;
    if (dx>=-rx && dx<=rx && dy>=-ry && dy<=ry) return i;
  }
  return -1;
}

// Only after shell::Motion has recognized an app tap and excluded overlays.
inline char tap(Layout l,int sx,int sy,int x,int y,unsigned enabledMask) {
  int first=hit(l,sx,sy), last=hit(l,x,y);
  if (first!=last) return 0;
  if (first>=0) return (enabledMask & (1u<<first)) ? "VPN"[first] : 0;
  return sy>315 && y>315 ? 'S' : 0;
}

// Opaque, nonzero generations from the selection owner. A new occurrence
// of a previous song must have a new item generation, even with identical IDs.
struct Item {
  uint32_t epoch=0, session=0, item=0;
  bool valid() const { return epoch && session && item; }
  bool operator==(Item b) const {
    return epoch==b.epoch && session==b.session && item==b.item;
  }
};

enum class Motion { Unknown, Playing, Paused, Buffering };
struct Snapshot {
  Item key;
  uint32_t revision=0, positionMs=0, durationMs=0, speedMilli=0, validForMs=0;
  Motion state=Motion::Unknown;
  bool live=false;
};
struct Progress {
  bool valid=false;
  uint32_t positionMs=0, durationMs=0;
  float fraction() const { return valid ? float(positionMs)/durationMs : 0; }
  // About one third of a perimeter pixel. Numerical timing also needs a
  // comparison of whole seconds. Do neither comparison on a hidden surface.
  int step() const {
    return valid ? int(uint64_t(positionMs)*4096/durationMs) : -1;
  }
};

// Changes to a selected item, its playback phase, action mask or connection
// invalidate pending input. Position corrections and tiles do not.
struct PressTarget {
  uint32_t version=0;
  void begin(uint32_t current) { version=current; }
  bool finish(uint32_t current) {
    bool matched=version && version==current;
    version=0;
    return matched;
  }
};

struct TimePixels {
  int step=-1;
  uint32_t elapsed=0, total=0;
  explicit TimePixels(Progress p={}) :
      step(p.step()),elapsed(p.positionMs/1000),total(p.durationMs/1000) {}
  bool digitsChanged(TimePixels prior) const {
    return (step<0)!=(prior.step<0) || total!=prior.total || elapsed!=prior.elapsed;
  }
  bool changed(TimePixels prior) const { return step!=prior.step || digitsChanged(prior); }
};

// No cross-device timestamp arithmetic. The sender projects position at
// dispatch and provides a remaining timing budget. Receipt starts local time.
// Expiration affects only timing, never the connection, metadata or controls.
class Clock {
  uint32_t epoch=0, anchor=0;
  Item selected;
  Snapshot sample;
 public:
  void reset(uint32_t link) {
    epoch=link;
    selected={};
    sample={};
  }
  // Call only from an accepted selection change, never from a timing callback.
  void select(Item key) {
    if (key.epoch!=epoch || selected==key) return;
    selected=key;
    sample={};
  }
  bool accept(const Snapshot &s,uint32_t now) {
    if (!selected.valid() || !(s.key==selected) || s.revision<=sample.revision)
      return false;
    // Consume even a newer unavailable snapshot to retire stale progress.
    sample=s;
    anchor=now;
    return true;
  }
  Progress read(uint32_t now) const {
    uint32_t age=now-anchor;
    if (age>=sample.validForMs || sample.validForMs>3600000u || sample.live ||
        !sample.durationMs || sample.positionMs>sample.durationMs) return {};
    uint64_t pos=sample.positionMs;
    if (sample.state==Motion::Playing) {
      if (!sample.speedMilli || sample.speedMilli>16000u) return {};
      pos+=uint64_t(age)*sample.speedMilli/1000;
    } else if (sample.state!=Motion::Paused && sample.state!=Motion::Buffering) {
      return {};
    }
    return {true,pos>sample.durationMs ? sample.durationMs : uint32_t(pos),sample.durationMs};
  }
};

enum class Feedback { None, Pending, Liked, Unliked, Unavailable, Failed };

// E2C boundary only. Capture the item on the initial A down edge, before
// double-click recognition. Cancel on chords, screen loss or item change.
// No command dispatch or inference of account state lives in this class.
class FeedbackGate {
  Item pressed, subject;
  uint32_t serial=0, since=0;
  Feedback state=Feedback::None;
 public:
  void cancel() { pressed={}; subject={}; state=Feedback::None; }
  void down(Item key) { pressed=key; }
  uint32_t single(Item current,bool verifiedCapability,uint32_t now) {
    Item key=pressed;
    pressed={};
    if (!key.valid() || !(key==current) || visible(current,now)==Feedback::Pending)
      return 0;
    subject=current;
    since=now;
    state=verifiedCapability ? Feedback::Pending : Feedback::Unavailable;
    if (!verifiedCapability) return 0;
    if (++serial==0) ++serial;
    return serial;
  }
  // Only fresh provider confirmation may supply Liked or Unliked.
  bool resolve(Item current,uint32_t request,Feedback result,uint32_t now) {
    if (!request || request!=serial || visible(current,now)!=Feedback::Pending ||
        (result!=Feedback::Liked && result!=Feedback::Unliked && result!=Feedback::Failed))
      return false;
    since=now;
    state=result;
    return true;
  }
  Feedback visible(Item current,uint32_t now) const {
    if (!(current==subject)) return Feedback::None;
    uint32_t age=now-since;
    if (state==Feedback::Pending && age>=3000)
      return age<4200 ? Feedback::Failed : Feedback::None;
    return state==Feedback::Pending || age<1200 ? state : Feedback::None;
  }
};
} // namespace media
