#ifndef KEYCHAIN_M7_SHELL
#include "shell.h"
#include "type.h"
#include "appearance.h"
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
    face::center(p,face::labelFont,valid ? data.date : "Set time in Settings",341-shift,quiet);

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

void tile(uint16_t *p, int index, int offset, int scroll, bool pressed, const Tile *apps) {
  const int x=column(index)-scroll, y=row(index)+travel-offset-22;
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

int hit(int x,int y,int scroll,int items) {
  if (!inside(x,y)) return -1;
  for (int i=0;i<items;++i)
    if (abs(x+scroll-column(i))<86 && abs(y-row(i))<80) return i;
  return -1;
}

void Motion::settle(uint32_t now,int destination) {
  from=paging ? offset : axis==Horizontal ? scroll : position;
  target=destination;
  began=now;
  animating=from!=target;
}

void Motion::advance(uint32_t now) {
  if (!animating) return;
  const uint32_t elapsed=now-began;
  const float t=elapsed>=180 ? 0.f : 1.f-elapsed/180.f;
  int &value=paging ? offset : axis==Horizontal ? scroll : position;
  value=target+int((from-target)*t*t*t);
  animating=elapsed<180;
}

void Motion::show(int destination,uint32_t now,bool block) {
  blocked=block || tracking || blocked;
  tracking=tap=paging=false;
  pressed=-1;
  offset=0;
  axis=Vertical;
  // Replace an opposite surface without sliding through a second overlay.
  if (position*destination<0) position=0;
  settle(now,destination);
}

int Motion::sample(uint32_t now,int contact,int px,int py,Route route,int items) {
  tap=false;
  advance(now);
  if (contact<0 || (tracking && now-last>250)) {
    if (tracking) {
      if (paging) settle(now,0);
      else if (axis==Vertical) settle(now,origin);
    }
    tracking=false;
    pressed=-1;
    blocked=true;
  }
  if (blocked) { if (!contact) blocked=false; return -1; }
  if (contact) {
    if (!tracking) {
      if (animating) {
        // A braking touch on the free strip consumes the entire contact.
        if (axis==Horizontal && !paging) animating=false;
        blocked=true;
        return -1;
      }
      tracking=true;
      paging=false;
      axis=Pending;
      origin=position;
      initial=prior=scroll;
      coast=0;
      startX=px; startY=py;
      pressed=origin==travel ? hit(px,py,scroll,items) : -1;
    }
    x=px; y=py;
    int dx=x-startX, dy=y-startY;
    if (pressed>=0 && hit(x,y,scroll,items)!=pressed) pressed=-1;
    if (axis==Pending && dx*dx+dy*dy>144) {
      pressed=-1;
      axis=Ignore;
      if (route!=Route::Modal) {
        if (abs(dx)>=abs(dy)) {
          paging=!origin && route==Route::Categories;
          if (origin==travel || paging) axis=Horizontal;
        } else if (origin || (startY>=390 && dy<0) || (startY<=76 && dy>0)) {
          axis=Vertical;
        }
      }
    }
    if (axis==Vertical) {
      bool drawer=origin ? origin>0 : startY>=390;
      position=drawer ? clamp(origin-dy,travel) : -clamp(dy-origin,travel);
    }
    if (axis==Horizontal) {
      if (paging) offset=std::max(category==4 ? 0 : -travel,
                                  std::min(category==0 ? 0 : travel,dx));
      else {
        scroll=clamp(initial-dx,limit(items));
        int elapsed=int(now-last);
        coast=elapsed>0 && elapsed<=90 ?
          std::max(-145,std::min(145,(scroll-prior)*60/elapsed)) : 0;
        prior=scroll;
      }
    }
    last=now;
    return -1;
  }
  if (!tracking) return -1;
  tracking=false;
  tap=axis==Pending && inside(startX,startY) && inside(x,y);
  int picked=tap ? pressed : -1;
  pressed=-1;
  if (axis==Vertical) {
    bool commit=abs(position-origin)>=145;
    settle(now,!commit ? origin : origin ? 0 : position>0 ? travel : -travel);
  } else if (paging) {
    if (abs(offset)>=110) {
      int step=offset<0 ? 1 : -1;
      category+=step;
      offset+=step*travel;
    }
    settle(now,0);
  } else if (axis==Horizontal) {
    settle(now,clamp(scroll+(now-last<=90 ? coast : 0),limit(items)));
  }
  return picked;
}

void Ring::paint(uint16_t *pixels) const {
  if (fill>=0) edge::paint(pixels,nav::side,fill,0,opacity);
}

namespace {
constexpr uint16_t plate=edge::rgb(21,39,51), danger=edge::rgb(255,138,116);

struct Layout {
  uint16_t *p;
  int dx, dy;
  void text(int x,int y,const char *s,uint16_t color=white,bool small=false) const {
    const auto &font=small ? face::detailFont : face::labelFont;
    face::text(p,font,s,dx+x-face::width(font,s)/2,dy+y,color);
  }
  void pill(int x,int y,int width,const char *s,uint16_t ink=edge::ice) const {
    stroke(p,x+dx-width/2+28,y+dy,x+dx+width/2-28,y+dy,28,plate);
    text(x,y+10,s,ink);
  }
  void light(const Panel &v) const {
    char number[]="Level 1";
    number[6]+=v.level;
    pill(116,182,78,"-");
    text(233,193,number);
    pill(350,182,78,"+");
    for (int i=0;i<6;i++) {
      int x=83+i*60+dx;
      stroke(p,x,252+dy,x,263+dy,24,i<=v.level ? edge::ice : plate);
      if (i==v.level) stroke(p,x,258+dy,x,258+dy,6,0);
    }
  }
  void quick(const HomeData &h,const Panel &v) const {
    char status[36];
    const char *link=v.linked ? "Connected" : v.enrolling ? "Pairing" : "Offline";
    if (h.battery>=0) snprintf(status,sizeof status,"%s   /   ~%d%%",link,h.battery);
    else snprintf(status,sizeof status,"%s   /   Battery --",link);
    text(233,79,status,quiet,true);
    text(233,130,v.failed ? "Unsaved" : "Brightness",v.failed ? danger : white);
    light(v);
    pill(233,348,208,"Settings");
  }
  void settings(int n,const HomeData &h,const Panel &v) const {
    const char *titles[]={"Display","Bluetooth","Date & Time","Controls","About"};
    text(233,97,titles[n],edge::ice);
    switch (n) {
    case 0:
      light(v);
      text(233,345,v.failed ? "Unsaved" : "Brightness",v.failed ? danger : quiet);
      break;
    case 1:
      text(233,176,v.linked ? "Connected" : v.enrolling ? "Pairing" : "Offline");
      text(233,229,v.enrolled ? "Phone enrolled" : "No phone enrolled",quiet,true);
      pill(233,phoneEntry.y,246,v.enrolled ? "Forget phone" : "Pair phone");
      break;
    case 2: {
      char value[8]="--:--";
      if (h.minute>=0) snprintf(value,sizeof value,"%02d:%02d",h.minute/60,h.minute%60);
      text(233,172,value);
      text(233,225,"Phone sync on connect",quiet,true);
      pill(233,307,198,"Set time");
      break;
    }
    case 3:
      text(233,163,"Hold A   /   Launcher");
      text(233,212,"B   /   Next track");
      text(233,258,"A+B   /   Favorites");
      pill(233,326,210,"More");
      break;
    case 4:
      text(233,187,"Keychain OS");
      text(233,240,"Stage D2",edge::ice);
      text(233,313,"StopWatch C152",quiet,true);
      break;
    }
    for (int i=0;i<5;i++) {
      int x=dx+233+(i-2)*26;
      stroke(p,x,dy+392,x,dy+392,i==n ? 6 : 4,i==n ? edge::ice : quiet);
    }
  }
  void dialog(const Panel &v) const {
    if (v.dialog==Dialog::Guide) {
      text(233,76,"Controls",edge::ice);
      const char *lines[]={"Double B   /   Previous","Hold B   /   Play or pause",
        "Hold A+B   /   Quick Settings","Hold for 2 seconds, release",
        "Swipe in from top or bottom","Tap low to swap Nav / Media"};
      for (int i=0;i<6;i++) text(233,126+39*i,lines[i],i==3 ? edge::ice : white,true);
      pill(233,371,160,"Back");
      return;
    }
    if (v.dialog==Dialog::Clock) {
      text(233,86,"Local time",edge::ice);
      for (int i=0;i<2;i++) {
        int x=159+148*i;
        char digits[6];
        snprintf(digits,sizeof digits,"%02d",i ? v.minute : v.hour);
        pill(x,141,100,"+");
        text(x,222,digits);
        pill(x,275,100,"-");
      }
      text(233,222,":",edge::ice);
      pill(157,353,140,"Cancel",quiet);
      pill(309,353,140,"Save");
      return;
    }
    if (v.enrolling) {
      text(233,129,"Pairing",edge::ice);
      text(233,208,"Use Drive Assistant");
      text(233,255,"Open for up to 60 s",quiet,true);
      pill(233,340,180,"Cancel",quiet);
      return;
    }
    const bool forget=v.dialog==Dialog::Confirm;
    text(233,124,forget ? "Forget phone?" : "Pair phone?",forget ? danger : edge::ice);
    text(233,192,forget ? "Removes the bond" : "Allow enrollment");
    text(233,237,forget ? "Pair again to reconnect" : "for 60 seconds",quiet,true);
    pill(233,302,190,"Cancel",quiet);
    pill(233,phoneConfirm.y,178,forget ? "Forget" : "Start",forget ? danger : edge::ice);
  }
};

void clip(uint16_t *pixels) {
  for (int y=0;y<466;++y) {
    float dy=y-232.5f;
    int margin=int(ceilf(232.5f-sqrtf(std::max(0.f,radius*radius-dy*dy))));
    uint16_t *line=pixels+y*466;
    memset(line,0,margin*2);
    memset(line+466-margin,0,margin*2);
  }
}
} // namespace

void render(uint16_t *p,Page page,const HomeData &h,const Motion &m,
            Ring ring,const Panel &v,const Tile *tiles,int items) {
  int shift=m.position;
  if (page==Home || page==Settings || abs(shift)==travel) memset(p,0,nav::frameBytes);
  if (abs(shift)<travel) {
    if (page==Home) drawHome(p,h,shift);
    else if (page==Settings) {
      if (v.dialog!=Dialog::None) Layout{p,0,0}.dialog(v);
      else for (int n=0;n<5;n++) {
        int x=(n-m.category)*travel+m.offset;
        if (abs(x)<travel) Layout{p,x,-shift}.settings(n,h,v);
      }
    } else if (shift) {
      // Strip any old perimeter, then slide live app content in place.
      clip(p);
      int src=std::max(0,shift)*travel, dst=std::max(0,-shift)*travel;
      int size=(travel-abs(shift))*travel;
      memmove(p+dst,p+src,size*2);
      memset(p+(shift>0 ? size : 0),0,abs(shift)*travel*2);
    } else if (page==Navigation && !v.feedback) return;
  }
  if (shift>0)
    for (int i=0;i<items;i++) tile(p,i,shift,m.scroll,m.pressed==i,tiles);
  if (shift<0) Layout{p,0,-travel-shift}.quick(h,v);
  if (v.feedback) {
    for (int i=0;i<v.feedback;i++) {
      int x=233+26*i-13*(v.feedback-1);
      stroke(p,x,42,x,42,8,v.feedback==1 ? edge::ice : edge::amber);
    }
    if (page==Navigation && !shift) return;
  }
  // Let stationary Media bleed to the bezel when the system edge is idle.
  // Drawer and Quick Settings transitions still use their original clipping.
  if (page!=Music || shift || ring.fill>=0) clip(p);
  ring.paint(p);
}
} // namespace shell
#endif
