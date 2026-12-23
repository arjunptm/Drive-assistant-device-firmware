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

enum Page { Home, Navigation, Music, Settings };
static Page page = Home;
static bool confirmingForget;
static bool editingClock;
static unsigned editHours, editMinutes;
static LinkView shown;
static uint32_t lastDraw;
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

static void label(int y, const char *text, uint8_t size = 2) {
  screen.setTextSize(size);
  screen.setCursor(82, y);
  screen.print(text);
}
static void fields(const char *value, bool navigation) {
  String text(value);
  screen.setTextWrap(false);
  for (int i = 0; i < 3; i++) {
    int cut = text.indexOf('|');
    String field = cut < 0 ? text : text.substring(0, cut);
    // 380 px fits inside the circle even at the top row. Classic cells are 6x8.
    if (field.length() > 31) field = field.substring(0, 28) + "...";
    for (int size = navigation && i == 1 ? 4 : 3; size >= 2; --size) {
      screen.setTextSize(size);
      int16_t x, y;
      uint16_t width, height;
      screen.getTextBounds(field.c_str(), 0, 0, &x, &y, &width, &height);
      if (width > 380) continue;
      screen.setCursor(233 - width / 2 - x, 176 + i * 40 - height / 2 - y);
      screen.print(field);
      break;
    }
    if (cut < 0) break;
    text = text.substring(cut + 1);
  }
  screen.setTextWrap(true);
}
static void draw(const LinkView &v, uint32_t now) {
  screen.fillScreen(0);
  screen.drawCircle(233, 233, 210, 0x2468);
  screen.setTextColor(0xffff);
  if (editingClock) {
    char time[8];
    snprintf(time, sizeof(time), "%02u:%02u", editHours, editMinutes);
    label(145, "Set local time"); label(192, time, 4);
    label(258, "A: hour  B: minute"); label(290, "Hold B: save");
    return;
  }
  const char *titles[] = {"Clock", "Directions", "Music", "Settings"};
  label(105, titles[page], 3);
  if (page == Home) {
    char clock[12] = "--:--";
    if (v.hasTime) {
      uint32_t seconds = (v.seconds + (now - v.clockAt) / 1000) % 86400;
      snprintf(clock, sizeof(clock), "%02u:%02u", (unsigned)(seconds / 3600), (unsigned)(seconds / 60 % 60));
    }
    label(190, clock, 5);
    label(260, v.connected ? "Phone connected" : "Phone offline");
    label(290, "B: set clock");
  } else if (page == Navigation) {
    if (*v.navigation) fields(v.navigation, true); else label(195, "No active direction");
  } else if (page == Music) {
    if (*v.media) fields(v.media, false); else label(195, "No active music");
    label(288, "<    Play/Pause    >");
  } else if (confirmingForget) {
    label(182, "Forget this phone?");
    label(230, "A: cancel   B: forget");
  } else {
    label(150, v.enrolling ? "Pairing window open" : v.enrolled ? "Phone enrolled" : "No enrolled phone");
    label(181, v.enrolled ? "Hold B: forget" : "B: pair for 60s");
    if (v.trace.disconnect >= 0 || v.connected) {
      char line[48];
      snprintf(line, sizeof(line), "ENC:%d K:%d", v.trace.encryption, v.trace.keyBytes);
      label(218, line);
      snprintf(line, sizeof(line), "Sub:%d Clock:%d", v.trace.subscription, v.trace.clockWrite);
      label(248, line);
      snprintf(line, sizeof(line), "Stop:%s DC:%d", v.trace.stop, v.trace.disconnect);
      label(278, line);
    }
  }
  label(337, "A: next page");
}

void setup() {
  Serial.begin(115200);
  panelReady = beginBoard();
  if (!panelReady) { Serial.println("Panel initialization failed"); return; }
  // Show the local home view before starting the independent phone link.
  LinkView initial{};
  draw(initial, millis());
  if (!startLink()) { label(190, "BLE unavailable"); panelReady = false; return; }
  shown = snapshot();
  draw(shown, millis());
  Serial.printf("Ready, free heap %u\n", ESP.getFreeHeap());
}

void loop() {
  delay(20);
  if (!panelReady) return;
  uint32_t now = millis();
  int a = yellow.release(now), b = blue.release(now), x, y;
  bool tap = touchDown(x, y);
  LinkView v = snapshot();
  if (editingClock) {
    if (a) editHours = (editHours + 1) % 24;
    if (b == 1) editMinutes = (editMinutes + 1) % 60;
    if (b == 2) { setClock(editHours * 3600 + editMinutes * 60); editingClock = false; }
  } else if (confirmingForget) {
    if (b) forgetPhone();
    if (a || b) confirmingForget = false;
  } else if (a || (tap && y > 315)) {
    page = static_cast<Page>((page + 1) % 4);
  } else if (page == Home && b) {
    uint32_t t = v.hasTime ? (v.seconds + (now - v.clockAt) / 1000) % 86400 : 0;
    editHours = t / 3600; editMinutes = t / 60 % 60; editingClock = true;
  } else if (page == Settings && b) {
    if (v.enrolled && b == 2) confirmingForget = true;
    else if (!v.enrolled) openEnrollment();
  } else if (page == Music && (b || (tap && y > 245 && y < 315))) {
    sendControl(b || (x >= 165 && x <= 300) ? 'P' : x < 165 ? 'V' : 'N');
  }
  if (a || b || tap || v.generation != shown.generation || now - lastDraw >= 60000) {
    shown = snapshot();
    draw(shown, now);
    lastDraw = now;
  }
}
#endif
