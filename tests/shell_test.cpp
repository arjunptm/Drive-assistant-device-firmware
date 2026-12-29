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
  m.sample(0,1,220,375,true);
  m.sample(50,1,220,120,true);
  assert(m.position==255);
  m.sample(100,1,220,330,true);
  assert(m.position==45);
  assert(m.sample(110,0,0,0,true)==-1);
  m.sample(400,0,0,0,true);
  assert(!m.moving() && m.position==0);
  // An irregular cadence and timestamp wrap must not change the destination.
  m.sample(0xffffff00u,1,234,340,true);
  m.sample(0xffffff90u,1,234,140,true);
  m.sample(0xffffffa0u,0,0,0,true);
  m.sample(100,0,0,0,true);
  assert(!m.moving() && m.position==travel);
  for (int i=0;i<count;++i) {
    assert(m.sample(110,1,column(i),row(i,m.position)+56,true)==-1);
    assert(m.pressed==i);
    assert(m.sample(130,0,0,0,true)==i);
    m.reset(Drawer);
    m.sample(150,1,column(i)+63,row(i,m.position),true);
    assert(m.sample(160,0,0,0,true)==i);
    m.reset(Drawer);
  }
  assert(hit(233,148,travel)<0 && hit(60,70,travel)<0);
  // Cross the cell boundary within tap slop. Re-entering cannot revive it.
  m.sample(180,1,227,148,true);
  m.sample(190,1,237,148,true);
  m.sample(195,1,227,148,true);
  assert(m.sample(200,0,0,0,true)<0);
  m.sample(210,1,145,160,true);
  m.sample(230,1,321,160,true);
  assert(m.sample(240,0,0,0,true)<0 && !m.tap);
  // Failed read cancels until release. Never treat a lost sample as a tap.
  m.sample(250,1,145,160,true);
  m.sample(260,-1,0,0,true);
  m.sample(270,1,145,160,true);
  assert(m.sample(280,0,0,0,true)<0);
  m.sample(300,1,145,160,true);
  m.sample(320,1,145,350,true);
  m.sample(700,0,0,0,true);
  m.sample(910,0,0,0,true);
  assert(m.position==travel && !m.moving());
  // Interrupt a closing animation, then reverse without opening a tile.
  m.sample(1000,1,145,100,true);
  m.sample(1100,1,145,410,true);
  assert(m.sample(1110,0,0,0,true)<0);
  m.sample(1150,1,145,435,true);
  assert(m.position>0 && m.position<156 && m.pressed<0);
  m.sample(1220,1,145,85,true);
  assert(m.sample(1250,0,0,0,true)<0);
  m.sample(1450,0,0,0,true);
  assert(m.position==travel && !m.moving());
}

static void overflow() {
  // Virtual row count only. Do not register fake destinations.
  Motion m;
  m.reset(Drawer);
  assert(limit(4)==travel && limit(5)==travel+pitch && limit(7)==travel+2*pitch);
  m.sample(0,1,144,314,true,6);
  m.sample(70,1,144,155,true,6);
  assert(m.pressed<0 && hit(144,155,m.position,6)==2);
  assert(m.sample(100,0,0,0,true,6)<0);
  m.sample(300,0,0,0,true,6);
  assert(m.position==travel+pitch && hit(144,314,m.position,6)==4);
  m.sample(400,1,144,100,true,6);
  m.sample(510,1,144,410,true,6);
  assert(m.sample(520,0,0,0,true,6)<0);
  assert(m.position==travel);
  m.sample(550,1,144,100,true,6);
  m.sample(620,1,144,340,true,6);
  assert(m.sample(660,0,0,0,true,6)<0);
  m.sample(900,0,0,0,true,6);
  assert(m.position==0 && !m.moving());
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
    render(pixels,{23*60+58,100,"Thursday, Sep 24",true},m,ring);
    for (int i=0;i<466*466;++i) {
      float x=i%466-232.5f,y=i/466-232.5f;
      if (x*x+y*y>=220*220) assert(pixels[i]==reference[i]);
    }
  }
  render(pixels,{},m,{});
  assert(pixels[233]==0);
  m.reset(Home);
  render(pixels,{},m,{});
  render(reference,{-2,101},m,{});
  assert(!memcmp(pixels,reference,sizeof pixels));
}
int main() {
  drawer();
  overflow();
  visuals();
  puts("PASS gestures, overflow, power bounds and 234 stationary perimeter positions");
}
