#pragma once
#include <stdint.h>

namespace keys {
enum class Event { None, SingleA, DoubleA, Launcher, Next, Previous, Playback,
                   Favorite, Quick, Reserved };
struct Button {
  bool raw=false, down=false;
  uint32_t changed=0;
  bool sample(uint32_t now,bool value) {
    if (value!=raw) { raw=value; changed=now; }
    if (now-changed>=30) down=raw;
    return down;
  }
};

// Timestamp differences are unsigned to survive millis rollover. The first
// debounced lift ends a chord. Its trailing component can never become a key.
struct Recognizer {
  Button a,b;
  uint32_t start=0, released=0;
  int active=0, pending=0, feedback=0;
  bool armed=false, draining=false, second=false;
  bool busy() const { return active || draining || a.raw || b.raw; }

  Event sample(uint32_t now,bool yellow,bool blue) {
    feedback=0;
    int mask=int(a.sample(now,yellow)) | (int(b.sample(now,blue))<<1);
    if (!armed || draining) {
      if (!mask && !yellow && !blue) { armed=true; draining=false; }
      return Event::None;
    }
    Event event=Event::None;
    if (!active) {
      // Allow a second down edge inside the window to finish debouncing.
      const Button &key=pending==1 ? a : b;
      if (pending && ((mask && mask!=pending) ||
          (now-released>=280 && !(key.raw && key.changed-released<280)))) {
        if (mask!=3) event=pending==1 ? Event::SingleA : Event::Next;
        pending=0;
      }
      if (mask) {
        second=mask==pending;
        active=mask;
        start=mask==1 ? a.changed : mask==2 ? b.changed :
              (now-a.changed<now-b.changed ? a.changed : b.changed);
        pending=0;
      }
      return event;
    }
    if (mask==3 && active!=3) {
      active=3;
      start=now-a.changed<now-b.changed ? a.changed : b.changed;
      second=false;
      return Event::None;
    }
    uint32_t age=now-start;
    if (mask==active) {
      if (((active&1) && !yellow) || ((active&2) && !blue)) return Event::None;
      if (active==3 && age>=5000) feedback=2;
      else if (age>=2000) feedback=1;
      return Event::None;
    }
    // Measure to the observed lift, excluding release debounce.
    if (active==3 && !mask) age=(now-a.changed>now-b.changed ? a.changed : b.changed)-start;
    else age=((active&1) && !a.down ? a.changed : b.changed)-start;
    int key=active;
    active=0;
    if (key==3) {
      draining=mask!=0 || yellow || blue;
      return age>=5000 ? Event::Reserved : age>=2000 ? Event::Quick : Event::Favorite;
    }
    if (mask) { draining=true; return Event::None; } // ambiguous crossover
    if (age>=2000) return key==1 ? Event::Launcher : Event::Playback;
    if (second) return key==1 ? Event::DoubleA : Event::Previous;
    pending=key;
    released=now;
    return Event::None;
  }
};
} // namespace keys
