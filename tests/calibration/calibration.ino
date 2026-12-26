// Isolated parked display test. Build from a private copy with the files
// listed in keychain_os/README.md. Never include in the daily sketch.
#include "board.h"
#include "appearance.h"
#include "frame.h"
#include "navigation.h"
#include <esp_heap_caps.h>

static uint16_t *pixels;
static appearance::Brightness light;
static LiveData sample;
static nav::View previous;
static uint32_t started;
static bool playing;
static int step;

static void menu() {
  playing = false;
  sample.clearPrivate();
  previous = {};
  screen.fillScreen(0);
  screen.setTextColor(0xffff);
  screen.setTextSize(3);
  screen.setCursor(107, 115);
  screen.print("PRACTICE ONLY");
  screen.setTextSize(2);
  screen.setCursor(103, 160);
  screen.print("Parked test / no phone");
  screen.setTextSize(4);
  screen.setCursor(100, 210);
  screen.print("-");
  screen.setCursor(193, 210);
  screen.printf("%3u", light.value());
  screen.setCursor(342, 210);
  screen.print("+");
  screen.setTextSize(3);
  screen.setCursor(125, 315);
  screen.print("Tap to start");
}

void setup() {
  if (!beginBoard()) return;
  pixels = static_cast<uint16_t *>(heap_caps_malloc(nav::frameBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!pixels) {
    screen.fillScreen(0);
    screen.setTextColor(0xffff);
    screen.setTextSize(2);
    screen.setCursor(110, 225);
    screen.print("Practice unavailable");
    return;
  }
  menu();
}

void loop() {
  delay(20);
  if (!pixels) return;
  int x, y;
  const bool tap = touchDown(x, y);
  const uint32_t now = millis();
  if (!playing) {
    if (!tap) return;
    if (light.step(x, y, now)) {
      screen.setBrightness(light.value()); // temporary, no preference writes
      menu();
    }
    if (y < 285 || y > 390 || x < 90 || x > 376) return;
    playing = true;
    started = now;
    step = -1;
  }
  const int nextStep = int((now - started) / 2500);
  if (step == nextStep) return;
  step = nextStep;
  const char *const frames[] = {
    "Nturn-right|1200 ft|PRACTICE North Arbor Heights Parkway East",
    "Nturn-right|1000 ft|PRACTICE North Arbor Heights Parkway East",
    "Nturn-right|750 ft|PRACTICE North Arbor Heights Parkway East",
    "Mplay|Fictional Track|Practice",
    "Nturn-right|500 ft|PRACTICE North Arbor Heights Parkway East",
    "Nturn-right|200 ft|PRACTICE North Arbor Heights Parkway East",
    "Nturn-right|50 ft|PRACTICE North Arbor Heights Parkway East",
    "Nturn-right|600 ft|PRACTICE North Arbor Heights Parkway East",
    "Nslight-left|125 ft|PRACTICE Exit 28B for I-480 North toward Willow Springs West",
    "Nstraight||PRACTICE Copper Valley Road",
  };
  if (step >= int(sizeof(frames) / sizeof(*frames))) { menu(); return; }
  const char *s = frames[step];
  if (!sample.apply(reinterpret_cast<const uint8_t *>(s), strlen(s), now)) { menu(); return; }
  const auto current = nav::present(true, sample.navigation, false, -1);
  if (current == previous) return;
  if (nav::render(pixels, current)) {
    screen.draw16bitRGBBitmap(0, 0, pixels, nav::side, nav::side);
    previous = current;
    memset(pixels, 0, nav::frameBytes);
  }
}
