// Synthetic only. Build with shell.cpp and navigation.cpp, assertions enabled.
#include "../keychain_os/media_state.h"
#include "../keychain_os/shell.h"
#include "../keychain_os/buttons.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace media;

static void contacts(Layout l) {
  int cy=controlY(l);
  for (int i=0;i<3;++i) {
    int cx=controlX(i);
    for (int dy:{-53,0,53}) {
      assert(tap(l,cx,cy+dy,cx+2,cy+dy,7)=="VPN"[i]);
      assert(!tap(l,cx,cy+dy,cx,cy+dy,7u^(1u<<i)));
    }
  }
  assert(hit(l,175,cy)==1 && hit(l,174,cy)==-1);
  assert(hit(l,291,cy)==1 && hit(l,292,cy)==-1);
  assert(!tap(l,233,cy+64,233,cy+65,7));
  assert(!tap(l,233,cy+65,233,cy+64,7));
  assert(!tap(l,170,315,170,316,7));
  assert(tap(l,170,316,170,316,7)=='S');
  assert(tap(l,233,370,233,374,0)=='S');
  assert(hit(l,233,390)==-1);

  shell::Motion m;
  auto sample=[&](uint32_t tick,int contact,int x=0,int y=0) {
    m.sample(tick,contact,x,y,shell::Route::App);
    return m.tap && !m.position ? tap(l,m.startX,m.startY,m.x,m.y,7) : char(0);
  };
  assert(!sample(0,1,233,cy+53));
  assert(sample(20,0)=='P');
  assert(!sample(40,0));
  assert(!sample(80,1,233,cy+53));
  assert(!sample(100,-1)); // concurrent physical key / invalid touch
  assert(!sample(120,1,233,cy+53));
  assert(!sample(130,0));
  assert(!sample(160,1,233,cy));
  assert(!sample(420,0)); // interrupted
  assert(!sample(450,1,233,cy));
  assert(!sample(460,1,246,cy));
  assert(!sample(480,1,233,cy));
  assert(!sample(500,0));
  assert(!sample(550,1,233,390));
  assert(!sample(600,1,233,190));
  assert(!sample(650,0));
  assert(!sample(950,0) && m.position==shell::travel);
  m={};
  assert(!sample(1000,1,233,76));
  assert(!sample(1020,1,233,cy));
  assert(!sample(1050,0));
  assert(!sample(1400,0) && m.position==-shell::travel);
}

static void timing() {
  Clock c;
  const uint32_t start=0xffffff00u;
  Item a{1,1,1}, b{1,1,2}, d{1,2,1};
  Snapshot s{a,1,0,5662000,1500,60000,Motion::Playing,false};
  assert(!c.accept(s,start));
  c.reset(1);
  c.select(a);
  assert(c.accept(s,start));
  assert(c.read(start).valid && !c.read(start).step());
  assert(!c.read(start+100).step()); // long video, no pixel change
  c.select(a); // metadata refinements preserve anchor
  assert(c.read(start+1000).positionMs==1500);
  assert(!c.accept(s,start+1000));
  assert(!c.read(start+60000).valid);
  assert(c.accept({a,2,120000,240000,0,60000,Motion::Paused},0));
  assert(c.read(45000).step()==2048);
  assert(c.accept({a,3,60000,240000,1000,60000,Motion::Buffering},45000));
  assert(c.read(50000).fraction()==0.25f);
  assert(c.accept({a,4,60000,63000,2000,60000,Motion::Playing},50000));
  assert(c.read(51000).positionMs==62000);
  assert(c.read(52000).positionMs==63000 && c.read(52000).step()==4096);
  assert(c.accept({a,5,0,0,1000,60000,Motion::Playing},52000));
  assert(c.read(52000).step()==-1);
  assert(c.accept({a,6,300,500,1000,60000,Motion::Playing,true},53000));
  assert(!c.read(53000).valid);
  assert(c.accept({a,7,900,500,1000,60000,Motion::Playing},54000));
  assert(!c.read(54000).valid);
  assert(c.accept({a,8,0,500,0,60000,Motion::Playing},55000));
  assert(!c.read(55000).valid);
  assert(c.accept({a,9,0,500,1000,60000,Motion::Playing},55000));
  c.select(b);
  assert(!c.read(55000).valid && !c.accept(s,55000));
  s.key=b;
  assert(c.accept(s,56000));
  c.select(d);
  assert(!c.read(56000).valid && !c.accept(s,56000));
  c.reset(0);
  c.select(b);
  assert(!c.accept(s,57000));
  c.reset(2);
  c.select({2,1,2});
  assert(!c.accept(s,58000));
  s.key.epoch=2;
  assert(c.accept(s,58000) && c.read(58000).valid);
}

static void feedback() {
  Item a{1,1,1}, b{1,1,2};
  FeedbackGate g;
  keys::Recognizer keys;
  keys.sample(0,false,false);
  g.down(a);
  keys.sample(10,true,false);
  keys.sample(40,true,false);
  keys.sample(80,false,false);
  keys.sample(110,false,false);
  assert(keys.sample(390,false,false)==keys::Event::SingleA);
  assert(!g.single(b,true,390)); // track changed in the double-press window
  assert(!g.single(a,true,391));
  g.down(a);
  assert(!g.single(a,false,400));
  assert(g.visible(a,401)==Feedback::Unavailable);
  g.down(a);
  auto r=g.single(a,true,500);
  assert(r && g.visible(a,501)==Feedback::Pending);
  assert(!g.resolve(b,r,Feedback::Liked,600));
  assert(g.visible(b,610)==Feedback::None);
  g.cancel();
  g.down(b);
  auto next=g.single(b,true,700);
  assert(!g.resolve(b,r,Feedback::Liked,720));
  assert(g.resolve(b,next,Feedback::Unliked,800));
  assert(g.visible(b,1999)==Feedback::Unliked && g.visible(b,2000)==Feedback::None);
  g.down(b);
  auto last=g.single(b,true,2100);
  assert(g.visible(b,5100)==Feedback::Failed);
  assert(!g.resolve(b,last,Feedback::Liked,5101));
  assert(g.visible(b,6300)==Feedback::None);
}

static void targeting() {
  PressTarget gate;
  assert(!gate.finish(1));
  gate.begin(0);
  assert(!gate.finish(0));
  gate.begin(11);
  assert(!gate.finish(12)); // owner changed under the contact
  assert(!gate.finish(11)); // release is consumed even on rejection
  gate.begin(13);
  assert(gate.finish(13) && !gate.finish(13));
  keys::Recognizer buttons;
  buttons.sample(0,false,false);
  gate.begin(14);
  buttons.sample(10,false,true);
  buttons.sample(45,false,true);
  buttons.sample(80,false,false);
  buttons.sample(115,false,false);
  assert(buttons.sample(395,false,false)==keys::Event::Next);
  assert(!gate.finish(15)); // pending Next cannot affect a replacement
  TimePixels none, a({true,0,5662000}), b({true,999,5662000}), c({true,1000,5662000});
  assert(a.digitsChanged(none) && !b.changed(a) && c.digitsChanged(b));
  assert(c.changed(b) && !c.changed(c) && none.changed(c));
}

int main() {
  for (auto l:{Layout::A,Layout::B,Layout::C}) contacts(l);
  timing();
  feedback();
  targeting();
  puts("PASS Media targets, shell arbitration, timing, ownership and delayed A feedback");
}
