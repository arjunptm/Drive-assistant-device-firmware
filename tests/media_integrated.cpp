// Synthetic host view of the production renderer, timing and shell (central #71).
// Compile as C++17 with media.cpp, navigation.cpp and shell.cpp. Run via integrated.py.
#if defined(MEDIA_COMPARISON) || defined(NDEBUG)
#error The integration review requires production layout and enabled assertions
#endif
#include "../keychain_os/media_wire.h"
#include "../keychain_os/shell.h"
#include <cassert>
#include <chrono>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>

namespace {
using namespace media;
uint16_t canvas[nav::side*nav::side], reference[nav::side*nav::side];
Tile covers[11];

void load() {
  for (int id=1;id<=10;++id) {
    std::ifstream input(std::to_string(id)+".bin",std::ios::binary);
    input.read(reinterpret_cast<char*>(&covers[id]),sizeof(Tile));
    assert(input && input.peek()==EOF);
  }
}

void save(const std::string &name) {
  std::ofstream output(name+".rgb565",std::ios::binary);
  output.write(reinterpret_cast<const char*>(canvas),nav::frameBytes);
  assert(output);
}

View track(const char *title,const char *artist,int cover,unsigned pos,unsigned duration,
           unsigned mask=7,State state=State::Playing) {
  View view{};
  view.state=state;
  view.enabled=mask;
  assert(strlen(title)<sizeof view.title && strlen(artist)<sizeof view.artist);
  strcpy(view.title,title);
  strcpy(view.artist,artist);
  view.owner={1,1,1};
  if (cover) {
    view.artOwner=view.owner;
    view.expected=view.received=1;
    view.tile=&covers[cover];
  }
  if (duration) view.time={true,pos,duration};
  return view;
}

void compose(uint16_t *p,const View &v,shell::Ring edge,int shift=0) {
  render(p,v);
  shell::Motion motion;
  motion.position=shift;
  shell::render(p,Music,{},motion,edge,{});
}

void scenes() {
  auto still=[](const char *name,const View &v,float nav=-1,int shift=0) {
    compose(canvas,v,{nav},shift);
    save(name);
  };
  auto song=track("Afterglow","Violet Relay",1,74000,214000);
  still("01-music",song);
  auto video=track("Tides in Motion","West Channel",5,271000,703000,6);
  video.owner=video.artOwner={1,2,1};
  still("02-video",video);
  still("03-long",track("Building a Telescope from Scratch in a Tiny Workshop",
                        "Studio North",4,4182000,5662000));
  still("04-podcast",track("The Midnight Observatory - Episode 108",
                           "Night Radio, Iris Lane and the Space Club",2,1823000,2971000));
  still("05-unbroken",track("Fieldnotesfromtheouteredgeofthesolarsystem",
                            "Signal + Echo",10,9000,89000,2));
  still("06-no-artist",track("Stone & Sky (Reprise)","",6,0,208000));

  auto paused=song;
  paused.state=State::Paused;
  still("07-paused",paused);
  paused.state=State::Buffering;
  paused.enabled=0;
  still("08-buffering",paused);
  auto unknown=song;
  unknown.time={};
  still("09-unknown",unknown);
  still("10-live",track("Live at Sunset","Room Seven",4,0,0,2));
  still("11-no-art",track("Open Water","Sable & The Tides",0,46000,221000));
  still("12-no-labels",track("","",0,0,0,0));

  // A change in provider may also be a change of target. No old cover survives.
  still("13-before",song,.42f);
  still("14-unselected",{},.42f);
  auto incoming=video;
  incoming.time={};
  incoming.tile=nullptr;
  still("15-new-title",incoming,.42f);
  incoming.time={true,1500,703000};
  still("16-new-time",incoming,.42f);
  incoming.tile=video.tile;
  still("17-new-cover",incoming,.42f);
  still("18-disconnected",legacy(false,nullptr));

  still("19-amber",track("Golden Hour","Echo Field",3,49000,214000),.92f);
  still("20-aligned",track("Return to Orbit","Skyline Drive",9,297000,300000),.99f);
  still("21-complete",track("Fading Light","Mira Vale",8,235000,235000,0,State::Paused),1);
  still("22-launcher-swipe",song,.82f,185);
  still("23-launcher",song,.82f,shell::travel);
  still("24-recovered",song,.82f);
}

// Local synthetic K5 fixtures, no Android or radio. D fragments may straddle
// an S timing update. The fixture deliberately holds the final fragment.
void anchor(MediaReceiver &rx,unsigned now,uint32_t item,const char *title,
            const char *artist,int cover,unsigned pos,unsigned total,unsigned speed) {
  uint8_t packet[193]={'S'};
  write32(packet+1,1);
  write32(packet+5,now+1);
  write32(packet+9,1);
  write32(packet+13,item);
  write32(packet+17,item);
  write32(packet+21,tileCrc(reinterpret_cast<const uint8_t*>(&covers[cover])));
  packet[25]=1;
  packet[26]=speed || !total ? 1 : 2;
  packet[27]=7;
  write32(packet+28,pos);
  write32(packet+32,total);
  packet[36]=uint8_t(speed>>8);
  packet[37]=uint8_t(speed);
  packet[38]=uint8_t(strlen(title));
  size_t length=39+strlen(title)+strlen(artist);
  assert(length<=sizeof packet);
  memcpy(packet+39,title,strlen(title));
  memcpy(packet+39+strlen(title),artist,strlen(artist));
  auto result=rx.receive(packet,length,now);
  assert(result==Change::Controls || result==Change::Visible);
}

void fragment(MediaReceiver &rx,unsigned now,uint32_t item,int cover,int part) {
  uint8_t packet[193]={'D'};
  write32(packet+1,1);
  write32(packet+5,item);
  packet[9]=uint8_t(part);
  size_t bytes=part==2 ? 146 : 183;
  memcpy(packet+10,reinterpret_cast<const uint8_t*>(&covers[cover])+183*part,bytes);
  assert(rx.receive(packet,10+bytes,now)==(part==2 ? Change::Visible : Change::Ignored));
}

// Advance using firmware uptime between anchors. Check every incremental
// repaint against the equivalent complete production frame.
void motion() {
  MediaReceiver rx;
  rx.reset(1);
  View v;
  Tile tile;
  Clock clock;
  TimePixels prior;
  shell::Ring ring;
  int partial=0,numeric=0,frozen=0,edge=0;
  for (unsigned i=0;i<240;++i) {
    unsigned now=50*i;
    bool update=true;
    auto first=[&](unsigned pos,unsigned speed) {
      anchor(rx,now,1,"Afterglow","Violet Relay",1,pos,24000,speed);
    };
    if (i==0) {
      first(5000,1000);
      for (int part=0;part<3;part++) fragment(rx,now,1,1,part);
    } else if (i==60) first(8000,0);
    else if (i==90) first(8000,1500);
    else if (i==130) first(2300,1500);
    else if (i==170) {
      anchor(rx,now,2,"Mirror Lake","Blue Valley",9,0,0,0);
      fragment(rx,now,2,9,0);
    } else if (i==180) {
      anchor(rx,now,2,"Mirror Lake","Blue Valley",9,500,18000,1000);
      fragment(rx,now,2,9,1);
    } else if (i==190) fragment(rx,now,2,9,2);
    else update=false;
    if (update) rx.copy(v,tile,clock);
    assert((v.tile!=nullptr)==(i<170 || i>=190));
    // Navigation makes independent, discrete advances even while paused.
    shell::Ring next{.20f+.07f*(i/20)};
    v.time=clock.read(now);
    TimePixels current(v.time);
    if (i==60 || i==89) assert(v.time.positionMs==8000);
    if (i==110) assert(v.time.positionMs==9500); // one second at 1.5x
    if (i==130) assert(v.time.positionMs==2300);
    if (i==170) assert(!v.time.valid);
    if (i==190) assert(v.time.positionMs==1000);
    // New scene, playback phase, item or completed tile requires composition.
    // Keep the existing surface for pure timing and Navigation updates.
    if (update && i!=130 && i!=180) compose(canvas,v,next);
    else {
      if (current.changed(prior)) {
        bool digits=current.digitsChanged(prior);
        redrawTime(canvas,v,digits);
        digits ? ++numeric : ++partial;
      } else ++frozen;
      if (!(ring==next)) {
        next.paint(canvas);
        ++edge;
      }
    }
    compose(reference,v,next);
    assert(!memcmp(canvas,reference,sizeof canvas));
    ring=next;
    prior=current;
    save("motion"+std::to_string(i));
  }
  assert(partial && numeric && frozen && edge);
  std::cout<<"240 frames matched, band "<<partial<<", band and digits "<<numeric
           <<", unchanged time "<<frozen<<", outer updates "<<edge<<"\n";
}

void benchmark() {
  auto v=track("Afterglow","Violet Relay",1,74000,214000);
  auto time=[&](const char *label,auto fn) {
    using Timer=std::chrono::steady_clock;
    constexpr int count=24;
    fn();
    auto start=Timer::now();
    for (unsigned i=0;i<count;++i) {
      v.time.positionMs=74000+i*1000;
      fn();
    }
    std::cout<<label<<" mean us "<<std::chrono::duration_cast<std::chrono::microseconds>(
        Timer::now()-start).count()/count<<"\n";
  };
  time("cover",[&]{compose(canvas,v,{});});
  time("dual",[&]{compose(canvas,v,{.9f});});
  time("band",[&]{redrawProgress(canvas,v);});
  time("band and digits",[&]{redrawTime(canvas,v,true);});
  time("outer",[&]{shell::Ring{.9f}.paint(canvas);});
  time("launcher slide",[&]{compose(canvas,v,{.9f},185);});
  v.tile=nullptr;
  time("black",[&]{compose(canvas,v,{});});
}
}

int main() {
  load();
  scenes();
  motion();
  benchmark();
}
