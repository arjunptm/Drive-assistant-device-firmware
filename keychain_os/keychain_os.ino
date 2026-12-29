#include "board.h"
#if defined(KEYCHAIN_M7_SHELL)
#include <esp_ota_ops.h>
#include <esp_system.h>

// Let the shell confirm a pending selection after board initialization and a home draw.
extern "C" bool verifyRollbackLater() { return true; }

static bool shellReady;
static constexpr uint8_t bluePin = 1;

static void home(const char *status) {
  screen.fillScreen(0);
  screen.drawCircle(233, 233, 210, 0x2468);
  screen.setTextColor(0xffff);
  screen.setTextSize(4);
  screen.setCursor(101, 170);
  screen.print("Keychain OS");
  screen.setTextSize(2);
  screen.setCursor(101, 245);
  screen.print("Hold blue for MiniNav");
  screen.setCursor(101, 280);
  screen.print(status);
}

void setup() {
  Serial.begin(115200);
  esp_ota_img_states_t state;
  const bool pending = esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK &&
                       state == ESP_OTA_IMG_PENDING_VERIFY;
  if (!beginBoard()) {
    Serial.println("Keychain OS board initialization failed");
    if (pending && esp_ota_check_rollback_is_possible()) esp_ota_mark_app_invalid_rollback_and_reboot();
    return;
  }
  home("");
  if (pending) {
    ESP_ERROR_CHECK(esp_ota_mark_app_valid_cancel_rollback());
  }
  Serial.println("Keychain OS shell ready");
  shellReady = true;
}

void loop() {
  delay(20);
  if (!shellReady) return;
  static bool raw, stable, armed;
  static uint32_t changed, pressed;
  const uint32_t now = millis();
  const bool down = digitalRead(bluePin) == LOW;
  if (down != raw) { raw = down; changed = now; }
  if (now - changed < 30) return;
  if (!armed) {
    armed = !raw;
    return;
  }
  if (stable == raw) return;
  stable = raw;
  if (stable) {
    pressed = now;
    return;
  }
  if (now - pressed < 2000) return;
  const auto *running = esp_ota_get_running_partition();
  const auto *target = esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                                ESP_PARTITION_SUBTYPE_APP_OTA_1, "mininav");
  const auto result = running && running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0 &&
                      target ? esp_ota_set_boot_partition(target) : ESP_ERR_NOT_FOUND;
  if (result != ESP_OK) {
    Serial.printf("MiniNav switch rejected: %s\n", esp_err_to_name(result));
    home("Switch failed");
    return;
  }
  Serial.println("Owner selected MiniNav");
  esp_restart();
}

#else
#include "link.h"
#include "navigation.h"
#include "artwork.h"
#include "appearance.h"
#include <Preferences.h>
#include <esp_heap_caps.h>

#include "shell.h"
static shell::Motion motion;
static int battery = -1;
static Page page = Home;
static bool confirmingForget;
static bool editingClock;
static unsigned editHours, editMinutes;
static uint16_t *pixels;
static appearance::Brightness brightness;
static bool awaitingFresh, forceRefresh;
static bool panelReady;

struct Button {
  uint8_t pin;
  bool last = false, stable = false;
  uint32_t changed = 0, pressed = 0;
  int release(uint32_t now) {
    bool down = digitalRead(pin) == LOW;
    if (down != last) { last = down; changed = now; }
    if (now - changed < 30 || stable == last) return 0;
    stable = last;
    if (stable) { pressed = now; return 0; }
    return now - pressed >= 1000 ? 2 : 1;
  }
};
static Button yellow{2}, blue{1};

