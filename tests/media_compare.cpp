// C++17 with navigation.cpp, shell.cpp and media.cpp. Enable MEDIA_COMPARISON
// for A/B/C studies. Run without it for independent C parity. Assertions required.
#include "../keychain_os/media.h"
#include "../keychain_os/shell.h"
#include "../keychain_os/perimeter.h"
#include <cassert>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
using namespace media;
namespace {
constexpr int side=nav::side;
uint16_t frame[side*side], reference[side*side];
Tile cover{};
void save(const std::string &name) {
  std::ofstream out(name+".rgb565",std::ios::binary);
  out.write(reinterpret_cast<const char*>(frame),sizeof frame);
  assert(out);
}
void test() {
  assert(legacy(false,"play|a|b").enabled==0);
  for (auto bad : {"","none||","play|","play|a|b|c","idle||"})
    assert(!legacy(true,bad).enabled);
  auto v=legacy(true,"pause|Title|Channel");
  assert(v.enabled==7 && v.state==State::Paused && !strcmp(v.artist,"Channel"));
  assert(!v.time.valid && !v.tile);
  // Never leave "Telescop" on the first line or a fragment at the ellipsis.
  render(frame,legacy(true,"play|Building a Telescope from Scratch in a Tiny Workshop|Studio"));
  render(reference,legacy(true,"play|Building a Telescope from Scratch...|Studio"));
  assert(!memcmp(frame,reference,sizeof frame));
  auto unusual=legacy(true,"play|Who?! [Studio] / Episode 7|A, B, C + D & E");
  unusual.title[1]=char(0xe2);
  render(frame,unusual);
  unusual.title[1]='?';
  render(reference,unusual);
  assert(!memcmp(frame,reference,sizeof frame));
  memset(&cover,255,sizeof cover);
  v.tile=&cover;
  v.owner={1,1,1};
  v.artOwner=v.owner;
  v.expected=v.received=1;
  render(frame,v);
  assert(frame[233*side+233]);
  for (auto key : {Item{2,1,1},Item{1,2,1},Item{1,1,2}}) {
    v.artOwner=key;
    render(frame,v);
    assert(!frame[233*side+233]);
  }
  v.artOwner=v.owner;
  ++v.received;
  render(frame,v);
  assert(!frame[233*side+233]);
  v.expected=v.received;
  render(frame,v);
  shell::render(frame,Music,{},{},{},{});
  assert(frame[233]); // no black system band on an idle perimeter
  shell::render(frame,Music,{},{},{0.f},{});
  assert(frame[233]==edge::track);
  render(frame,v);
  for (unsigned ms : {0u,1u,50000u,99999u,100000u}) {
    v.time={true,ms,100000};
    redrawTime(frame,v,true);
    render(reference,v);
    assert(!memcmp(frame,reference,sizeof frame));
    assert(frame[(ms==50000 ? 440 : 25)*side+233]==edge::rgb(255,53,73));
  }
  v.time={};
  redrawTime(frame,v,true);
  render(reference,v);
  assert(!memcmp(frame,reference,sizeof frame));
  // Compare a real shell overlay against every partial-refresh path, including
  // late time and expiry, a backward seek and hour / minute width changes.
  for (auto duration : {5662000u,4294967295u}) {
    auto compose=[&](uint16_t *buf) {
      render(buf,v);
      shell::render(buf,Music,{},{},{.93f},{});
    };
    v.state=State::Playing;
    v.time={};
    compose(frame);
    TimePixels prior;
    for (unsigned ms : {0u,1u,999u,1000u,599999u,600000u,3599999u,3600000u,
                        duration-1,duration,45000u}) {
      v.time={true,ms,duration};
      TimePixels next(v.time);
      redrawTime(frame,v,next.digitsChanged(prior));
      prior=next;
      compose(reference);
      assert(!memcmp(frame,reference,sizeof frame));
    }
    v.time={};
    redrawTime(frame,v,true);
    compose(reference);
    assert(!memcmp(frame,reference,sizeof frame));
  }
  for (auto state : {State::Idle,State::Offline}) {
    v.state=state;
    render(frame,v);
    assert(!frame[233*side+233]);
  }
  v.state=State::Playing;
  v.time={true,750,1000};
  render(frame,v);
  shell::render(frame,Music,{},{},{.12f},{});
  for (shell::Ring ring : {shell::Ring{.95f},shell::Ring{.95f,110},shell::Ring{.3f}}) {
    ring.paint(frame);
    render(reference,v);
    shell::render(reference,Music,{},{},ring,{});
    assert(!memcmp(frame,reference,sizeof frame));
  }
  auto bench=[&](const char *label,auto fn) {
    auto start=std::chrono::steady_clock::now();
    for (int i=0;i<24;i++) { v.time.positionMs=750+i; fn(); }
    std::cerr<<label<<" mean us "<<std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now()-start).count()/24<<'\n';
  };
  bench("covered",[&]{render(frame,v);});
  bench("band",[&]{redrawProgress(frame,v);});
  bench("band and digits",[&]{redrawTime(frame,v,true);});
  bench("dual",[&]{render(frame,v);shell::Ring{.84f}.paint(frame);});
  shell::Motion m;
  m.position=150;
  bench("slide",[&]{render(frame,v);shell::render(frame,Music,{},m,{.84f},{});});
  v.tile=nullptr;
  v.time={};
  bench("legacy",[&]{render(frame,v);});
}
}
int main() {
  test();
  std::string name,input,title,artist;
  int index,mask,feedback,shift;
  unsigned pos,dur;
  float navFill;
  char mode;
  while (std::cin>>name>>input>>index>>mode>>mask>>pos>>dur>>navFill>>feedback>>shift) {
    std::cin.get();
    std::getline(std::cin,title,'|');
    std::getline(std::cin,artist);
    assert(index>=0 && index<=2 && title.size()<=85 && artist.size()<=85);
    auto l=Layout(index);
    auto v=legacy(mode!='D',mode=='I' ? "" :
        ((mode=='S' ? "pause|" : "play|")+title+"|"+artist).c_str());
    v.enabled=mask;
    if (mode=='B') v.state=State::Buffering;
    v.feedback=Feedback(feedback);
    v.owner=v.artOwner={1,1,1};
    if (input!="-") {
      std::ifstream file(input,std::ios::binary);
      assert(file.read(reinterpret_cast<char*>(&cover),sizeof cover));
      assert(file.peek()==EOF);
      v.tile=&cover;
      v.expected=v.received=1;
    }
    media::Clock clock;
    clock.reset(1);
    clock.select(v.owner);
    assert(clock.accept({v.owner,1,pos,dur,1000,30000,mode=='S' ? Motion::Paused :
        mode=='B' ? Motion::Buffering : Motion::Playing,mode=='L'},0));
    v.time=clock.read(0);
    render(frame,v,l);
    shell::Motion motion;
    motion.position=shift;
    shell::render(frame,Music,{},motion,{navFill},{});
    save(name);
    if (mode=='H') {
      for (int y=0;y<side;y++) for (int x=0;x<side;x++) {
        int h=hit(l,x,y);
        frame[y*side+x]=h>=0 ? h+1 : y>=390 ? 5 : y>315 ? 4 : y<=76 ? 6 : 0;
      }
      save(name+"-zones");
    }
  }
  return std::cin.eof() ? 0 : 1;
}
