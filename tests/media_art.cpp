// Offline C++17 fixture renderer. Uses the standalone font atlas, perimeter
// and one native RGB565 surface. No registration with the live shell.
#include "../keychain_os/type.h"
#include "../keychain_os/perimeter.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace face {
#include "../keychain_os/nav_font.h"
}

namespace {
using namespace face;
constexpr int side = nav::side;
constexpr uint16_t ink = 0xffff;
static uint16_t pixels[side * side];
static_assert(sizeof(pixels) == nav::frameBytes, "surface");
static constexpr int bayer[16] = {0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5};

struct RGB { int r,g,b; };
RGB split(uint16_t c) { return {c>>11,(c>>5)&63,c&31}; }
RGB mix(RGB a, RGB b, int q) {
  return {a.r*(256-q)+b.r*q, a.g*(256-q)+b.g*q, a.b*(256-q)+b.b*q};
}
uint16_t alpha(uint16_t a, uint16_t b, int q) {
  const auto c = mix(split(a),split(b),q);
  return uint16_t(((c.r+128)>>8)<<11 | ((c.g+128)>>8)<<5 | ((c.b+128)>>8));
}
// Pixel-center bilinear expansion. Q8 axis weights and ordered rounding
// preserve small color changes on a dark 5/6/5 surface.
int coord(int i, int n) {
  return std::clamp(((2*i+1)*n*128)/side-128,0,(n-1)*256);
}
void background(const uint16_t *src, int n, int gain) {
  if (!src || n<1 || n>64 || gain<1 || gain>256) {
    std::fill_n(pixels,side*side,uint16_t(0));
    return;
  }
  for (int y=0; y<side; ++y) {
    const int v=coord(y,n);
    const auto *top=src+(v>>8)*n, *bottom=src+std::min(n-1,(v>>8)+1)*n;
    for (int x=0; x<side; ++x) {
      const int u=coord(x,n), i=u>>8, j=std::min(n-1,i+1);
      const RGB c = mix(mix(split(top[i]),split(top[j]),u&255),
                        mix(split(bottom[i]),split(bottom[j]),u&255),v&255);
      const int d=(2*bayer[(y%4)*4+x%4]+1)<<19;
      auto channel=[&](int z){return (z*gain+d)>>24;};
      pixels[y*side+x]=uint16_t(channel(c.r)<<11 | channel(c.g)<<5 | channel(c.b));
    }
  }
}

// Same glyph metrics as Navigation. Blend partial pixels onto the cover.
void title(const Font &font, const std::string &s, int baseline, int opacity=256) {
  int x=(side-width(font,s.c_str()))/2;
  for (char ch:s) {
    auto &g=font.get(ch);
    for (int i=0;i<g.w*g.h;++i) {
      int m=font.mask[g.offset+i/2];
      int coverage=(i&1) ? m&15 : m>>4;
      if (!coverage) continue;
      int px=x+g.x+i%g.w, py=baseline+g.y+i/g.w;
      assert(unsigned(px)<side && unsigned(py)<side);
      assert((px-233)*(px-233)+(py-233)*(py-233)<220*220);
      auto &dst=pixels[py*side+px];
      dst=alpha(dst,ink,coverage*opacity/15);
    }
    x+=g.advance;
  }
}
int widthOf(const Font &f,const std::string &s) {return width(f,s.c_str());}
std::string fit(const Font &f, std::string s, int limit) {
  if (widthOf(f,s)<=limit) return s;
  while (!s.empty() && widthOf(f,s+"...")>limit) s.pop_back();
  while (!s.empty() && s.back()==' ') s.pop_back();
  return s+"...";
}
void labels(std::string name, const std::string &artist) {
  if (widthOf(large,name)<=358) title(large,name,140);
  else {
    const Font &font=widthOf(large,name)>640 ? medium : large;
    int splitAt=0;
    for (size_t i=1;i<name.size() && widthOf(font,name.substr(0,i))<=304;++i)
      if (name[i]==' ') splitAt=int(i);
    if (!splitAt) {
      while (splitAt<int(name.size()) && widthOf(font,name.substr(0,splitAt+1))<=304) ++splitAt;
    }
    title(font,name.substr(0,splitAt),104);
    title(font,fit(font,name.substr(splitAt+(name[splitAt]==' ')),358),150);
  }
  title(medium,fit(medium,artist,385),194,228);
}

// Smooth synthetic controls. Hit regions and action routing stay with D2.
void control(int cx, int direction, bool playing, bool enabled) {
  const int radius=direction ? 34 : 58;
  for (int y=-radius;y<=radius;++y) for (int x=-radius;x<=radius;++x) {
    int solid=0,inside=0;
    for (int j=0;j<4;++j) for (int i=0;i<4;++i) {
      const float u=x+(i+.5f)/4, v=y+(j+.5f)/4;
      if (direction) {
        const float t=direction*u;
        solid+=((t>12 && t<20 && fabsf(v)<21) ||
                (t>=-19 && t<=12 && fabsf(v)<(12-t)*.68f));
      } else if (u*u+v*v<54*54) {
        ++solid;
        inside+=playing ? (fabsf(u)>5 && fabsf(u)<16 && fabsf(v)<20)
                        : (u>=-13 && u<23 && fabsf(v)<(23-u)*.615f);
      }
    }
    auto &dst=pixels[(y+292)*side+cx+x];
    dst=alpha(dst,ink,solid*(enabled?16:5));
    if (inside) dst=alpha(dst,edge::rgb(15,19,22),inside*16);
  }
}
void render(const uint16_t *src,int n,int gain,char state,int progress,
            const std::string &name,const std::string &artist) {
  const bool active=state=='P'||state=='S';
  background(active ? src : nullptr,n,gain);
  if (state=='B') { background(src,n,gain); return; } // standalone plate
  if (active) labels(name,artist);
  else title(large,state=='D' ? "Phone disconnected" : "Nothing playing",159);
  control(114,-1,false,active);
  control(233,0,state=='P',active);
  control(352,1,false,active);
  if (progress>=0) edge::paint(pixels,side,progress/100.f);
}
void tests() {
  uint16_t src[]={0xf800,0x07e0,0x001f,0xffff};
  background(src,2,256);
  assert(pixels[0]==0xf800 && pixels[side-1]==0x07e0);
  assert(pixels[side*(side-1)]==0x001f && pixels[side*side-1]==ink);
  for (int n: {0,65}) {
    background(src,n,256);
    assert(std::all_of(pixels,pixels+side*side,[](uint16_t p){return !p;}));
  }
  render(src,2,102,'P',90,"Sunset","Demo");
  assert(pixels[235]==edge::ice);
  render(nullptr,0,102,'S',-1,"Sunset","Demo");
  assert(!pixels[0] && !pixels[side*side-1]);
  render(src,2,102,'D',-1,"Old","Old");
  assert(!pixels[0]);
}
} // namespace

