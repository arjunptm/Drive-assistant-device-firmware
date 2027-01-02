#pragma once
#include "media.h"
#include <stddef.h>
#include <string.h>

// K5 runs on the existing encrypted, ordered characteristic. One receiver per
// link. Never expose the staging area to the renderer before the CRC matches.
namespace media {
inline uint32_t read32(const uint8_t *p) {
  return (uint32_t(p[0])<<24) | (uint32_t(p[1])<<16) | (uint32_t(p[2])<<8) | p[3];
}
inline void write32(uint8_t *p,uint32_t v) {
  for (int i=3;i>=0;--i,v>>=8) p[i]=uint8_t(v);
}
inline uint32_t tileCrc(const uint8_t *p) {
  uint32_t c=0xffffffff;
  for (int n=0;n<512;n++) {
    c^=p[n];
    for (int b=0;b<8;b++) c=(c>>1)^((c&1)?0xedb88320u:0);
  }
  return ~c;
}
enum class Change { Invalid, Ignored, Visible, Controls };

class MediaReceiver {
  uint32_t epoch=0, sequence=0, highArt=0, checksum=0;
  uint8_t provider=0, part=0;
  uint8_t bytes[512]{};
  View view{};
  Clock clock{};
 public:
  void reset(uint32_t link) {
    epoch=link;
    sequence=highArt=checksum=provider=part=0;
    memset(bytes,0,sizeof(bytes));
    view={};
    clock.reset(link);
  }
  bool extended() const { return sequence!=0; }
  unsigned mask() const { return view.enabled; }
  void copy(View &out, Tile &tile, Clock &timing) const {
    out=view;
    timing=clock;
    if (view.received) {
      for (int i=0;i<256;i++) tile.pixels[i]=bytes[2*i] | uint16_t(bytes[2*i+1])<<8;
      out.tile=&tile;
    } else tile={};
  }
  bool command(char key,uint8_t (&out)[10]) const {
    unsigned bit=key=='V'?1:key=='P'?2:key=='N'?4:0;
    if (!(mask() & bit)) return false;
    out[0]='C';
    write32(out+1,epoch);
    write32(out+5,sequence);
    out[9]=key;
    return true;
  }
  Change receive(const uint8_t *p,size_t n,uint32_t now) {
    if (!p || !epoch || n<10 || n>193 || read32(p+1)!=epoch) return Change::Invalid;
    if (p[0]=='D') return chunk(p,n);
    if (p[0]!='S' || n<39) return Change::Invalid;
    uint32_t rev=read32(p+5);
    if (!rev || rev<=sequence) return Change::Ignored;
    const Item key{epoch,read32(p+9),read32(p+13)};
    uint32_t art=read32(p+17), crc=read32(p+21);
    uint8_t app=p[25], phase=p[26], enabled=p[27];
    uint32_t pos=read32(p+28), total=read32(p+32);
    uint32_t speed=uint32_t(p[36])*256+p[37];
    size_t title=p[38];
    if (title>85 || n<39+title || n-39-title>85 || app>2 || phase>3 || enabled>7 ||
        (!art && crc) || pos>total || speed>16000 || (!total && speed) ||
        (phase==1 && total && !speed) || (phase!=1 && speed)) return Change::Invalid;
    for (size_t i=39;i<n;++i) if (p[i]<32 || p[i]>126) return Change::Invalid;
    if (!app) {
      if (key.session || key.item || phase || enabled || total || art || n!=39) return Change::Invalid;
    } else if (!phase || !key.valid()) return Change::Invalid;
    bool same=app==provider && key==view.owner;
    bool keep=same && art==view.expected && crc==checksum;
    if (art && !keep && art<=highArt) return Change::Invalid;
    State state=phase==1?State::Playing:phase==2?State::Paused:phase==3?State::Buffering:State::Idle;
    bool controls=!extended() || !same || enabled!=view.enabled || state!=view.state;
    if (!keep) {
      part=0;
      memset(bytes,0,sizeof(bytes));
      view.artOwner={};
      view.received=0;
      if (art) highArt=art;
    }
    sequence=rev;
    checksum=crc;
    provider=app;
    view.state=state;
    view.enabled=enabled;
    view.owner=key;
    view.expected=art;
    memset(view.title,0,sizeof(view.title));
    memset(view.artist,0,sizeof(view.artist));
    memcpy(view.title,p+39,title);
    memcpy(view.artist,p+39+title,n-39-title);
    clock.select(key);
    if (app) {
      Motion motion=phase==1?Motion::Playing:phase==2?Motion::Paused:Motion::Buffering;
      clock.accept({key,rev,pos,total,speed,150000u,motion,false},now);
    }
    return controls?Change::Controls:Change::Visible;
  }
 private:
  Change chunk(const uint8_t *p,size_t n) {
    if (p[9]>2 || n!=(p[9]==2?156u:193u)) return Change::Invalid;
    if (!view.expected || view.received || read32(p+5)!=view.expected || p[9]!=part)
      return Change::Ignored;
    memcpy(bytes+183*part,p+10,n-10);
    if (++part<3) return Change::Ignored;
    if (tileCrc(bytes)!=checksum) {
      part=0;
      memset(bytes,0,sizeof(bytes));
      return Change::Invalid;
    }
    view.artOwner=view.owner;
    view.received=view.expected;
    return Change::Visible;
  }
};
} // namespace media
