// C++17. Exercise the actual registration, attribute callbacks and pulse logic.
// This fake host checks the API contract only. No radio or Android behavior.
#include "../keychain_os/consumer.h"
#include <cassert>
#include <cstring>
#include <vector>
#include <algorithm>

namespace {
enum { BLE_ATT_F_READ=1, BLE_ATT_F_READ_ENC=4, BLE_GATT_CHR_F_READ=2,
       BLE_GATT_CHR_F_WRITE_NO_RSP=4, BLE_GATT_CHR_F_NOTIFY=16,
       BLE_GATT_CHR_F_READ_ENC=512, BLE_GATT_CHR_F_WRITE_ENC=4096,
       BLE_GATT_ACCESS_OP_READ_CHR=0, BLE_GATT_ACCESS_OP_WRITE_CHR=1,
       BLE_GATT_ACCESS_OP_READ_DSC=2, BLE_GATT_SVC_TYPE_PRIMARY=1,
       BLE_ATT_ERR_UNLIKELY=14, BLE_ATT_ERR_INSUFFICIENT_RES=17,
       BLE_ATT_ERR_INSUFFICIENT_AUTHOR=8, BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN=13 };
struct ble_uuid16_t { uint16_t u; };
#define BLE_UUID16_INIT(n) {n}
uint16_t ble_uuid_u16(const uint16_t *u) { return *u; }
using Bytes = std::vector<uint8_t>;
struct ble_gatt_chr_def;
struct ble_gatt_access_ctxt { int op; Bytes *om; ble_gatt_chr_def *chr; };
using Access = int (*)(uint16_t,uint16_t,ble_gatt_access_ctxt*,void*);
struct ble_gatt_dsc_def { const uint16_t *uuid; int att_flags,min_key_size; Access access_cb; };
struct ble_gatt_chr_def {
  const uint16_t *uuid;
  Access access_cb;
  int min_key_size,flags;
  ble_gatt_dsc_def *descriptors;
  uint16_t *val_handle;
};
struct ble_gatt_svc_def { int type; const uint16_t *uuid; ble_gatt_chr_def *characteristics; };
struct ble_npl_event {};
struct ble_npl_callout { unsigned ms; };
struct ble_gap_conn_desc {};
constexpr uint16_t noPeer=65535;
uint16_t peer=3;
struct { bool hidReady; } state{};
void publish() {}
bool secure=true, owner=true, dropped;
int failCount;
Bytes sent;
#define portENTER_CRITICAL(x) ((void)0)
#define portEXIT_CRITICAL(x) ((void)0)
#define OS_MBUF_PKTLEN(p) ((p)->size())
bool eligible(uint16_t h,ble_gap_conn_desc&) { return secure && h==peer && peer!=noPeer; }
bool currentOwner(ble_gap_conn_desc&) { return owner; }
void drop(uint16_t h,const char*) { assert(h==peer); dropped=true; }
void ble_npl_callout_stop(ble_npl_callout *t) { t->ms=0; }
unsigned ble_npl_time_ms_to_ticks32(unsigned ms) { return ms; }
int ble_npl_callout_reset(ble_npl_callout *t,unsigned ms) { t->ms=ms; return 0; }
int os_mbuf_append(Bytes *b,const void *p,unsigned n) {
  auto first=static_cast<const uint8_t*>(p);
  b->insert(b->end(),first,first+n);
  return 0;
}
int os_mbuf_copydata(Bytes *b,int i,int n,uint8_t *p) {
  assert(n==1); *p=b->at(i); return 0;
}
uint8_t *ble_hs_mbuf_from_flat(uint8_t *p,int n) { assert(n==1); return p; }
int ble_gatts_notify_custom(uint16_t h,uint16_t attr,uint8_t *p) {
  assert(h==peer && attr==42);
  if (failCount) { --failCount; return 1; }
  sent.push_back(*p);
  return 0;
}
#include "../keychain_os/consumer_gatt.h"

void registration() {
  ble_gatt_svc_def services[4]{};
  hid::define(services);
  assert(!services[3].type);
  for (int i=0;i<3;++i) assert(services[i].type==1);
  assert(*services[0].uuid==0x1812 && *services[1].uuid==0x180a && *services[2].uuid==0x180f);
  auto chars=services[0].characteristics;
  for (int i=0;i<4;++i) {
    assert(*chars[i].uuid==0x2a4a+i && chars[i].min_key_size==16);
    assert(chars[i].flags==(i==2 ? 4100 : i==3 ? 530 : 514));
  }
  assert(!chars[4].uuid && chars[3].val_handle==&hid::input);
  *chars[3].val_handle=42;
  auto ref=chars[3].descriptors;
  assert(*ref->uuid==0x2908 && !ref[1].uuid && ref->att_flags==5 && ref->min_key_size==16);
  Bytes buf;
  ble_gatt_access_ctxt ctx{2,&buf,chars+3};
  assert(!ref->access_cb(peer,0,&ctx,nullptr) && buf==Bytes({1,1}));
  ctx={0,&buf,chars+1};
  buf.clear();
  secure=false;
  assert(hid::access(peer,0,&ctx,nullptr) && buf.empty());
  secure=true;
  assert(!hid::access(peer,0,&ctx,nullptr));
  // One Consumer collection, ID 1. Three 1-bit variables, five constant bits.
  assert(buf==Bytes({5,12,9,1,161,1,133,1,21,0,37,1,117,1,149,3,
                     9,205,9,181,9,182,129,2,149,5,129,3,192}));
  assert(sizeof(consumer::advertising)+21==29);
  ctx={0,&buf,services[2].characteristics};
  buf.clear();
  assert(hid::access(peer,0,&ctx,nullptr));
  hid::percent=64;
  assert(!hid::access(peer,0,&ctx,nullptr) && buf==Bytes({64}));
  buf={2};
  ctx={1,&buf,chars+2};
  assert(hid::access(peer,0,&ctx,nullptr));
  buf={0};
  assert(!hid::access(peer,0,&ctx,nullptr) && hid::pulse.suspended);
  buf={1};
  assert(!hid::access(peer,0,&ctx,nullptr) && !hid::pulse.suspended);
}
} // namespace

