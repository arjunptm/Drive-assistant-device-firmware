#if !defined(KEYCHAIN_M7_SHELL)
#include "link.h"
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <nimble/nimble/host/include/host/ble_hs.h>
#include <nimble/nimble/host/include/host/ble_sm.h>
#include <nimble/nimble/host/services/gap/include/services/gap/ble_svc_gap.h>
#include <nimble/nimble/host/services/gatt/include/services/gatt/ble_svc_gatt.h>
#include <nimble/porting/nimble/include/nimble/nimble_port.h>

namespace {
constexpr uint16_t psm = 0x0081, mtu = 256;
const ble_uuid128_t serviceId = BLE_UUID128_INIT(
    0x20,0x8a,0x29,0x73,0x9d,0x6c,0x99,0x91,0x28,0x4b,0x94,0x21,0xcb,0xc1,0xd6,0x87);
const ble_uuid128_t channelId = BLE_UUID128_INIT(
    0x20,0x8a,0x29,0x73,0x9d,0x6c,0x99,0x91,0x28,0x4b,0x94,0x21,0xcc,0xc1,0xd6,0x87);
constexpr uint16_t noPeer = BLE_HS_CONN_HANDLE_NONE;
Preferences prefs;
ble_addr_t owner{};
uint16_t peer = noPeer;
ble_l2cap_chan *channel = nullptr;
bool matched = false;
uint32_t deadline;
LinkView state{}, published{};
portMUX_TYPE viewLock = portMUX_INITIALIZER_UNLOCKED;
ble_npl_event work;
ble_npl_callout expiry, idle;
enum Action { Open, Match, Reject, Forget, Control, SetClock };
struct Request { Action action; uint32_t generation; char command; };
QueueHandle_t requests;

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
  return state.enrolled && ble_addr_cmp(&owner, &d.peer_id_addr) == 0;
}
bool protectedLink(const ble_gap_conn_desc &d) {
  return d.sec_state.authenticated && d.sec_state.encrypted &&
         d.sec_state.bonded && d.sec_state.key_size == 16;
}
bool secureBond(const ble_addr_t &address) {
  ble_store_key_sec key{};
  key.peer_addr = address;
  ble_store_value_sec bond{};
  bool ok = !ble_store_read_our_sec(&key, &bond) && bond.ltk_present &&
            bond.sc && bond.authenticated && bond.key_size == 16;
  explicit_bzero(&bond, sizeof(bond));
  return ok;
}
bool authenticated(uint16_t handle, ble_gap_conn_desc &d) {
  return handle == peer && !ble_gap_conn_find(handle, &d) &&
         protectedLink(d) && secureBond(d.peer_id_addr);
}
bool eligible(uint16_t handle, ble_gap_conn_desc &d) {
  return authenticated(handle, d) &&
         (currentOwner(d) || (!state.enrolled && matched && windowOpen()));
}
bool allowed(uint16_t handle) {
  ble_gap_conn_desc d{};
  return state.connected && authenticated(handle, d) && currentOwner(d);
}
int readChannel(uint16_t handle, uint16_t, ble_gatt_access_ctxt *ctx, void *) {
  ble_gap_conn_desc d{};
  if (ctx->op != BLE_GATT_ACCESS_OP_READ_CHR) return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
  if (handle != peer || ble_gap_conn_find(handle, &d) || (!currentOwner(d) && !windowOpen()))
    return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
  const uint8_t value[] = {uint8_t(psm), uint8_t(psm >> 8)};
  return os_mbuf_append(ctx->om, value, sizeof(value)) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
}
bool startDiscovery() {
  static ble_gatt_chr_def chars[2]{};
  chars[0].uuid = &channelId.u;
  chars[0].access_cb = readChannel;
  chars[0].flags = BLE_GATT_CHR_F_READ;
  static ble_gatt_svc_def services[2]{};
  services[0].type = BLE_GATT_SVC_TYPE_PRIMARY;
  services[0].uuid = &serviceId.u;
  services[0].characteristics = chars;
  ble_gatts_reset();
  ble_svc_gap_init();
  ble_svc_gatt_init();
  return !ble_gatts_count_cfg(services) && !ble_gatts_add_svcs(services) && !ble_gatts_start();
}
void clearSession() {
  channel = nullptr;
  state.connected = false;
  state.clearPrivate();
  state.comparison = -1;
  matched = false;
}
void drop(uint16_t handle) { ble_gap_terminate(handle, BLE_ERR_REM_USER_CONN_TERM); }
int gapEvent(ble_gap_event *, void *);
int advertise() {
  uint8_t advertisement[21] = {2, 1, 6, 17, 7};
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
      peer = e->connect.conn_handle;
      if (ble_gap_conn_find(peer, &d) || (!currentOwner(d) && !windowOpen())) drop(peer);
      else {
        // GATT discovery carries no private data and does not initiate pairing.
        // Android requests authenticated security when opening the CoC socket.
        const int32_t remaining = int32_t(deadline - millis());
        const uint32_t wait = state.enrolling && remaining > 0 ? remaining : 15000;
        ble_npl_callout_reset(&idle, ble_npl_time_ms_to_ticks32(wait));
      }
      break;
    case BLE_GAP_EVENT_REPEAT_PAIRING:
      return BLE_GAP_REPEAT_PAIRING_IGNORE;
    case BLE_GAP_EVENT_PASSKEY_ACTION:
      if (state.enrolled || !windowOpen() || e->passkey.params.action != BLE_SM_IOACT_NUMCMP) {
        drop(e->passkey.conn_handle);
        break;
      }
      state.comparison = e->passkey.params.numcmp;
      publish();
      break;
    case BLE_GAP_EVENT_ENC_CHANGE:
      if (e->enc_change.status || !eligible(e->enc_change.conn_handle, d)) drop(e->enc_change.conn_handle);
      state.comparison = -1;
      publish();
      break;
    case BLE_GAP_EVENT_DISCONNECT:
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

// One bounded SDU per phone update. Each is sent with one Android socket write.
int receiveNext(ble_l2cap_chan *ch) {
  auto *buf = os_msys_get_pkthdr(0, 0);
  if (!buf) return BLE_HS_ENOMEM;
  int rc = ble_l2cap_recv_ready(ch, buf);
  if (rc) os_mbuf_free_chain(buf);
  return rc;
}
bool sendByte(char value) {
  auto *buf = ble_hs_mbuf_from_flat(&value, 1);
  if (!buf) return false;
  int rc = ble_l2cap_send(channel, buf);
  // These error paths leave ownership with the caller in NimBLE 2.3.7.
  if (rc == BLE_HS_EBUSY || rc == BLE_HS_EBADDATA) os_mbuf_free_chain(buf);
  return rc == 0 || rc == BLE_HS_ESTALLED;
}
bool beginSession(uint16_t handle, const uint8_t *frame, size_t length) {
  ble_gap_conn_desc d{};
  if (!eligible(handle, d) || !state.startWithClock(frame, length, millis())) return false;
  if (!state.enrolled) {
    if (prefs.putBytes("owner", &d.peer_id_addr, sizeof(owner)) != sizeof(owner)) return false;
    owner = d.peer_id_addr;
    state.enrolled = true;
    state.enrolling = false;
  }
  if (!sendByte('R')) return false;
  state.connected = true;
  ble_npl_callout_stop(&idle);
  publish();
  return true;
}
int channelEvent(ble_l2cap_event *e, void *) {
  ble_gap_conn_desc d{};
  switch (e->type) {
    case BLE_L2CAP_EVENT_COC_ACCEPT:
      if (channel || !eligible(e->accept.conn_handle, d)) return BLE_HS_EAUTHEN;
      return receiveNext(e->accept.chan);
    case BLE_L2CAP_EVENT_COC_CONNECTED:
      if (e->connect.status) break;
      if (!eligible(e->connect.conn_handle, d)) { drop(e->connect.conn_handle); break; }
      channel = e->connect.chan;
      break;
    case BLE_L2CAP_EVENT_COC_DATA_RECEIVED: {
      auto *buf = e->receive.sdu_rx;
      uint16_t n = OS_MBUF_PKTLEN(buf);
      uint8_t frame[mtu];
      const auto handle = e->receive.conn_handle;
      const bool ready = state.connected;
      const bool valid = channel == e->receive.chan && n > 0 && n <= mtu &&
                   !os_mbuf_copydata(buf, 0, n, frame);
      os_mbuf_free_chain(buf);
      if (!valid || (ready ? !allowed(handle) : !beginSession(handle, frame, n))) {
        drop(handle);
        break;
      }
      // beginSession consumes and validates the initial clock. Later frames
      // can update the existing session only for its authenticated owner.
      if (ready && state.apply(frame, n, millis())) publish();
      if (receiveNext(e->receive.chan)) drop(handle);
      break;
    }
    case BLE_L2CAP_EVENT_COC_DISCONNECTED:
      if (channel != e->disconnect.chan) break;
      clearSession();
      publish();
      if (peer != noPeer) drop(peer);
      break;
  }
  return 0;
}
void idleExpired(ble_npl_event *) {
  if (peer != noPeer && !state.connected) drop(peer);
}
void expire(ble_npl_event *) {
  if (!state.enrolling) return;
  state.enrolling = false;
  state.comparison = -1;
  if (!state.enrolled && peer != noPeer) drop(peer);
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
    } else if (r.action == Forget) {
      // Revoke the application owner before allowing any further data or pairing.
      bool removed = !prefs.isKey("owner") || prefs.remove("owner");
      if (peer != noPeer) drop(peer);
      clearSession();
      state.enrolling = false;
      if (removed) {
        state.enrolled = false;
        memset(&owner, 0, sizeof(owner));
        NimBLEDevice::deleteAllBonds();
      }
      publish();
    } else if (r.action == Open && !state.enrolled && peer == noPeer) {
      if (NimBLEDevice::getNumBonds() && !NimBLEDevice::deleteAllBonds()) continue;
      state.enrolling = true;
      deadline = millis() + 60000;
      ble_npl_callout_reset(&expiry, ble_npl_time_ms_to_ticks32(60000));
      publish();
    } else if ((r.action == Match || r.action == Reject) && state.comparison >= 0 &&
               state.generation == r.generation && peer != noPeer) {
      ble_sm_io io{};
      io.action = BLE_SM_IOACT_NUMCMP;
      io.numcmp_accept = r.action == Match && windowOpen();
      matched = io.numcmp_accept;
      if (ble_sm_inject_io(peer, &io)) { matched = false; drop(peer); }
      state.comparison = -1; publish();
    } else if (r.action == Control && r.generation == state.generation && channel && allowed(peer)) {
      sendByte(r.command);
    }
  }
}
void post(Action action, uint32_t gen = 0, char cmd = 0) {
  Request r{action, gen, cmd};
  if (xQueueSend(requests, &r, 0)) ble_npl_eventq_put(nimble_port_get_dflt_eventq(), &work);
}
} // namespace

