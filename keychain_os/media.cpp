#ifndef KEYCHAIN_M7_SHELL
#include "media.h"
#include "type.h"
#include "perimeter.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace media {
namespace {
using namespace face;
constexpr int side=nav::side;
constexpr uint16_t ink=0xffff;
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

bool active(const View &v) { return v.state!=State::Idle && v.state!=State::Offline; }
const uint16_t *source(const View &v) {
  return active(v) && v.tile && v.expected && v.expected==v.received &&
      v.owner.valid() && v.owner==v.artOwner ? v.tile->pixels : nullptr;
}

// Pixel-center bilinear expansion in Q8. Dither before quantizing the dark plate.
int coord(int x) { return std::max(0,std::min(15*256,(2*x+1)*16*128/side-128)); }
uint16_t shade(const uint16_t *src,int x,int y) {
  if (!src) return 0;
  int u=coord(x), v=coord(y), i=u>>8, j=std::min(15,i+1);
  auto top=src+(v>>8)*16, bottom=src+std::min(15,(v>>8)+1)*16;
  RGB c=mix(mix(split(top[i]),split(top[j]),u&255),
            mix(split(bottom[i]),split(bottom[j]),u&255),v&255);
  int d=(2*bayer[(y%4)*4+x%4]+1)<<19;
  auto channel=[&](int z){return (z*102+d)>>24;};
  return uint16_t(channel(c.r)<<11 | channel(c.g)<<5 | channel(c.b));
}

// Prefer a word break, unless that would discard most of the line (a long
// URL, for example). A space immediately after the cut is already a break.
int fit(const Font &font,const char *s,int limit,int nextLimit=0) {
  int n=0, used=0, word=0;
  while (s[n] && used+font.get(s[n]).advance<=limit) {
    if (s[n]==' ') word=n;
    used+=font.get(s[n++]).advance;
  }
  if (s[n] && s[n]!=' ' && word) {
    int end=n;
    while (s[end] && s[end]!=' ') ++end;
    bool fitsNext=nextLimit && width(font,s+word+1,end-word-1)<=nextLimit;
    if (fitsNext || width(font,s,word)*5>=limit*3) n=word;
  }
  while (n && s[n-1]==' ') --n;
  return n;
}

void line(uint16_t *p,const Font &font,const char *s,int baseline,int limit,int opacity=256,
          int left=-1) {
  char buf[90]{};
  int n=0;
  while (*s && n<85) {
    unsigned char ch=*s++;
    if (ch>=128 && ch<192) continue;
    buf[n++]=ch<32 || ch>126 ? '?' : char(ch);
  }
  if (width(font,buf)>limit) {
    n=fit(font,buf,limit-width(font,"..."));
    while (n && strchr(" .,:;-",buf[n-1])) --n;
    memcpy(buf+n,"...",4);
  }
  int x=left<0 ? (side-width(font,buf))/2 : left;
  for (const char *ch=buf; *ch; ++ch) {
    auto &g=font.get(*ch);
    for (int i=0;i<g.w*g.h;++i) {
      int m=font.mask[g.offset+i/2], a=(i&1) ? m&15 : m>>4;
      if (!a) continue;
      int px=x+g.x+i%g.w, py=baseline+g.y+i/g.w;
      auto &dst=p[py*side+px];
      dst=alpha(dst,ink,a*opacity/15);
    }
    x+=g.advance;
  }
}

void labels(uint16_t *p,const View &v,Layout layout) {
  bool spread=layout==Layout::B;
  auto name=*v.title ? v.title : "Untitled";
  // Chords stay inside r=201 even at the top of an ascender. The outer
  // band can therefore be restored without ever cutting a letter.
  const int firstLimit=spread ? 282 : 308;
  if (width(headlineFont,name)<=firstLimit)
    line(p,headlineFont,name,spread ? 126 : 141,firstLimit);
  else {
    int split=fit(headlineFont,name,228,314);
    bool smaller=width(headlineFont,name+split)>314;
    const auto &font=smaller ? labelFont : headlineFont;
    if (smaller) split=fit(font,name,248,324);
    char first[86]{};
    memcpy(first,name,split);
    line(p,font,first,104,smaller ? 248 : 228);
    while (name[split]==' ') ++split;
    line(p,font,name+split,146,smaller ? 324 : 314);
  }
  if (!spread || v.feedback==Feedback::None)
    line(p,labelFont,v.artist,spread ? 360 : 193,spread ? 286 : 370,219);
}
void control(uint16_t *pixels, int cx, int centerY, int direction, bool playing, bool enabled) {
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
    auto &dst=pixels[(y+centerY)*side+cx+x];
    dst=alpha(dst,ink,solid*(enabled?16:5));
    if (inside) dst=alpha(dst,edge::rgb(15,19,22),inside*16);
  }
}

void stamp(char *s,uint32_t ms) {
  unsigned t=ms/1000;
  if (t>=3600) snprintf(s,16,"%u:%02u:%02u",t/3600,t/60%60,t%60);
  else snprintf(s,16,"%u:%02u",t/60,t%60);
}

