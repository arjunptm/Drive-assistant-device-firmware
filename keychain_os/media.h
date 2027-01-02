#pragma once
#include "media_state.h"

namespace media {
enum class State { Idle, Offline, Playing, Paused, Buffering };
struct Tile { uint16_t pixels[256]; };
struct View {
  State state=State::Idle;
  unsigned enabled=0;
  char title[86]{}, artist[86]{};
  Progress time{};
  Feedback feedback=Feedback::None;
  // Borrowed for one composition. Reject mismatched session/item or revision.
  Item owner{}, artOwner{};
  uint32_t expected=0, received=0;
  const Tile *tile=nullptr;
};
View legacy(bool connected,const char *payload);
void render(uint16_t *pixels,const View &view,Layout layout=Layout::C);
// Only for an intact stationary Media surface with unchanged scene and no overlays.
void redrawProgress(uint16_t *pixels,const View &view);
void redrawTime(uint16_t *pixels,const View &view,bool numbers);
} // namespace media