// Preserve the classic app layouts while sharing the single RGB565 surface.
struct PageCanvas : Arduino_GFX {
  PageCanvas() : Arduino_GFX(nav::side, nav::side) {}
  bool begin(int32_t) override { return true; }
  void writePixelPreclipped(int16_t x, int16_t y, uint16_t color) override {
    pixels[y * nav::side + x] = color;
  }
};
static PageCanvas canvas;
static void fault(const char *message) {
  screen.fillScreen(0);
  screen.setTextColor(0xffff);
  screen.setTextSize(2);
  screen.setCursor(82,190);
  screen.print(message);
}

static void label(int y, const char *text, uint8_t size = 2) {
  canvas.setTextSize(size);
  canvas.setCursor(82, y);
  canvas.print(text);
}
static void musicFields(const char *value) {
  String text(value);
  canvas.setTextWrap(false);
  for (int i = 0; i < 3; i++) {
    int cut = text.indexOf('|');
    String field = cut < 0 ? text : text.substring(0, cut);
    if (field.length() > 31) field = field.substring(0, 28) + "...";
    // 380 px fits inside the circle even at the top row. Classic cells are 6x8.
    for (int size = 3; size >= 2; --size) {
      canvas.setTextSize(size);
      int16_t x, y;
      uint16_t width, height;
      canvas.getTextBounds(field.c_str(), 0, 0, &x, &y, &width, &height);
      if (width > 380) continue;
      canvas.setCursor(233 - width / 2 - x, 176 + i * 40 - height / 2 - y);
      canvas.print(field);
      break;
    }
    if (cut < 0) break;
    text = text.substring(cut + 1);
  }
  canvas.setTextWrap(true);
}
static void drawPage(const LinkView &v) {
  canvas.setTextColor(0xffff);
  if (editingClock) {
    char time[8];
    snprintf(time, sizeof(time), "%02u:%02u", editHours, editMinutes);
    label(145, "Set local time"); label(192, time, 4);
    label(258, "A: hour  B: minute"); label(290, "Hold B: save");
    return;
  }
  const char *titles[] = {"Clock", "Directions", "Music", "Settings"};
  label(page == Settings ? 79 : 105, titles[page], 3);
  if (page == Music) {
    if (*v.media) musicFields(v.media); else label(195, "No active music");
    label(288, "<    Play/Pause    >");
  } else if (confirmingForget) {
    label(182, "Forget this phone?");
    label(230, "A: cancel   B: forget");
  } else {
    label(120, v.enrolling ? "Pairing window open" : v.enrolled ? "Phone enrolled" : "No enrolled phone");
    label(148, v.enrolled ? "Hold B: forget" : "B: pair for 60s");
    label(181, brightness.failed ? "Brightness (unsaved)" : "Brightness");
    char level[5];
    snprintf(level, sizeof(level), "%u", brightness.value());
    canvas.setTextSize(4);
    canvas.setCursor(100, 210); canvas.print("-");
    canvas.setCursor(233 - 12 * strlen(level), 210); canvas.print(level);
    canvas.setCursor(342, 210); canvas.print("+");
    if (v.trace.disconnect >= 0 || v.connected) {
      char line[48];
      snprintf(line, sizeof(line), "ENC:%d K:%d", v.trace.encryption, v.trace.keyBytes);
      label(256, line);
      snprintf(line, sizeof(line), "Sub:%d Clock:%d", v.trace.subscription, v.trace.clockWrite);
      label(279, line);
      snprintf(line, sizeof(line), "Stop:%s DC:%d", v.trace.stop, v.trace.disconnect);
      label(302, line);
    }
  }
  label(337, "A: next page");
}

static int minuteOfDay(const LinkView &v, uint32_t now) {
  return v.hasTime ? int((v.seconds + (now - v.clockAt) / 1000) % 86400 / 60) : -1;
}

static void saveBrightness() {
  Preferences prefs;
  if (prefs.begin("keychain-ui", false) && prefs.putUChar("light", brightness.value()) == 1)
    brightness.saved = brightness.index;
  else
    brightness.failed = true; // stay usable in RAM, retry only on the next adjustment
  prefs.end();
}