void response(uint16_t *p,Feedback feedback) {
  bool liked=feedback==Feedback::Liked;
  if (!liked && feedback!=Feedback::Unliked) {
    line(p,detailFont,feedback==Feedback::Pending ? "Checking..." :
         feedback==Feedback::Failed ? "Not confirmed" : "Unavailable",393,194);
    return;
  }
  // Thumb silhouette in local coordinates, with a separated cuff.
  auto shape=[](float x,float y) {
    if (x>=-18 && x<=-12 && y>=-2 && y<=16) return true;
    if (x<-9 || y>16) return false;
    if (y>=-4) return x<=18-(y+4)*.23f;
    return y>=-18 && x>=-9-(y+4)*.68f && x<=5-(y+4)*.12f;
  };
  for (int y=-20;y<=20;y++) for (int x=-20;x<=20;x++) {
    int n=0;
    for(int a=0;a<4;a++) for(int b=0;b<4;b++) {
      float u=x+a*.25f,v=y+b*.25f;
      if (shape(u,v) && (liked || !shape(u-2,v) || !shape(u+2,v) ||
          !shape(u,v+2) || !shape(u,v-2))) ++n;
    }
    auto &dst=p[(385+y)*side+233+x];
    dst=alpha(dst,liked ? edge::ice : ink,n*16);
  }
}

bool timed(const View &v) {
  return active(v) && v.time.valid && v.time.durationMs && v.time.positionMs<=v.time.durationMs;
}

void lower(uint16_t *p,const View &v) {
  if (!active(v)) return;
  if (v.feedback!=Feedback::None) response(p,v.feedback);
  else if (v.state==State::Buffering) line(p,detailFont,"Buffering...",390,200);
  else if (timed(v)) {
    char a[16],b[16],both[36];
    stamp(a,v.time.positionMs);
    stamp(b,v.time.durationMs);
    snprintf(both,sizeof(both),"%s / %s",a,b);
    // Tabular digits. Fix the slash and total even across 9:59 or 59:59.
    int x=(side-width(detailFont," / "))/2-width(detailFont,a);
    line(p,detailFont,both,389,238,232,x);
  }
}
} // namespace

View legacy(bool connected,const char *s) {
  View v;
  if (!connected) { v.state=State::Offline; return v; }
  if (!s || (strncmp(s,"play|",5) && strncmp(s,"pause|",6))) return v;
  const char *name=strchr(s,'|')+1, *end=strchr(name,'|');
  if (!end || strchr(end+1,'|')) return v;
  v.state=s[1]=='l' ? State::Playing : State::Paused;
  v.enabled=7; // Preview 05 has no individual action mask.
  memcpy(v.title,name,std::min(size_t(end-name),sizeof(v.title)-1));
  memcpy(v.artist,end+1,std::min(strlen(end+1),sizeof(v.artist)-1));
  return v;
}

void redrawProgress(uint16_t *p,const View &v) {
  auto src=source(v);
  bool valid=timed(v);
  float progress=valid ? v.time.fraction() : 0;
  float angle=6.28318531f*progress, sx=sinf(angle),cy=cosf(angle);
  constexpr uint16_t red=edge::rgb(255,53,73);
  // Restore only the narrow band reserved for the track and moving marker.
  for (int y=18;y<448;++y) {
    float dy=y-232.5f;
    int start=int(ceilf(232.5f-sqrtf(215*215-dy*dy)));
    int stop=int(ceilf(232.5f-sqrtf(fmaxf(0,201*201-dy*dy))));
    for (int i=start;i<stop;++i) for (int x : {i,465-i}) {
      float dx=x-232.5f;
      auto &dst=p[y*side+x];
      dst=shade(src,x,y);
      if (!valid) continue;
      float r=sqrtf(dx*dx+dy*dy);
      float a=fminf(1,fmaxf(0,2.5f-fabsf(r-208)));
      bool before=dx*cy+dy*sx<=0;
      bool lit=progress>=1 || (progress>0 &&
          (progress<=.5f ? dx>=0 && before : dx>=0 || before));
      dst=alpha(dst,lit ? red : ink,int(a*(lit ? 256 : 51)));
      float u=dx-208*sx,w=dy+208*cy;
      if (u*u+w*w<42.25f)
        dst=alpha(dst,red,int(256*fminf(1,6.5f-sqrtf(u*u+w*w))));
    }
  }
}

void redrawTime(uint16_t *p,const View &v,bool numbers) {
  if (numbers) {
    auto src=source(v);
    for (int y=364;y<=405;++y) for (int x=112;x<=353;++x)
      p[y*side+x]=shade(src,x,y);
    lower(p,v);
  }
  redrawProgress(p,v);
}

void render(uint16_t *p,const View &v,Layout layout) {
#ifndef MEDIA_COMPARISON
  layout=Layout::C;
#endif
  auto src=source(v);
  if (src) {
    for (int y=0;y<side;++y) for (int x=0;x<side;++x)
      p[y*side+x]=shade(src,x,y);
  } else memset(p,0,nav::frameBytes);
  if (active(v)) labels(p,v,layout);
  else line(p,labelFont,v.state==State::Offline ? "Phone disconnected" : "Nothing playing",151,330);
  for (int i=0;i<3;i++)
    control(p,controlX(i),controlY(layout),i-1,v.state==State::Playing,active(v) && (v.enabled&(1<<i)));
  if (layout==Layout::C || v.state==State::Buffering || v.feedback!=Feedback::None)
    lower(p,v);
  if (timed(v)) redrawProgress(p,v);
}
} // namespace media
#endif