bool startLink() {
  if (!prefs.begin("keychain-peer")) return false;
  state.comparison = -1;
  state.enrolled = prefs.getBytesLength("owner") == sizeof(owner) &&
                   prefs.getBytes("owner", &owner, sizeof(owner)) == sizeof(owner);
  requests = xQueueCreate(8, sizeof(Request));
  if (!requests || !NimBLEDevice::init("KeychainOS")) return false;
  NimBLEDevice::setSecurityAuth(true, true, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_YESNO);
  ble_npl_event_init(&work, process, nullptr);
  ble_npl_callout_init(&expiry, nimble_port_get_dflt_eventq(), expire, nullptr);
  ble_npl_callout_init(&idle, nimble_port_get_dflt_eventq(), idleExpired, nullptr);
  publish();
  return startDiscovery() && !ble_l2cap_create_server(psm, mtu, channelEvent, nullptr) && !advertise();
}
LinkView snapshot() {
  portENTER_CRITICAL(&viewLock);
  LinkView copy = published;
  portEXIT_CRITICAL(&viewLock);
  return copy;
}
void setClock(uint32_t seconds) { post(SetClock, seconds); }
void openEnrollment() { post(Open); }
void confirmComparison(uint32_t generation, bool accept) { post(accept ? Match : Reject, generation); }
void forgetPhone() { post(Forget); }
void sendControl(char command) { post(Control, snapshot().generation, command); }
#endif
