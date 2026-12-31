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
#include "approach.h"
#include "artwork.h"
#include "appearance.h"
#include <Preferences.h>
#include <esp_heap_caps.h>

#include "shell.h"
static shell::Motion motion;
static int battery = -1;
static Page page = Home;
#include "buttons.h"
static keys::Recognizer buttons;
static shell::Panel panelState;
static Page favorite=Navigation;
static uint32_t lastActivity, dialogAt;
static bool pairingStarted, confirmationReady;
static uint16_t *pixels;
static appearance::Brightness brightness;
static bool awaitingFresh, forceRefresh;
static bool panelReady;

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
static void drawMusic(const LinkView &v) {
  canvas.setTextColor(0xffff);
#if KEYCHAIN_E1_HID
  label(105,v.hidReady ? "HID ready" : "HID off",3);
#else
  label(105,"Music",3);
#endif
  if (*v.media) musicFields(v.media); else label(195,"No active music");
  label(288,"<    Play/Pause    >");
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

static void refresh(const LinkView &v,uint32_t now,bool force) {
  static nav::View previous;
  static char media[sizeof(v.media)]{};
  static shell::Ring previousRing;
  static uint32_t art,epoch;
  static int lastPosition,lastPressed,lastOffset,lastScroll,lastMinute,lastBattery;
  static bool guiding;
  int current=minuteOfDay(v,now);
  if (!v.connected && guiding) awaitingFresh=true;
  if (*v.navigation || !v.enrolled) awaitingFresh=false;
  static nav::Approach approach;
  auto next=nav::present(v.connected,v.navigation,awaitingFresh,current);
  approach.update(next,v.linkEpoch,v.navRevision,v.artId,now);
  guiding=next.status==nav::Status::Guiding;
  auto ring=shell::mirror(next);
  bool visible=abs(motion.position)<shell::travel;
  bool navVisible=visible && page==Navigation, musicVisible=visible && page==Music;
  bool quick=motion.position<0;
  bool settings=visible && page==Settings;
  if (!navVisible) previous={};
  if (!musicVisible && *media) memset(media,0,sizeof(media));
  force |= !(ring==previousRing) || lastPosition!=motion.position ||
           lastPressed!=motion.pressed || lastOffset!=motion.offset || lastScroll!=motion.scroll;
  if ((visible && page==Home) || quick) force |= lastBattery!=battery;
  if (visible && (page==Home || (settings && motion.category==2))) force |= current!=lastMinute;
  if (quick || (settings && motion.category==1))
    force |= panelState.linked!=v.connected || panelState.enrolling!=v.enrolling ||
             panelState.enrolled!=v.enrolled;
  if (navVisible) force |= !(next==previous) || v.artId!=art || v.linkEpoch!=epoch;
#if KEYCHAIN_E1_HID
  static bool lastHidReady;
  if (musicVisible) force |= lastHidReady!=v.hidReady;
#endif
  if (musicVisible) force |= strcmp(media,v.media)!=0;
  if (!force) return;

  panelState.linked=v.connected;
  panelState.enrolled=v.enrolled;
  panelState.enrolling=v.enrolling;
  panelState.level=brightness.index;
  panelState.failed=brightness.failed;
  if (navVisible) {
    uint8_t *alpha=copyArtwork(v);
    if (v.artId && !alpha) { approach.reset(); forceRefresh=true; return; }
    nav::render(pixels,next,alpha);
    if (alpha) memset(alpha,0,artwork::plane);
  } else if (musicVisible) {
    memset(pixels,0,nav::frameBytes);
    drawMusic(v);
  }
  shell::render(pixels,page,{current,battery},motion,ring,panelState);
  // Never publish superseded artwork, mirrored progress or media.
  const auto latest=snapshot();
  if (latest.linkEpoch!=v.linkEpoch || latest.connected!=v.connected ||
      latest.artId!=v.artId || latest.navRevision!=v.navRevision ||
      strcmp(latest.navigation,v.navigation) || (musicVisible && strcmp(latest.media,v.media))) {
    // A discarded composition cannot confirm a last visible position.
    approach.reset();
    forceRefresh=true;
  } else {
    screen.draw16bitRGBBitmap(0,0,pixels,nav::side,nav::side);
    if (navVisible) { previous=next; art=v.artId; epoch=v.linkEpoch; }
#if KEYCHAIN_E1_HID
    if (musicVisible) lastHidReady=v.hidReady;
#endif
    if (musicVisible) memcpy(media,v.media,sizeof(media));
    previousRing=ring;
    lastPosition=motion.position;
    lastPressed=motion.pressed;
    lastOffset=motion.offset;
    lastScroll=motion.scroll;
    lastMinute=current;
    lastBattery=battery;
  }
  memset(pixels,0,nav::frameBytes);
}

static void selectApp(Page destination) {
  page=destination;
  if (page==Navigation || page==Music) favorite=page;
  motion=shell::Motion{};
}

// A valid tap must start and finish on the same target.
static bool target(int x,int y,int w,int h) {
  return abs(motion.startX-x)*2<w && abs(motion.startY-y)*2<h &&
         abs(motion.x-x)*2<w && abs(motion.y-y)*2<h;
}
static void adjust(uint32_t now) {
  int index=brightness.index;
  if (target(116,182,100,78)) --index;
  else if (target(350,182,100,78)) ++index;
  else for (int i=0;i<6;i++) if (target(83+60*i,258,60,74)) index=i;
  if (index<0 || index>=appearance::count || index==brightness.index) return;
  brightness.index=index;
  brightness.changed=now;
  brightness.failed=false;
  screen.setBrightness(brightness.value());
}

static void settingsTap(const LinkView &v,uint32_t now) {
  using shell::Dialog;
  auto &s=panelState;
  const auto tapped=[](shell::Target area) {
    return area.contains(motion.startX,motion.startY) && area.contains(motion.x,motion.y);
  };
  if (s.dialog==Dialog::Clock) {
    if (target(157,353,144,72)) s.dialog=Dialog::None;
    if (target(309,353,144,72)) {
      setClock(s.hour*3600+s.minute*60);
      s.dialog=Dialog::None;
    }
    for (int i=0;i<2;i++) {
      int x=159+148*i;
      int delta=target(x,141,120,78) ? 1 : target(x,275,120,78) ? -1 : 0;
      if (i) s.minute=(s.minute+60+delta)%60;
      else s.hour=(s.hour+24+delta)%24;
    }
  } else if (s.dialog==Dialog::Guide) {
    if (target(233,371,190,76)) s.dialog=Dialog::None;
  } else if (s.dialog!=Dialog::None) {
    if (v.enrolling) {
      if (target(233,340,194,76)) cancelEnrollment();
    } else if (target(233,302,208,70)) s.dialog=Dialog::None;
    else if (tapped(shell::phoneConfirm) && confirmationReady) {
      if (s.dialog==Dialog::Confirm && v.enrolled) {
        forgetPhone();
        s.dialog=Dialog::None;
      } else if (s.dialog==Dialog::Pair && !v.enrolled) openEnrollment();
    }
  } else if (motion.category==0) adjust(now);
  else if (motion.category==1 && tapped(shell::phoneEntry)) {
    s.dialog=v.enrolled ? Dialog::Confirm : Dialog::Pair;
    dialogAt=now;
    confirmationReady=false;
  } else if (motion.category==2 && target(233,307,222,80)) {
    int time=minuteOfDay(v,now);
    s.hour=time<0 ? 0 : time/60;
    s.minute=time<0 ? 0 : time%60;
    s.dialog=Dialog::Clock;
  } else if (motion.category==3 && target(233,326,222,80)) s.dialog=Dialog::Guide;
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
#if KEYCHAIN_E1_HID
  setHidBattery(battery);
#endif
  if (!startLink()) { fault("BLE unavailable"); panelReady = false; return; }

  Serial.printf("Ready, free heap %u\n", ESP.getFreeHeap());
}

void loop() {
  using keys::Event;
  using shell::Dialog;
  delay(motion.moving() || buttons.busy() ? 5 : 16);
  if (!panelReady) return;
  uint32_t now=millis();
  Event action=buttons.sample(now,digitalRead(2)==LOW,digitalRead(1)==LOW);
  int x=0,y=0;
  int contact=touchSample(x,y);
  static uint32_t sampledAt;
  if ((page==Home || motion.position<0) && !contact && !motion.moving() && now-sampledAt>=20000) {
    sampledAt=now;
    battery=shell::estimate(batteryMillivolts());
#if KEYCHAIN_E1_HID
    setHidBattery(battery);
#endif
  }
  LinkView v=snapshot();
  now=millis();
  bool changed=forceRefresh || panelState.feedback!=buttons.feedback;
  forceRefresh=false;
  panelState.feedback=buttons.feedback;
  auto &dialog=panelState.dialog;
  if (dialog==Dialog::Pair) {
    if (v.enrolling) pairingStarted=true;
    if (v.enrolled || (pairingStarted && !v.enrolling)) {
      pairingStarted=false;
      dialog=Dialog::None;
      motion.show(0,now,contact!=0);
      changed=true;
    }
  }
  bool modal=dialog!=Dialog::None;
  if (modal && !contact && !motion.touching() && now-dialogAt>=500) confirmationReady=true;
  if (contact>0 || motion.touching() || buttons.busy() || action!=Event::None) lastActivity=now;
  if (action==Event::Next || action==Event::Previous || action==Event::Playback)
    sendControl(action==Event::Next ? 'N' : action==Event::Previous ? 'V' : 'P');

  if (!modal && (action==Event::Favorite || action==Event::Quick || action==Event::Launcher)) {
    if (action==Event::Favorite) {
      selectApp(page==Navigation ? Music : page==Music ? Navigation : favorite);
      motion.show(0,now,contact!=0);
    } else motion.show(action==Event::Quick ? -shell::travel : shell::travel,now,contact!=0);
    changed=true;
  } else {
    auto route=modal ? shell::Route::Modal :
      page==Settings ? shell::Route::Categories : shell::Route::App;
    // Any concurrent physical input invalidates a tap, especially Forget.
    int picked=motion.sample(now,buttons.busy() || action!=Event::None ? -1 : contact,x,y,route);
    if (picked>=0 && picked<shell::count) {
      selectApp(shell::apps[picked].page);
      changed=true;
    } else if (motion.tap && motion.position<=0) {
      if (motion.position<0) {
        if (target(233,348,224,80)) selectApp(Settings);
        else adjust(now);
      } else if (page==Settings) settingsTap(v,now);
      else if ((page==Navigation || page==Music) && motion.startY>315 && motion.y>315)
        selectApp(page==Navigation ? Music : Navigation);
      else if (page==Music) {
        if (target(233,284,136,62)) sendControl('P');
        if (target(106,284,118,62)) sendControl('V');
        if (target(360,284,118,62)) sendControl('N');
      }
      changed=true;
    }
    if (motion.position==-shell::travel && !motion.touching() && !motion.moving() &&
        now-lastActivity>=5000) motion.show(0,now);
  }
  if (brightness.due(now)) {
    saveBrightness();
    changed |= brightness.failed;
    v=snapshot();
    now=millis();
  }
  refresh(v,now,changed);
}
#endif
