#include "../keychain_os/approach.h"
#include "../keychain_os/shell.h"
#include "../keychain_os/perimeter.h"
#include <cassert>
#include <cmath>

constexpr const char *nearTurn = "turn-left|150 ft|Example Way";
constexpr const char *continuation = "turn-left|~|Example Way";
static uint16_t frame[466*466];

int main() {
  nav::Approach a;
  auto view = [&](const char *text, uint32_t rev, uint32_t time,
                  uint32_t art = 4, uint32_t epoch = 1) {
    auto v = nav::present(true, text, false, 720);
    a.update(v, epoch, rev, art, time);
    return v;
  };
  auto inactive = [](nav::View v) { return shell::mirror(v).fill < 0; };
  assert(inactive(view(continuation,1,0)));
  auto valid = view(nearTurn,2,100);
  auto held = view(continuation,3,1100);
  assert(!held.distance.valid() && !held.distance.number[0]);
  assert(shell::mirror(held)==shell::mirror(valid));
  assert(held==view(continuation,4,4100));
  auto fading = view(continuation,4,5100);
  assert(fading.opacity==128 && fading.distance.fraction==held.distance.fraction);
  assert(fading==view(continuation,4,5149));
  assert(!(shell::mirror(held)==shell::mirror(fading)));
  assert(nav::render(frame,fading));
  auto north = frame[233];
  assert(north!=edge::track && north!=edge::ice);
  for (Page page : {Home,Music,Settings,Navigation}) {
    for (int shift : {0,120,466,-120,-466}) {
      shell::Motion m;
      m.position=shift;
      assert(nav::render(frame,fading));
      shell::render(frame,page,{},m,shell::mirror(fading),{});
      assert(frame[233]==north);
    }
  }
  assert(inactive(view(continuation,5,6100)));
  assert(inactive(view(continuation,6,6200)));
  for (const char *changed : {"turn-right|~|Example Way","turn-left|~|Other Way",
        "turn-left||Example Way","turn-left|bad|Example Way","end||",""}) {
    view(nearTurn,10,100);
    assert(inactive(view(changed,11,200)));
    assert(inactive(view(continuation,12,300)));
  }
  view(nearTurn,20,0);
  assert(inactive(view(continuation,21,100,5)));
  view(nearTurn,22,0);
  assert(inactive(view(continuation,23,100,4,2)));
  view(nearTurn,24,0);
  assert(inactive(view(continuation,26,100)));
  view(nearTurn,27,0);
  assert(inactive(view(continuation,28,5001)));
  view(nearTurn,29,0);
  auto offline=nav::present(false,"",true,0);
  a.update(offline,1,29,4,10);
  assert(inactive(view(continuation,30,100)));
  view("turn-left|250 ft|Example Way",31,0);
  assert(inactive(view(continuation,32,100)));
  view("turn-left|200 ft|Example Way",33,0xfffffff0u);
  assert(!inactive(view(continuation,34,100)));
  auto retreat=view("turn-left|450 ft|Example Way",35,200);
  assert(retreat.distance.valid() && fabs(retreat.distance.fraction-.55f)<1e-5 && retreat.opacity==255);
  view("roundabout|150 ft|1st exit",36,0);
  assert(inactive(view("roundabout|~|1st exit",37,100)));
  view("turn-left|50 m|Example Way",38,100);
  assert(!inactive(view(continuation,39,500)));
  assert(inactive(view(continuation,40,600,0)));
}