// Each stdin row is input output side gain state progress title|artist.
// Use "-" for absent art. Paths are local fixture names without spaces.
int main() {
  tests();
  std::string in,out,track,artist;
  int n,gain,progress,count=0;
  char state;
  while (std::cin>>in>>out>>n>>gain>>state>>progress) {
    if (n<1||n>64||gain<0||gain>256||progress>100||progress< -1||
        !strchr("PSIDB",state)) return 2;
    std::cin.get();
    if (!std::getline(std::cin,track,'|')||!std::getline(std::cin,artist)
        ||track.size()>85||artist.size()>85) return 3;
    std::vector<uint16_t> rgb(n*n);
    if (in!="-") {
      std::ifstream stream(in,std::ios::binary);
      if (!stream.read(reinterpret_cast<char*>(rgb.data()),2*n*n)||stream.peek()!=EOF) return 4;
    }
    const auto start=std::chrono::steady_clock::now();
    render(in=="-" ? nullptr : rgb.data(),n,gain,state,progress,track,artist);
    const auto elapsed=std::chrono::steady_clock::now()-start;
    if (!std::ofstream(out,std::ios::binary).write(reinterpret_cast<char*>(pixels),sizeof pixels)) return 5;
    std::cout<<out<<" "<<std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()<<"\n";
    ++count;
  }
  return count ? 0 : 6;
}