int main() {
  registration();
  using namespace hid;
  reset();
  press(ticket,'P',0);
  assert(!armed && sent.empty());
  pulse.subscribed=true;
  for (int i=0;i<3;++i) {
    owner=i!=0; secure=i!=1; pulse.suspended=i==2;
    updateGate();
    assert(!armed);
    press(ticket,'N',0);
  }
  pulse.suspended=false;
  updateGate();
  assert(armed && state.hidReady);
  press(ticket,'X',0);
  press(ticket,'P',251);
  failCount=1;
  press(ticket,'P',0);
  assert(sent.empty() && !pulse.down);
  for (char cmd : {'P','N','V','N','N'}) {
    auto old=ticket;
    press(ticket,cmd,1);
    assert(up.ms==35 && !armed);
    press(ticket,'P',1);
    release(nullptr);
    press(old,'P',0);
    assert(armed);
  }
  assert(sent==Bytes({1,0,2,0,4,0,2,0,2,0}));
  press(ticket,'N',0);
  auto stale=ticket;
  reset();
  pulse.subscribed=true;
  updateGate();
  press(stale,'V',0);
  release(nullptr);
  assert(sent.size()==11 && !pulse.down);
  press(ticket,'V',0);
  failCount=2;
  release(nullptr);
  assert(up.ms==15 && !armed);
  release(nullptr);
  release(nullptr);
  assert(armed && !dropped && sent.size()==13 && !sent.back());
  press(ticket,'P',0);
  failCount=3;
  for (int i=0;i<3;++i) release(nullptr);
  assert(dropped && !armed && sent.size()==14);
}
