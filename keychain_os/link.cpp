#if !defined(KEYCHAIN_M7_SHELL)
#include "link.h"
#if KEYCHAIN_E1_HID
#include "consumer.h"
#endif
#include "artwork.h"
#include <esp_heap_caps.h>
#include <new>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <nimble/nimble/host/include/host/ble_hs.h>
#include <nimble/nimble/host/include/host/ble_sm.h>
#include <nimble/nimble/host/services/gap/include/services/gap/ble_svc_gap.h>
#include <nimble/nimble/host/services/gatt/include/services/gatt/ble_svc_gatt.h>
#include <nimble/porting/nimble/include/nimble/nimble_port.h>

static_assert(MYNEWT_VAL(BLE_SM_SC) && !MYNEWT_VAL(BLE_SM_LEGACY),
              "Build with the sketch build_opt.h for Secure Connections pairing");

namespace {

const ble_uuid128_t serviceId = BLE_UUID128_INIT(
    0x20,0x8a,0x29,0x73,0x9d,0x6c,0x99,0x91,0x28,0x4b,0x94,0x21,0xcb,0xc1,0xd6,0x87);
const ble_uuid128_t dataId = BLE_UUID128_INIT(
    0x20,0x8a,0x29,0x73,0x9d,0x6c,0x99,0x91,0x28,0x4b,0x94,0x21,0xcd,0xc1,0xd6,0x87);
const ble_uuid128_t controlId = BLE_UUID128_INIT(
    0x20,0x8a,0x29,0x73,0x9d,0x6c,0x99,0x91,0x28,0x4b,0x94,0x21,0xcf,0xc1,0xd6,0x87);
constexpr uint16_t noPeer = BLE_HS_CONN_HANDLE_NONE;
Preferences prefs;
ble_addr_t owner{};
bool ownerValid = false;
uint16_t peer = noPeer;
uint16_t controlHandle;
bool subscribed, closing;
uint32_t deadline;
LinkView state{}, published{};
portMUX_TYPE viewLock = portMUX_INITIALIZER_UNLOCKED;
ble_npl_event work;
ble_npl_callout expiry, idle;
enum Action { Open, CancelWindow, Forget, Control, SetClock };
struct Request { Action action; uint32_t generation; char command;
#if KEYCHAIN_E1_HID
  uint32_t posted;
#endif
};
QueueHandle_t requests;
artwork::Receiver *images;
uint8_t *uiAlpha;
SemaphoreHandle_t artLock;

void feedback(const uint8_t *bytes, size_t n) {
  // Called only inside an authenticated application write on the subscribed peer.
  if (subscribed && state.connected)
    if (auto *om = ble_hs_mbuf_from_flat(bytes, n))
      ble_gatts_notify_custom(peer, controlHandle, om);
}

void publish() {
  ++state.generation;
  portENTER_CRITICAL(&viewLock);
  published = state;
  portEXIT_CRITICAL(&viewLock);
}
bool windowOpen() {
  return state.enrolling && (int32_t)(deadline - millis()) > 0;
}
bool currentOwner(const ble_gap_conn_desc &d) {
  return state.enrolled && ownerValid && ble_addr_cmp(&owner, &d.peer_id_addr) == 0;
}
bool eligible(uint16_t handle, ble_gap_conn_desc &d) {
  if (closing || handle != peer || ble_gap_conn_find(handle, &d)) return false;
  return d.sec_state.encrypted && d.sec_state.bonded && d.sec_state.key_size == 16 &&
         (currentOwner(d) || (!state.enrolled && windowOpen()));
}
#if KEYCHAIN_E1_HID
void drop(uint16_t, const char *);
#include "consumer_gatt.h"
#endif
int acceptFrame(uint16_t, uint16_t, ble_gatt_access_ctxt *, void *);
bool startDiscovery() {
  static ble_gatt_chr_def chars[3]{};
  chars[0].uuid = &dataId.u;
  chars[0].access_cb = acceptFrame;
  chars[0].flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_ENC;
  chars[0].min_key_size = 16;
  chars[1].uuid = &controlId.u;
  chars[1].flags = BLE_GATT_CHR_F_NOTIFY;
  chars[1].val_handle = &controlHandle;
  chars[1].access_cb = acceptFrame; // No read/write properties on the control characteristic.
#if KEYCHAIN_E1_HID
  static ble_gatt_svc_def services[5]{};
  hid::define(services+1);
#else
  static ble_gatt_svc_def services[2]{};
#endif
  services[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
  services[0].uuid = &serviceId.u;
  services[0].characteristics = chars;
  ble_gatts_reset();
  ble_svc_gap_init();
  ble_svc_gatt_init();
#if KEYCHAIN_E1_HID
  if (ble_svc_gap_device_appearance_set(960) || ble_gatts_count_cfg(services) ||
      ble_gatts_add_svcs(services) || ble_gatts_start() || !hid::input) return false;
  // Queue invalidation for a previously subscribed bonded host before advertising.
  if (state.enrolled) ble_svc_gatt_changed(1,0xffff);
  return true;
#else
  return !ble_gatts_count_cfg(services) && !ble_gatts_add_svcs(services) && !ble_gatts_start();
#endif
}
void clearCompanion() {
  state.connected = false;
  state.clearPrivate();
  state.artId = state.navRevision = 0;
  if (images) {
    xSemaphoreTake(artLock, portMAX_DELAY);
    images->reset();
    xSemaphoreGive(artLock);
  }
}
void clearSession() {
  subscribed = false;
#if KEYCHAIN_E1_HID
  hid::reset();
#endif
  clearCompanion();
}
#if KEYCHAIN_E1_HID
// Android can retain the physical link for HID after closing its app GATT client.
// Bound silent-client exposure even if Android leaves both CCCDs enabled.
void quiet(ble_npl_event *) {
  if (state.connected) {
    clearCompanion();
    ++state.linkEpoch;
    publish();
  }
}
void companionActivity() {
  state.connected = true;
  if (ble_npl_callout_reset(&hid::lease,ble_npl_time_ms_to_ticks32(90000)))
    drop(peer,"app timer");
}
#endif
void drop(uint16_t handle, const char *stage) {
  if (handle == peer) {
    if (!closing) state.trace.stop = stage;
    closing = true;
    clearSession();
    publish();
  }
  ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM);
}
int gapEvent(ble_gap_event *, void *);
int advertise() {
#if KEYCHAIN_E1_HID
  uint8_t advertisement[21 + sizeof(consumer::advertising)] = {2,1,6,17,7};
  static_assert(sizeof(advertisement)<=31,"Legacy advertisement overflow");
  memcpy(advertisement+21, consumer::advertising, sizeof(consumer::advertising));
#else
  uint8_t advertisement[21] = {2, 1, 6, 17, 7};
#endif
  memcpy(advertisement + 5, serviceId.value, sizeof(serviceId.value));
  uint8_t scan[] = {11, 9, 'K','e','y','c','h','a','i','n','O','S'};
  ble_gap_adv_params p{};
  p.conn_mode = BLE_GAP_CONN_MODE_UND;
  p.disc_mode = BLE_GAP_DISC_MODE_GEN;
  if (ble_gap_adv_set_data(advertisement, sizeof(advertisement)) || ble_gap_adv_rsp_set_data(scan, sizeof(scan))) return -1;
  return ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, nullptr, BLE_HS_FOREVER, &p, gapEvent, nullptr);
}
int gapEvent(ble_gap_event *e, void *) {
  ble_gap_conn_desc d{};
  switch (e->type) {
    case BLE_GAP_EVENT_CONNECT:
      if (e->connect.status) { advertise(); break; }
      closing = false;
      peer = e->connect.conn_handle;
      state.trace = {};
      if (ble_gap_conn_find(peer, &d) || (!currentOwner(d) && !windowOpen())) drop(peer, "peer");
      else {
        // Restore security using the enrolled phone bond. Enrollment is phone-initiated.
        if (state.enrolled) {
          int rc = ble_gap_security_initiate(peer);
          if (rc && rc != BLE_HS_EALREADY) { drop(peer, "restore"); break; }
        }
        const int32_t remaining = int32_t(deadline - millis());
        const uint32_t wait = state.enrolling && remaining > 0 ? remaining : 15000;
        ble_npl_callout_reset(&idle, ble_npl_time_ms_to_ticks32(wait));
      }
      break;
    case BLE_GAP_EVENT_REPEAT_PAIRING:
      return BLE_GAP_REPEAT_PAIRING_IGNORE;
    case BLE_GAP_EVENT_SUBSCRIBE:
      if (e->subscribe.conn_handle == peer && e->subscribe.attr_handle == controlHandle) {
        subscribed = e->subscribe.cur_notify;
        if (subscribed) state.trace.subscription = true;
#if KEYCHAIN_E1_HID
        else {
          hid::clocked = false;
          ble_npl_callout_stop(&hid::lease);
          quiet(nullptr);
        }
      } else if (e->subscribe.conn_handle == peer && e->subscribe.attr_handle == hid::input) {
        hid::pulse.subscribed = e->subscribe.cur_notify;
        hid::updateGate();
        if (!hid::pulse.subscribed && hid::pulse.down) drop(peer,"hid unsubscribe");
#endif
      }
      break;
    case BLE_GAP_EVENT_ENC_CHANGE:
      if (e->enc_change.conn_handle != peer) break;
      state.trace.encryption = e->enc_change.status;
      if (e->enc_change.status) drop(peer, "enc");
      else if (ble_gap_conn_find(peer, &d)) drop(peer, "lookup");
      else {
        state.trace.keyBytes = d.sec_state.key_size;
        if (!d.sec_state.encrypted) drop(peer, "plain");
        else if (d.sec_state.key_size != 16) drop(peer, "key");
#if KEYCHAIN_E1_HID
        else hid::updateGate();
#endif
      }
      break;
    case BLE_GAP_EVENT_DISCONNECT:
      state.trace.disconnect = e->disconnect.reason;
      peer = noPeer;
      ble_npl_callout_stop(&idle);
      clearSession();
      if (!state.enrolled && NimBLEDevice::getNumBonds()) NimBLEDevice::deleteAllBonds();
      publish();
      advertise();
      break;
  }
  return 0;
}

