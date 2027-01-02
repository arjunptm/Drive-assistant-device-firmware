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
#include "media.h"
static keys::Recognizer buttons;
static shell::Panel panelState;
static Page favorite=Navigation;
static uint32_t lastActivity, dialogAt;
static bool pairingStarted, confirmationReady;
static uint16_t *pixels;
static appearance::Brightness brightness;
static bool awaitingFresh, forceRefresh;
static bool panelReady;

// The sole surface is reusable only while it is the currently visible,
// stationary Media frame. Never retain hidden pixels or a second full plate.
static uint32_t displayedControls;
static struct {
  media::View view;
  media::Tile tile;
  media::Clock clock;
  media::TimePixels painted;
  uint32_t version, tick;
  bool loaded, intact;
} scene;

static void discardMedia() {
  if (scene.intact) memset(pixels,0,nav::frameBytes);
  if (scene.loaded) {
    scene.view={};
    memset(&scene.tile,0,sizeof(scene.tile));
    scene.clock.reset(0);
    scene.intact=scene.loaded=false;
  }
  displayedControls=0;
}

static void fault(const char *message) {
  screen.fillScreen(0);
  screen.setTextColor(0xffff);
  screen.setTextSize(2);
  screen.setCursor(82,190);
  screen.print(message);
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
  if (!musicVisible) discardMedia();
  const bool stationary=musicVisible && !motion.position && !panelState.feedback;
  // Active system rings overwrite their own band in full. When guidance
  // goes away, restore the full-bleed plate instead of leaving an old arc.
  const bool edgeChanged=!(ring==previousRing);
  const bool edgeOnly=edgeChanged && stationary && scene.intact &&
                      ring.fill>=0 && previousRing.fill>=0;
  force |= (edgeChanged && !edgeOnly) || lastPosition!=motion.position ||
           lastPressed!=motion.pressed || lastOffset!=motion.offset || lastScroll!=motion.scroll;
  if ((visible && page==Home) || quick) force |= lastBattery!=battery;
  if (visible && (page==Home || (settings && motion.category==2))) force |= current!=lastMinute;
  if (quick || (settings && motion.category==1))
    force |= panelState.linked!=v.connected || panelState.enrolling!=v.enrolling ||
             panelState.enrolled!=v.enrolled;
  if (navVisible) force |= !(next==previous) || v.artId!=art || v.linkEpoch!=epoch;
  bool timeChanged=false, numbers=false;
  media::TimePixels timing;
  if (musicVisible) {
    if (!scene.loaded || v.mediaVersion!=scene.version || panelState.linked!=v.connected) {
      auto prior=scene.view;
      if (!copyMedia(v,scene.view,scene.tile,scene.clock)) {
        discardMedia();
        forceRefresh=true;
        return;
      }
      auto &item=scene.view;
      force |= !scene.loaded || panelState.linked!=v.connected || displayedControls!=v.controlVersion ||
               item.state!=prior.state || item.enabled!=prior.enabled ||
               !(item.owner==prior.owner) || strcmp(item.title,prior.title) ||
               strcmp(item.artist,prior.artist) || item.expected!=prior.expected ||
               item.received!=prior.received || item.tile!=prior.tile;
      scene.loaded=true;
      scene.version=v.mediaVersion;
    }
    scene.view.time=scene.clock.read(now);
    timing=media::TimePixels(scene.view.time);
    if (!force && stationary && scene.intact && timing.changed(scene.painted) &&
        now-scene.tick>=33) {
      timeChanged=true;
      numbers=timing.digitsChanged(scene.painted);
    }
  }
  if (!force && !timeChanged && !edgeOnly) return;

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
    if (force) media::render(pixels,scene.view);
    else {
      if (timeChanged) media::redrawTime(pixels,scene.view,numbers);
      if (edgeOnly) ring.paint(pixels);
    }
  }
  // Both timing regions are inside the system's untouched inner radius.
  if (force) shell::render(pixels,page,{current,battery},motion,ring,panelState);
  // Never publish superseded artwork, mirrored progress or media.
  const auto latest=snapshot();
  if (latest.linkEpoch!=v.linkEpoch || latest.connected!=v.connected ||
      latest.artId!=v.artId || latest.navRevision!=v.navRevision ||
      strcmp(latest.navigation,v.navigation) || (musicVisible && latest.mediaVersion!=v.mediaVersion)) {
    // A discarded composition cannot confirm a last visible position.
    approach.reset();
    discardMedia();
    forceRefresh=true;
  } else {
    screen.draw16bitRGBBitmap(0,0,pixels,nav::side,nav::side);
    if (navVisible) { previous=next; art=v.artId; epoch=v.linkEpoch; }
    if (musicVisible) {
      if (force || timeChanged) {
        scene.painted=timing;
        scene.tick=now;
      }
      scene.intact=stationary;
      displayedControls=v.controlVersion;
    }
    previousRing=ring;
    lastPosition=motion.position;
    lastPressed=motion.pressed;
    lastOffset=motion.offset;
    lastScroll=motion.scroll;
    lastMinute=current;
    lastBattery=battery;
  }
  if (!scene.intact) memset(pixels,0,nav::frameBytes);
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
  if (!startLink()) { fault("BLE unavailable"); panelReady = false; return; }

  Serial.printf("Ready, free heap %u\n", ESP.getFreeHeap());
}

void loop() {
  using keys::Event;
  using shell::Dialog;
  delay(motion.moving() || buttons.busy() ? 5 : 16);
  if (!panelReady) return;
  uint32_t now=millis();
  const bool blue=digitalRead(1)==LOW;
  bool firstBlue=blue && !buttons.b.raw && buttons.active==0 &&
      (buttons.pending!=2 || now-buttons.released>=280);
  Event action=buttons.sample(now,digitalRead(2)==LOW,blue);
  int x=0,y=0;
  int contact=touchSample(x,y);
  static uint32_t sampledAt;
  if ((page==Home || motion.position<0) && !contact && !motion.moving() && now-sampledAt>=20000) {
    sampledAt=now;
    battery=shell::estimate(batteryMillivolts());
  }
  LinkView v=snapshot();
  now=millis();
  static media::PressTarget physical,touch;
  uint32_t targetVersion=page==Music && motion.position==0 &&
      displayedControls!=v.controlVersion ? 0 : v.controlVersion;
  if (contact>0 && !motion.touching()) touch.begin(targetVersion);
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
  if ((action==Event::Next || action==Event::Previous || action==Event::Playback) &&
      physical.finish(v.controlVersion))
    sendControl(action==Event::Next ? 'N' : action==Event::Previous ? 'V' : 'P',v.controlVersion);
  // Resolve a previous pending single before arming a new raw press.
  if (firstBlue) physical.begin(targetVersion);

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
      else if (page==Navigation && motion.startY>315 && motion.y>315)
        selectApp(Music);
      else if (page==Music) {
        char key=media::tap(media::Layout::C,motion.startX,motion.startY,
                            motion.x,motion.y,v.mediaEnabled);
        if (key=='S') selectApp(Navigation);
        else if (key && touch.finish(v.controlVersion)) sendControl(key,v.controlVersion);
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
