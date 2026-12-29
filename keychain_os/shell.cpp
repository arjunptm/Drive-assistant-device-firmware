#ifndef KEYCHAIN_M7_SHELL
#include "shell.h"
#include "type.h"
#include "perimeter.h"
#include <algorithm>
#include <stdio.h>

namespace shell {
namespace {
constexpr int radius = 220, center = 233;
constexpr uint16_t white = 0xffff, quiet = edge::rgb(180,197,207);
using face::Glyph;
using face::Font;
#include "clock_font.h"

bool inside(int x, int y) {
  return (x-center)*(x-center) + (y-center)*(y-center) < radius*radius;
}
int clamp(int n, int hi) { return std::max(0, std::min(n, hi)); }

// A round-ended, antialiased stroke. Visit only its bounding box.
void stroke(uint16_t *p, int x, int y, int u, int v, float r, uint16_t color) {
  const int pad = int(r)+1;
  const int dx = u-x, dy = v-y;
  const float inv = 1.f / std::max(1,dx*dx+dy*dy);
  const int bottom = std::min(465,std::max(y,v)+pad);
  const int right = std::min(465,std::max(x,u)+pad);
  for (int j=std::max(0,std::min(y,v)-pad); j<=bottom; ++j)
    for (int i=std::max(0,std::min(x,u)-pad); i<=right; ++i) {
      float t = std::min(1.f,std::max(0.f,((i-x)*dx+(j-y)*dy)*inv));
      float a = i-x-t*dx, b = j-y-t*dy;
      float d = a*a+b*b;
      if (d >= (r+.5f)*(r+.5f)) continue;
      auto &pixel = p[j*nav::side+i];
      if (d <= (r-.5f)*(r-.5f)) { pixel = color; continue; }
      int w = int((r+.5f-sqrtf(d))*32);
      int z = 32-w;
      pixel = uint16_t((((pixel>>11)*z+(color>>11)*w)>>5)<<11 |
        (((((pixel>>5)&63)*z+((color>>5)&63)*w)>>5)<<5) |
        (((pixel&31)*z+(color&31)*w)>>5));
    }
}

void drawHome(uint16_t *p, const HomeData &data, int shift) {
  const bool valid = data.minute >= 0 && data.minute < 1440;
  char time[8] = "--:--";
  if (valid) snprintf(time,sizeof(time),"%02d:%02d",data.minute/60,data.minute%60);
  int x = (nav::side-face::width(timeFace,time))/2;
  for (char ch : time) {
    if (!ch) break;
    char part[2] = {ch,0};
    face::text(p,timeFace,part,x,279-shift-(ch==':'?15:0),ch==':' ? edge::ice : white);
    x += timeFace.get(ch).advance;
  }
  if (!valid || (data.date && *data.date && face::width(face::labelFont,data.date)<=300))
    face::center(p,face::labelFont,valid ? data.date : "B to set time",341-shift,quiet);

  const int y = 99-shift;
  char value[8] = "?";
  const bool known = data.battery>=0 && data.battery<=100;
  if (known) snprintf(value,sizeof(value),"%d%%",data.battery);
  const int left = (466-50-face::width(face::detailFont,value)-(data.charging?26:0))/2;
  face::text(p,face::detailFont,value,left+50,y+9,quiet);
  for (int k : {-1,1}) stroke(p,left,y+k*9,left+32,y+k*9,1.5f,quiet);
  for (int k : {0,32}) stroke(p,left+k,y-8,left+k,y+8,1.5f,quiet);
  stroke(p,left+37,y-3,left+37,y+3,1.5f,quiet);
  if (known && data.battery>0)
    for (int i=-5;i<=5;++i)
      stroke(p,left+4,y+i,left+4+data.battery*24/100,y+i,.75f,edge::ice);
  if (data.charging) {
    int z = 466-left-9;
    stroke(p,z+3,y-11,z-6,y+1,2,edge::ice);
    stroke(p,z-6,y+1,z+6,y-1,2,edge::ice);
    stroke(p,z+6,y-1,z-3,y+11,2,edge::ice);
  }
  stroke(p,214,406-shift,233,396-shift,2.3f,quiet);
  stroke(p,233,396-shift,252,406-shift,2.3f,quiet);
}

void tile(uint16_t *p, int index, int offset, bool pressed) {
  const int x=column(index), y=row(index,offset)-22;
  if (y < -90 || y > 510) return;
  if (pressed) stroke(p,x,y,x,y,49,edge::rgb(16,53,71));
  const auto line = [=](int a,int b,int c,int d,uint16_t color=white) {
    stroke(p,x+a,y+b,x+c,y+d,3.5f,color);
  };
  switch (apps[index].page) {
    case Navigation:
      line(-29,24,0,-32);
      line(0,-32,29,24);
      line(-29,24,0,12,edge::ice);
      line(0,12,29,24,edge::ice);
      break;
    case Music:
      line(-14,20,-14,-19);
      line(25,12,25,-27);
      line(-14,-19,25,-27);
      for (int k : {0,1}) stroke(p,x-25+39*k,y+21-8*k,x-21+39*k,y+19-8*k,10,edge::ice);
      break;
    case Settings:
      for (int k : {-1,0,1}) {
        int a=k==0 ? 12 : -11;
        line(-27,k*22,27,k*22);
        stroke(p,x+a,y+k*22,x+a,y+k*22,8,edge::ice);
      }
      break;
    case Home:
      line(-23,-5,-23,25);
      line(23,-5,23,25);
      line(-23,25,23,25);
      line(0,25,0,7,edge::ice);
      line(-32,-2,0,-29);
      line(0,-29,32,-2);
      break;
    default: return;
  }
  const char *label = apps[index].label;
  const auto &font = face::width(face::labelFont,label)<=150 ? face::labelFont : face::detailFont;
  face::text(p,font,label,x-face::width(font,label)/2,y+79,pressed?edge::ice:white);
}
} // namespace

int estimate(int mv) {
  // Factory-style voltage estimate only. No inferred charging flag.
  return mv<2000 || mv>4500 ? -1 : clamp((mv-3300)*100/900,100);
}

int hit(int x, int y, int position, int items) {
  if (!inside(x,y)) return -1;
  for (int i=0; i<items; ++i)
    if (abs(x-column(i))<86 && abs(y-row(i,position))<80) return i;
  return -1;
}

void Motion::reset(Page page, bool block) {
  *this = Motion{};
  position = page==Drawer ? travel : 0;
  blocked = block;
}
void Motion::settle(uint32_t now, int destination) {
  from=position;
  target=destination;
  began=now;
  settling=from!=target;
}
void Motion::advance(uint32_t now) {
  if (!settling) return;
  const uint32_t elapsed = now-began;
  if (elapsed>=180) { position=target; settling=false; return; }
  float t=1.f-elapsed/180.f;
  position=target+int((from-target)*t*t*t);
}

int Motion::sample(uint32_t now,int contact,int x,int y,bool drawer,int items) {
  tap=false;
  advance(now);
  if (contact<0 || (tracking && now-last>250)) {
    if (tracking) settle(now, initial<travel/2 ? 0 : std::max(initial,travel));
    tracking=false;
    pressed=-1;
    blocked=true;
  }
  if (blocked) { if (!contact) blocked=false; return -1; }
  if (contact) {
    last=now;
    if (!tracking) {
      tracking=true;
      canTap=!settling;
      settling=dragging=false;
      startX=x; startY=y; initial=position;
      pressed=canTap && drawer && position>=travel ? hit(x,y,position,items) : -1;
    }
    const int dx=x-startX, dy=y-startY;
    if (pressed>=0 && hit(x,y,position,items)!=pressed) pressed=-1;
    if (dx*dx+dy*dy>12*12) {
      canTap=false;
      pressed=-1;
    }
    if (drawer && (dragging || (abs(dy)>12 && abs(dy)>abs(dx)))) {
      dragging=true;
      // A scroll starting below the first row cannot also dismiss the drawer.
      position=std::max(initial>travel ? travel : 0,clamp(initial-dy,limit(items)));
    }
    return -1;
  }
  if (!tracking) return -1;
  tracking=false;
  tap=canTap;
  const int released=pressed;
  pressed=-1;
  if (drawer && position<travel) {
    const int threshold=initial==0 ? 145 : initial>=travel ? travel-145 : travel/2;
    settle(now,position>=threshold ? travel : 0);
  } else if (drawer && position>travel) {
    settle(now,std::min(limit(items),travel+((position-travel+pitch/2)/pitch)*pitch));
  }
  if (released>=0 && released<count && apps[released].page==Home) settle(now,0);
  return released;
}

void Ring::paint(uint16_t *pixels) const {
  if (fill>=0) edge::paint(pixels,nav::side,fill);
}

void render(uint16_t *pixels,const HomeData &data,const Motion &motion,Ring ring) {
  memset(pixels,0,nav::frameBytes);
  if (motion.position<travel) drawHome(pixels,data,motion.position);
  if (motion.position>0)
    for (int i=0; i<count; ++i) tile(pixels,i,motion.position,motion.pressed==i);
  // Clip moving content before painting the stationary annulus.
  for (int y=0;y<466;++y) {
    float dy=y-232.5f;
    int margin=int(ceilf(232.5f-sqrtf(std::max(0.f,radius*radius-dy*dy))));
    uint16_t *rowPixels=pixels+y*466;
    memset(rowPixels,0,margin*2);
    memset(rowPixels+466-margin,0,margin*2);
  }
  ring.paint(pixels);
}
} // namespace shell
#endif