int acceptFrame(uint16_t handle, uint16_t, ble_gatt_access_ctxt *ctx, void *) {
  ble_gap_conn_desc d{};
  if (ctx->chr->uuid != &dataId.u || ctx->op != BLE_GATT_ACCESS_OP_WRITE_CHR || !eligible(handle, d))
    return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
  const auto n = OS_MBUF_PKTLEN(ctx->om);
  uint8_t frame[sizeof(state.navigation)];
  if (!n || n > sizeof(frame) || os_mbuf_copydata(ctx->om, 0, n, frame))
    return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
#if KEYCHAIN_E1_HID
  if (!subscribed) return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
  // A new app client may start at revision 1 on an unchanged physical link.
  if (hid::clocked && frame[0]!='T') {
#else
  if (state.connected) {
#endif
    if (images && (frame[0] == 'G' || frame[0] == 'I')) {
      const bool guidance = frame[0] == 'G';
      xSemaphoreTake(artLock, portMAX_DELAY);
      const bool ok = guidance ? images->guidance(state, frame, n) : images->chunk(frame, n);
      state.artId = images->visible();
      state.navRevision = images->revision;
      const uint32_t id = images->wanted;
      xSemaphoreGive(artLock);
      if (!ok) return BLE_ATT_ERR_UNLIKELY;
#if KEYCHAIN_E1_HID
      companionActivity();
#endif
      if (guidance || state.artId) publish();
      if (guidance && id) {
        // Repeat a cache miss on each fresh snapshot, including after lost feedback.
        frame[0] = state.artId ? 'H' : 'R';
        feedback(frame, artwork::header);
      }
      return 0;
    }
    if (!state.apply(frame, n, millis())) return BLE_ATT_ERR_UNLIKELY;
#if KEYCHAIN_E1_HID
    companionActivity();
#endif
    if (images && frame[0] == 'N') {
      xSemaphoreTake(artLock, portMAX_DELAY);
      images->cancel();
      state.artId = 0;
      xSemaphoreGive(artLock);
    }
    publish();
    return 0;
  }
  if (!state.startWithClock(frame, n, millis())) return BLE_ATT_ERR_UNLIKELY;
  state.trace.clockWrite = true;
  if (!state.enrolled) {
    owner = d.peer_id_addr;
    if (prefs.putBytes("owner", &owner, sizeof(owner)) != sizeof(owner)) {
      drop(handle, "save");
      return BLE_ATT_ERR_UNLIKELY;
    }
    ownerValid = state.enrolled = true;
    state.enrolling = false;
  }
#if KEYCHAIN_E1_HID
  clearCompanion();
  hid::clocked = true;
  hid::updateGate();
  companionActivity();
  if (closing) return BLE_ATT_ERR_UNLIKELY;
#endif
  ++state.linkEpoch;
  state.connected = true;
  if (images) {
    const uint8_t available[] = {'K', '4'};
    feedback(available, sizeof(available));
  }
  ble_npl_callout_stop(&idle);
  publish();
  return 0;
}
void idleExpired(ble_npl_event *) {
#if KEYCHAIN_E1_HID
  ble_gap_conn_desc d{};
  if (hid::pulse.subscribed && eligible(peer,d) && currentOwner(d)) return;
#endif
  if (peer != noPeer && !state.connected) drop(peer, "idle");
}
void expire(ble_npl_event *) {
  if (!state.enrolling) return;
  state.enrolling = false;
  if (!state.enrolled && peer != noPeer) drop(peer, "window");
  publish();
}
void process(ble_npl_event *) {
  Request r;
  while (xQueueReceive(requests, &r, 0)) {
    if (r.action == SetClock) {
      state.seconds = r.generation % 86400;
      state.clockAt = millis();
      state.hasTime = true;
      publish();
    } else if (r.action == CancelWindow) {
      expire(nullptr);
    } else if (r.action == Forget) {
      // Revoke the application owner before allowing any further data or pairing.
      bool removed = !prefs.isKey("owner") || prefs.remove("owner");
      if (peer != noPeer) drop(peer, "forget");
      clearSession();
      state.enrolling = false;
      if (removed) {
        ownerValid = false;
        state.enrolled = false;
        memset(&owner, 0, sizeof(owner));
        NimBLEDevice::deleteAllBonds();
      }
      publish();
    } else if (r.action == Open && !state.enrolled && peer == noPeer) {
      if (NimBLEDevice::getNumBonds() && !NimBLEDevice::deleteAllBonds()) continue;
      state.trace = {};
      state.enrolling = true;
      deadline = millis() + 60000;
      ble_npl_callout_reset(&expiry, ble_npl_time_ms_to_ticks32(60000));
      publish();
#if KEYCHAIN_E1_HID
    } else if (r.action == Control) {
      hid::press(r.generation, r.command, millis()-r.posted);
#else
    } else if (r.action == Control && r.generation == state.generation && state.connected && subscribed) {
      ble_gap_conn_desc d{};
      if (!eligible(peer, d) || !strchr("PNV", r.command) || !r.command) continue;
      if (auto *om = ble_hs_mbuf_from_flat(&r.command, 1))
        ble_gatts_notify_custom(peer, controlHandle, om);
#endif
    }
  }
}
void post(Action action, uint32_t gen = 0, char cmd = 0) {
  Request r{action, gen, cmd};
#if KEYCHAIN_E1_HID
  r.posted = millis();
#endif
  if (xQueueSend(requests, &r, 0)) ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &work);
}
} // namespace