static void refresh(const LinkView &v, uint32_t now, bool force) {
  // Cache only what is visible. Never keep the other page's private payload.
  static nav::View previous;
  static uint32_t previousArt, previousEpoch;
  static char media[sizeof(v.media)]{};
  static int minute = -1;
  static shell::Ring previousRing;
  static int lastPosition=-1, lastPressed=-1, lastBattery=-1;
  static LinkTrace trace;
  static bool enrolled, enrolling, linked;
  const int current = minuteOfDay(v, now);
  static bool guiding;
  if (!v.connected && guiding) awaitingFresh = true;
  if (*v.navigation || !v.enrolled) awaitingFresh = false;
  const auto next = nav::present(v.connected, v.navigation, awaitingFresh, current);
  guiding = next.status == nav::Status::Guiding;
  if (page != Navigation && previous.status != nav::Status::Offline) previous = {};
  if (page != Music && *media) memset(media, 0, sizeof(media));

  if (page == Navigation) {
    if (!force && next == previous && v.artId == previousArt && v.linkEpoch == previousEpoch) return;
    previous = {};
    uint8_t *alpha = copyArtwork(v);
    if (v.artId && !alpha) { forceRefresh = true; return; }
    const bool rendered = nav::render(pixels, next, alpha);
    if (alpha) memset(alpha, 0, artwork::plane);
    if (rendered) {
      // The BLE task can clear guidance while composing. Recheck off-lock
      // before starting the synchronous transfer and discard obsolete work.
      const auto latest = snapshot();
      if (latest.linkEpoch == v.linkEpoch && latest.connected == v.connected && latest.artId == v.artId &&
          latest.navRevision == v.navRevision && !strcmp(latest.navigation, v.navigation)) {
        screen.draw16bitRGBBitmap(0, 0, pixels, nav::side, nav::side);
        previous = next;
        previousArt = v.artId;
        previousEpoch = v.linkEpoch;
      } else {
        forceRefresh = true;
      }
      memset(pixels, 0, nav::frameBytes);
    }
    return;
  }
  const auto ring = shell::mirror(next);
  force |= !(ring == previousRing);
  const bool inShell = !editingClock && (page == Home || page == Drawer);
  if (inShell) {
    const bool visible = motion.position < shell::travel;
    if (!force && motion.position == lastPosition && motion.pressed == lastPressed &&
        (!visible || (minute == current && battery == lastBattery))) return;
    lastPosition = motion.position;
    lastPressed = motion.pressed;
    minute = current;
    lastBattery = battery;
  } else if (page == Music) {
    if (!force && !strcmp(media, v.media)) return;
    memcpy(media, v.media, sizeof(media));
  } else if (editingClock) {
    if (!force) return;
  } else {
    const auto &t = v.trace;
    if (!force && (confirmingForget ||
        (enrolled == v.enrolled && enrolling == v.enrolling && linked == v.connected &&
         trace.disconnect == t.disconnect && trace.encryption == t.encryption &&
         trace.keyBytes == t.keyBytes && trace.subscription == t.subscription &&
         trace.clockWrite == t.clockWrite && trace.stop == t.stop))) return;
    trace = t;
    enrolled = v.enrolled;
    enrolling = v.enrolling;
    linked = v.connected;
  }
  if (inShell) {
    shell::render(pixels, {current,battery}, motion, ring);
  } else {
    memset(pixels, 0, nav::frameBytes);
    drawPage(v);
    ring.paint(pixels);
  }
  // Never publish a stale mirrored distance or a superseded track.
  const auto latest = snapshot();
  const auto newest = nav::present(latest.connected, latest.navigation, awaitingFresh, current);
  if (ring == shell::mirror(newest) &&
      (page != Music || (latest.linkEpoch == v.linkEpoch && !strcmp(latest.media,v.media)))) {
    screen.draw16bitRGBBitmap(0,0,pixels,nav::side,nav::side);
    previousRing = ring;
  } else forceRefresh = true;
  memset(pixels, 0, nav::frameBytes);
}

