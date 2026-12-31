#pragma once
#include <stdint.h>

// Report mode only. Android prepends the reference ID at the HID boundary.
namespace consumer {
constexpr uint8_t reportId = 1;
constexpr uint8_t reportMap[] = {
  0x05,0x0c, 0x09,0x01, 0xa1,0x01, 0x85,reportId, // Consumer Control
  0x15,0, 0x25,1, 0x75,1, 0x95,3,
  0x09,0xcd, 0x09,0xb5, 0x09,0xb6, 0x81,0x02,   // play/pause, next, previous
  0x95,5, 0x81,0x03, 0xc0                        // five constant padding bits
};
constexpr uint8_t reference[] = {reportId, 1};
constexpr uint8_t info[] = {0x11,0x01,0,2}; // HID 1.11, normally connectable, no remote wake
// Private prototype sentinel only. Never ship under another vendor's identity.
constexpr uint8_t pnp[] = {1,0xff,0xff,0,0,1,0};
constexpr uint8_t advertising[] = {
  3,0x02,0x12,0x18, // incomplete 16-bit list (HID only)
  3,0x19,0xc0,0x03  // generic HID
};
constexpr uint8_t mask(char c) {
  return c=='P' ? 1 : c=='N' ? 2 : c=='V' ? 4 : 0;
}

struct Pulse {
  uint8_t down = 0, failures = 0;
  bool subscribed = false, suspended = false;
  bool ready(bool owner) const { return owner && subscribed && !suspended; }
  bool accept(bool owner, uint32_t age, char cmd) const {
    return ready(owner) && !down && age <= 250 && mask(cmd);
  }
  template<class Send> bool press(bool owner, uint32_t age, char cmd, Send send) {
    if (!accept(owner, age, cmd) || !send(mask(cmd))) return false;
    down = mask(cmd);
    return true;
  }
  enum Result { Done, Retry, Disconnect };
  template<class Send> Result release(bool owner, Send send) {
    if (!down) return Done;
    if (!ready(owner)) return Disconnect;
    if (!send(0)) return ++failures < 3 ? Retry : Disconnect;
    failures = down = 0;
    return Done;
  }
};
} // namespace consumer