bool startLink() {
  if (!prefs.begin("keychain-peer")) return false;
  // An incompatible owner record requires explicit Forget before enrollment.
  state.enrolled = prefs.isKey("owner");
  if (state.enrolled && prefs.getBytesLength("owner") == sizeof(owner))
    ownerValid = prefs.getBytes("owner", &owner, sizeof(owner)) == sizeof(owner);
  // Fail closed to ordinary text if optional PSRAM is unavailable.
  artLock = xSemaphoreCreateMutex();
  if (artLock) {
    constexpr size_t bytes = sizeof(artwork::Receiver) + artwork::plane;
    void *pool = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (pool) {
      images = new (pool) artwork::Receiver;
      images->reset();
      uiAlpha = reinterpret_cast<uint8_t *>(images + 1);
    }
  }
  requests = xQueueCreate(8, sizeof(Request));
  if (!requests || !NimBLEDevice::init("KeychainOS")) return false;
  NimBLEDevice::setSecurityAuth(true, false, true);
  // Legacy pairing is compiled out. NimBLE's runtime SC-only mode also
  // forces MITM on encrypted ATT writes, which excludes SC Just Works.
  ble_hs_cfg.sm_sc_only = 0;
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);
#if KEYCHAIN_E1_HID
  ble_npl_callout_init(&hid::up, nimble_port_get_dflt_eventq(), hid::release, nullptr);
  ble_npl_callout_init(&hid::lease, nimble_port_get_dflt_eventq(), quiet, nullptr);
