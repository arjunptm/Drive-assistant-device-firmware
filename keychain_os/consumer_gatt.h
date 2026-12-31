#pragma once
// Included by link.cpp only, inside its private host-task namespace.
namespace hid {
consumer::Pulse pulse;
ble_npl_callout up, lease;
uint16_t input;
bool clocked;
int percent = -1;
uint32_t ticket, publishedTicket;
bool armed;
void updateGate() {
  ble_gap_conn_desc d{};
  const bool ready = peer != noPeer && pulse.ready(eligible(peer,d) && currentOwner(d));
  portENTER_CRITICAL(&viewLock);
  armed = ready && !pulse.down;
  publishedTicket = ++ticket;
  portEXIT_CRITICAL(&viewLock);
  // Debounce the indicator across a normal press/release pulse.
  if (state.hidReady != ready) {
    state.hidReady = ready;
    publish();
  }
}

void reset() {
  ble_npl_callout_stop(&up);
  ble_npl_callout_stop(&lease);
  pulse = {};
  clocked = false;
  updateGate();
}

bool sendByte(uint8_t value) {
  auto *om = ble_hs_mbuf_from_flat(&value, 1);
  return om && !ble_gatts_notify_custom(peer, input, om);
}

void armRelease(uint32_t ms) {
  if (ble_npl_callout_reset(&up, ble_npl_time_ms_to_ticks32(ms)))
    drop(peer,"hid timer");
}

void release(ble_npl_event *) {
  ble_gap_conn_desc d{};
  switch (pulse.release(eligible(peer,d) && currentOwner(d), sendByte)) {
    case consumer::Pulse::Retry: armRelease(15); break;
    case consumer::Pulse::Disconnect: drop(peer,"hid release"); break;
    case consumer::Pulse::Done: updateGate(); break;
  }
}

void press(uint32_t generation, char cmd, uint32_t age) {
  ble_gap_conn_desc d{};
  if (generation == ticket && pulse.press(eligible(peer,d) && currentOwner(d), age, cmd, sendByte)) {
    updateGate();
    armRelease(35);
  }
}

const ble_uuid16_t service = BLE_UUID16_INIT(0x1812);
const ble_uuid16_t dis = BLE_UUID16_INIT(0x180a);
const ble_uuid16_t bas = BLE_UUID16_INIT(0x180f);
const ble_uuid16_t ref = BLE_UUID16_INIT(0x2908);
const ble_uuid16_t ids[] = {
  BLE_UUID16_INIT(0x2a4a), BLE_UUID16_INIT(0x2a4b), BLE_UUID16_INIT(0x2a4c),
  BLE_UUID16_INIT(0x2a4d), BLE_UUID16_INIT(0x2a50), BLE_UUID16_INIT(0x2a19)
};
int access(uint16_t handle, uint16_t, ble_gatt_access_ctxt *ctx, void *) {
  ble_gap_conn_desc d{};
  if (!eligible(handle,d)) return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
  auto append = [&](const void *data, uint16_t n) {
    return os_mbuf_append(ctx->om,data,n) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
  };
  if (ctx->op == BLE_GATT_ACCESS_OP_READ_DSC)
    return append(consumer::reference,sizeof(consumer::reference));
  const auto uuid = ble_uuid_u16(ctx->chr->uuid);
  if (uuid == 0x2a4c && ctx->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
    uint8_t value;
    if (OS_MBUF_PKTLEN(ctx->om)!=1 || os_mbuf_copydata(ctx->om,0,1,&value) || value>1)
      return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    // Release an outstanding key before entering host suspend.
    if (!value && pulse.down) {
      ble_npl_callout_stop(&up);
      if (pulse.release(currentOwner(d),sendByte)!=consumer::Pulse::Done) {
        drop(peer,"hid suspend");
        return BLE_ATT_ERR_UNLIKELY;
      }
    }
    pulse.suspended = !value;
    updateGate();
    return 0;
  }
  if (ctx->op != BLE_GATT_ACCESS_OP_READ_CHR) return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
  switch (uuid) {
    case 0x2a4a: return append(consumer::info,sizeof(consumer::info));
    case 0x2a4b: return append(consumer::reportMap,sizeof(consumer::reportMap));
    case 0x2a4d: return append(&pulse.down,1);
    case 0x2a50: return append(consumer::pnp,sizeof(consumer::pnp));
    case 0x2a19: {
      portENTER_CRITICAL(&viewLock);
      int sample = percent;
      portEXIT_CRITICAL(&viewLock);
      if (sample<0 || sample>100) return BLE_ATT_ERR_UNLIKELY;
      uint8_t level = sample;
      return append(&level,1);
    }
    default: return BLE_ATT_ERR_UNLIKELY;
  }
}

void define(ble_gatt_svc_def *out) {
  static ble_gatt_chr_def hidChars[5]{}, device[2]{}, battery[2]{};
  static ble_gatt_dsc_def descriptors[2]{};
  descriptors[0].uuid = &ref.u;
  descriptors[0].att_flags = BLE_ATT_F_READ | BLE_ATT_F_READ_ENC;
  descriptors[0].min_key_size = 16;
  descriptors[0].access_cb = access;
  for (int i=0; i<6; ++i) {
    auto &ch = i<4 ? hidChars[i] : i==4 ? device[0] : battery[0];
    ch.uuid = &ids[i].u;
    ch.access_cb = access;
    ch.min_key_size = 16;
    ch.flags = i==2 ? BLE_GATT_CHR_F_WRITE_NO_RSP | BLE_GATT_CHR_F_WRITE_ENC
                    : BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC;
  }
  hidChars[3].flags |= BLE_GATT_CHR_F_NOTIFY;
  hidChars[3].descriptors = descriptors;
  hidChars[3].val_handle = &input;
  for (int i=0; i<3; ++i) {
    out[i].type = BLE_GATT_SVC_TYPE_PRIMARY;
    out[i].uuid = i==0 ? &service.u : i==1 ? &dis.u : &bas.u;
    out[i].characteristics = i==0 ? hidChars : i==1 ? device : battery;
  }
}
} // namespace hid
