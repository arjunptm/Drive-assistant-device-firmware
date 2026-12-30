// Desktop-only synthetic tests. Build with shell.cpp and navigation.cpp, assertions enabled.
#include "../keychain_os/shell.h"
#include "../keychain_os/perimeter.h"
#include <cassert>
#include <cstdio>
#include <cmath>

using namespace shell;
static uint16_t pixels[466*466], reference[466*466];

static void drawer() {
  Motion m;
  const auto app=Route::App;
  m.sample(0,1,220,410,app);
  m.sample(50,1,220,155,app);
  assert(m.position==255);
  m.sample(100,1,220,365,app);
  assert(m.position==45);
  m.sample(110,0,0,0,app);
  m.sample(130,1,220,400,app); // interrupted animation consumes contact
  m.sample(400,0,0,0,app);
  assert(!m.moving() && m.position==0 && !m.tap);
  m.sample(0xffffff00u,1,234,408,app);
  m.sample(0xffffff90u,1,234,140,app);
  m.sample(0xffffffa0u,0,0,0,app);
  m.sample(100,0,0,0,app);
  assert(m.position==travel);
  for (int i=0;i<count;++i) {
    m.sample(110,1,column(i),row(i)+56,app);
    assert(m.pressed==i);
    assert(m.sample(130,0,0,0,app)==i);
    m.sample(150,1,column(i)+63,row(i),app);
    assert(m.sample(160,0,0,0,app)==i);
  }
  assert(hit(233,148,0)<0 && hit(60,70,0)<0);
  m.sample(180,1,227,148,app);
  m.sample(190,1,237,148,app);
  m.sample(195,1,227,148,app);
  assert(m.sample(200,0,0,0,app)<0);
  m.sample(210,1,145,160,app);
  m.sample(230,1,321,160,app);
  assert(m.sample(240,0,0,0,app)<0 && !m.tap && !m.scroll);
  m.sample(250,1,145,160,app);
  m.sample(260,-1,0,0,app);
  m.sample(270,1,145,160,app);
  assert(m.sample(280,0,0,0,app)<0);
  m.sample(300,1,145,160,app);
  m.sample(320,1,145,350,app);
  m.sample(700,0,0,0,app);
  m.sample(910,0,0,0,app);
  assert(m.position==travel && !m.moving());
}

static void overflow() {
  Motion m;
  const auto app=Route::App;
  m.show(travel,0);
  assert(limit(4)==0 && limit(5)==178 && limit(8)==356);
  m.sample(200,1,350,148,app,8);
  m.sample(250,1,210,148,app,8);
  assert(m.scroll==140 && hit(360,148,m.scroll,8)==4);
  m.sample(260,0,0,0,app,8);
  m.sample(300,1,150,148,app,8);
  assert(m.scroll>140 && m.scroll<285);
  assert(m.sample(310,0,0,0,app,8)<0 && !m.tap);
  m.sample(400,1,400,210,app,8);
  m.sample(460,1,60,210,app,8);
  m.sample(480,0,0,0,app,8);
  assert(m.scroll==356 && hit(322,314,m.scroll,8)==7);
  m.sample(500,1,33,220,app,8);
  m.sample(560,1,430,220,app,8);
  m.sample(600,0,0,0,app,8);
  assert(m.scroll==0);
}

static void arbitration() {
  Motion m;
  for (int i=0;i<6;i++) {
    auto route=Route::Categories;
    m.sample(0,1,300,42,route);
    m.sample(20,1,269,64,route);
    m.sample(40,1,105,270,route);
    m.sample(50,0,0,0,route);
    assert(!m.tap && !m.position && m.category==(i<4 ? i+1 : 4));
    m.sample(260,0,0,0,route);
    assert(!m.offset);
  }
  for (auto route : {Route::Modal,Route::App}) {
    m.sample(300,1,233,58,route);
    m.sample(355,1,236,290,route);
    m.sample(390,0,0,0,route);
    m.sample(580,0,0,0,route);
    assert(!m.tap && m.position==(route==Route::Modal ? 0 : -travel));
  }
}
static void visuals() {
  assert(estimate(-1)==-1 && estimate(4501)==-1);
  assert(estimate(3300)==0 && estimate(3975)==75 && estimate(4200)==100);
  auto ring=mirror(nav::present(true,"turn-left|250 ft|Test Lane",false,0));
  assert(ring.fill==.75f);
  assert(mirror(nav::present(false,"turn-left|250 ft|Test Lane",false,0)).fill<0);
  assert(mirror(nav::present(true,"turn-left||Test Lane",false,0)).fill<0);
  assert(mirror(nav::present(true,"",true,0)).fill<0);
  edge::paint(reference,466,ring.fill);
  Motion m;
  for (int pos=0;pos<=travel;pos+=2) {
    m.position=pos;
    render(pixels,Home,{23*60+58,100,"Thursday, Sep 24",true},m,ring,{});
    for (int i=0;i<466*466;++i) {
      float x=i%466-232.5f,y=i/466-232.5f;
      if (x*x+y*y>=220*220) assert(pixels[i]==reference[i]);
    }
  }
  render(pixels,Home,{},m,{},{});
  assert(pixels[233]==0);
  m=Motion{};
  render(pixels,Home,{},m,{},{});
  render(reference,Home,{-2,101},m,{},{});
  assert(!memcmp(pixels,reference,sizeof pixels));
}
int main() {
  // Repeating an entry tap must never start enrollment or confirm Forget.
  int entries=0;
  for (int y=0;y<nav::side;y++) for (int x=0;x<nav::side;x++) {
    if (!phoneEntry.contains(x,y)) continue;
    ++entries;
    assert(!phoneConfirm.contains(x,y));
  }
  assert(entries==259*81 && phoneConfirm.contains(233,374));
  arbitration();
  drawer();
  overflow();
  visuals();
  puts("PASS gestures, overflow, power bounds and 234 stationary perimeter positions");
}
