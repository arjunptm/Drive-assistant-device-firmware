// Feed six hex lines emitted by Android MediaWireFixture. These are synthetic.
#include "../keychain_os/media_wire.h"
#include "../keychain_os/frame.h"
#include <cassert>
#include <iostream>
#include <string>
#include <vector>

using namespace media;
using Packet=std::vector<uint8_t>;
int main() {
  Packet packets[6];
  for (auto &packet:packets) {
    std::string line;
    assert(std::cin>>line && line.size()%2==0 && line.size()<=386);
    for (size_t i=0;i<line.size();i+=2)
      packet.push_back(uint8_t(std::stoul(line.substr(i,2),nullptr,16)));
  }
  MediaReceiver r;
  View v;
  Clock time;
  Tile tile;
  r.reset(42);
  auto send=[&](const Packet &p) {
    auto changed=r.receive(p.data(),p.size(),0xfffffff0);
    r.copy(v,tile,time);
    return changed;
  };
  auto &s=packets[0];
  assert(send(s)==Change::Controls && !v.tile && v.enabled==7);
  assert(!strcmp(v.title,"Sky/line") && !strcmp(v.artist,"Signal"));
  assert(time.read(984).positionMs==4000 && time.read(984).durationMs==180000);
  assert(!time.read(150000).valid);
  uint8_t control[10];
  assert(r.command('P',control) && control[0]=='C' && read32(control+1)==42 &&
         read32(control+5)==1 && control[9]=='P');
  assert(send(packets[2])==Change::Ignored && !v.tile);
  assert(send(packets[1])==Change::Ignored && !v.tile);
  assert(send(packets[1])==Change::Ignored && !v.tile);
  assert(send(packets[2])==Change::Ignored && !v.tile);
  auto damaged=packets[3];
  damaged.back()^=1;
  assert(send(damaged)==Change::Invalid && !v.tile);
  for (int i=1;i<=3;i++) send(packets[i]);
  assert(v.tile && v.artOwner==v.owner && tile.pixels[0]==0x0100 && tile.pixels[255]==0xfffe);
  for (auto i : {25,26,27,36,38,39}) {
    auto bad=s;
    write32(bad.data()+5,2);
    bad[i]=255;
    assert(send(bad)==Change::Invalid && v.tile);
  }
  assert(send(s)==Change::Ignored);
  assert(send(packets[4])==Change::Controls && !v.tile && !time.read(0).valid);
  assert(!strcmp(v.title,"Relay") && v.state==State::Paused);
  assert(!r.command('V',control) && !r.command('N',control) && r.command('P',control));
  assert(send(s)==Change::Ignored && send(packets[3])==Change::Ignored && !v.tile);
  assert(send(packets[5])==Change::Controls && v.state==State::Idle && !r.command('P',control));
  r.reset(42);
  send(s); send(packets[1]); send(packets[4]); send(packets[2]); send(packets[3]);
  assert(!v.tile && v.state==State::Paused);
  r.reset(43);
  for (const auto &p:packets) assert(send(p)==Change::Invalid && v.state==State::Idle);
  auto fresh=packets[4];
  write32(fresh.data()+1,43);
  assert(send(fresh)==Change::Controls && v.state==State::Paused);
  LiveData old{};
  const uint8_t legacy[]="Mplay|Paper|Sky";
  assert(old.apply(legacy,sizeof(legacy)-1,0));
  assert(media::legacy(true,old.media).enabled==7);
  assert(!old.apply(s.data(),s.size(),0));
  std::cout<<"Kotlin to native K5 packets, clock wrap, partial, corrupt, stale, commands and legacy passed\n";
}