#endif
  ble_npl_event_init(&work, process, nullptr);
  ble_npl_callout_init(&expiry, nimble_port_get_dflt_eventq(), expire, nullptr);
  ble_npl_callout_init(&idle, nimble_port_get_dflt_eventq(), idleExpired, nullptr);
  publish();
  return NimBLEDevice::setMTU(247) && startDiscovery() && !advertise();
}
uint8_t *copyArtwork(const LinkView &view) {
  if (!images || !view.artId) return nullptr;
  xSemaphoreTake(artLock, portMAX_DELAY);
  auto *s = images->revision == view.navRevision && images->wanted == view.artId
              ? images->find(view.artId) : nullptr;
  if (s) memcpy(uiAlpha, s->bytes, artwork::plane);
  xSemaphoreGive(artLock);
  return s ? uiAlpha : nullptr;
}
LinkView snapshot() {
  portENTER_CRITICAL(&viewLock);
  LinkView copy = published;
  portEXIT_CRITICAL(&viewLock);
  return copy;
}
void setClock(uint32_t seconds) { post(SetClock, seconds); }
void openEnrollment() { post(Open); }
void cancelEnrollment() { post(CancelWindow); }
void forgetPhone() { post(Forget); }
#if KEYCHAIN_E1_HID
void setHidBattery(int percent) {
  portENTER_CRITICAL(&viewLock);
  hid::percent = percent;
  portEXIT_CRITICAL(&viewLock);
}
void sendControl(char command) {
  portENTER_CRITICAL(&viewLock);
  bool ready = hid::armed;
  uint32_t ticket = hid::publishedTicket;
  portEXIT_CRITICAL(&viewLock);
  if (ready) post(Control,ticket,command);
}
#else
void sendControl(char command) { post(Control, snapshot().generation, command); }
#endif
#endif