void setup() {
  Serial.begin(115200);
  panelReady = beginBoard();
  if (!panelReady) { Serial.println("Panel initialization failed"); return; }
  Preferences prefs;
  if (prefs.begin("keychain-ui", true)) {
    brightness.restore(prefs.getUChar("light", brightness.value()));
    prefs.end();
  }
  screen.setBrightness(brightness.value());
  pixels = static_cast<uint16_t *>(heap_caps_malloc(nav::frameBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!pixels) { fault("Display memory low"); panelReady = false; return; }
  battery = shell::estimate(batteryMillivolts());
  // Show the local home view before starting the independent phone link.
  LinkView initial{};
  refresh(initial, millis(), true);
  if (!startLink()) { fault("BLE unavailable"); panelReady = false; return; }

  Serial.printf("Ready, free heap %u\n", ESP.getFreeHeap());
}

void loop() {
  delay(motion.moving() ? 5 : 16); // scheduler yield, no animation wait
  if (!panelReady) return;
  uint32_t now = millis();
  int a = yellow.release(now), b = blue.release(now), x, y;
  static int touchX, touchY;
  const int contact = touchSample(x,y);
  if (contact > 0) { touchX=x; touchY=y; }
  static uint32_t sampledAt;
  if (page==Home && !contact && !motion.moving() && now-sampledAt>=20000) {
    sampledAt=now;
    battery=shell::estimate(batteryMillivolts());
  }
  LinkView v = snapshot();
  now = millis();
  bool changed = forceRefresh;
  forceRefresh = false;
  const bool inShell = page == Home || page == Drawer;
  const Page before = page;
  if (a || b || editingClock || confirmingForget) motion.reset(page,contact!=0);
  const int picked = motion.sample(now,contact,touchX,touchY,inShell);
  const bool tap = motion.tap && !inShell && !a && !b;
  x=touchX; y=touchY;
  if (editingClock) {
    changed |= a || b;
    if (a) editHours = (editHours + 1) % 24;
    if (b == 1) editMinutes = (editMinutes + 1) % 60;
    if (b == 2) { setClock(editHours * 3600 + editMinutes * 60); editingClock = false; }
  } else if (confirmingForget) {
    if (b) forgetPhone();
    if (a || b) { confirmingForget = false; changed = true; }
  } else if (a) {
    page = page == Drawer ? Navigation : static_cast<Page>((page + 1) % 4);
  } else if (tap && y > 315) {
    page = Drawer;
  } else if (picked >= 0 && shell::apps[picked].page != Home) {
    page = shell::apps[picked].page;
  } else if (page == Home && b) {
    changed = true;
    uint32_t t = v.hasTime ? (v.seconds + (now - v.clockAt) / 1000) % 86400 : 0;
    editHours = t / 3600; editMinutes = t / 60 % 60; editingClock = true;
  } else if (page == Settings && b) {
    if (v.enrolled && b == 2) { confirmingForget = true; changed = true; }
    else if (!v.enrolled) openEnrollment();
  } else if (page == Settings && tap && brightness.step(x, y, now)) {
    screen.setBrightness(brightness.value());
    changed = true;
  } else if (page == Music && (b || (tap && y > 245 && y < 315))) {
    sendControl(b || (x >= 165 && x <= 300) ? 'P' : x < 165 ? 'V' : 'N');
  }
  if (page != before) {
    motion.reset(page,contact!=0);
    changed=true;
  } else if (inShell && !motion.moving()) {
    page = motion.position >= shell::travel ? Drawer : Home;
  }
  if (brightness.due(now)) {
    saveBrightness();
    changed |= page == Settings && brightness.failed;
    v = snapshot();
    now = millis();
  }
  refresh(v, now, changed);
}
#endif
