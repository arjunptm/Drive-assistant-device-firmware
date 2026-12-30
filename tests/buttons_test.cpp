#include "../keychain_os/buttons.h"
#include <cassert>
#include <cstdio>
using namespace keys;
struct Trial {
  Recognizer r;
  uint32_t base;
  Trial(uint32_t t=0):base(t) { expect(0,0); }
  void expect(uint32_t at,int mask,Event wanted=Event::None) {
    assert(r.sample(base+at,mask&1,mask&2)==wanted);
  }
  void edge(uint32_t at,int mask,Event wanted=Event::None) {
    expect(at,mask);
    expect(at+30,mask,wanted);
  }
};
int main() {
  Recognizer boot;
  assert(boot.sample(0,true,true)==Event::None);
  assert(boot.sample(5100,true,true)==Event::None);
  assert(boot.sample(5200,false,false)==Event::None);
  assert(boot.sample(5250,false,false)==Event::None);
  for (int key=1;key<=2;++key) {
    Trial t;
    t.expect(1,key); t.expect(20,0);
    t.edge(60,key); t.edge(120,0);
    t.expect(429,0);
    t.expect(430,0,key==1 ? Event::SingleA : Event::Next);
    t.edge(500,key); t.edge(600,0);
    t.edge(909,key); t.edge(970,0,key==1 ? Event::DoubleA : Event::Previous);
    t.expect(1400,0);
    t.edge(1500,key); t.edge(3500,0,key==1 ? Event::Launcher : Event::Playback);
    t.expect(4000,0);
    Trial stagger;
    stagger.edge(100,key); stagger.edge(170,3);
    stagger.edge(280,3-key,Event::Favorite);
    stagger.edge(410,3); stagger.edge(6100,key);
    stagger.edge(6200,0); stagger.expect(6800,0);
    assert(!stagger.r.busy());
  }
  for (int ms=1999;ms<=5001;ms++) {
    Trial t(0xfffff800u);
    t.edge(50,3);
    if (ms>2000) { t.expect(2050,3); assert(t.r.feedback==1); }
    if (ms>5000) { t.expect(5050,3); assert(t.r.feedback==2); }
    t.edge(50+ms,0,ms<2000 ? Event::Favorite : ms<5000 ? Event::Quick : Event::Reserved);
    t.expect(5600,0);
  }
  puts("PASS debounce, single/double, boot gating, staggered suppression, rollover and hold boundaries");
}
