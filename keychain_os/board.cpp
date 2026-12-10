#include "board.h"
#include <Wire.h>

static Arduino_ESP32QSPI bus(39, 40, 41, 42, 46, 45);
Arduino_CO5300 screen(&bus, GFX_NOT_DEFINED, 0, false, 466, 466, 6, 0);

static bool readRegs(uint8_t addr, uint8_t reg, uint8_t *data, size_t length) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) || Wire.requestFrom(addr, length) != length) return false;
  return Wire.readBytes(data, length) == length;
}

// Change only display-enable, display-reset and touch-reset bits of the M5IOE1.
static bool updatePins(uint8_t reg, uint8_t clear, uint8_t set) {
  uint8_t old;
  if (!readRegs(0x4f, reg, &old, 1)) return false;
  Wire.beginTransmission(0x4f);
  Wire.write(reg);
  Wire.write((old & ~clear) | set);
  return Wire.endTransmission() == 0;
}

bool beginBoard() {
#if defined(KEYCHAIN_M7_SHELL)
  pinMode(2, INPUT_PULLUP);
  pinMode(1, INPUT_PULLUP);
  if (!Wire.begin(47, 48, 100000)) return false;
  Wire.setTimeOut(10);
  uint8_t revision;
  bool ready = false;
  for (int attempt = 1; attempt <= 20; ++attempt) {
    if (readRegs(0x4f, 0x02, &revision, 1)) {
      delayMicroseconds(500);
      Serial.printf("Expander ready on attempt %d\n", attempt);
      ready = true;
      break;
    }
    Serial.printf("Expander revision read failed on attempt %d\n", attempt);
    if (attempt < 20) delay(200);
  }
  if (!ready) return false;
#else
  pinMode(2, INPUT);
  pinMode(1, INPUT);
  if (!Wire.begin(47, 48, 400000)) return false;
#endif
  constexpr uint8_t reset = (1 << 4) | (1 << 5);
  constexpr uint8_t enable = 1 << 7;
  if (!updatePins(0x13, enable | reset, 0) ||
      !updatePins(0x05, reset, enable) ||
      !updatePins(0x03, 0, enable | reset)) return false;
  delay(10);
  if (!updatePins(0x05, 0, reset)) return false;
  delay(120);
  if (!screen.begin(40000000)) return false;
  screen.setBrightness(64);
  return true;
}

bool touchDown(int &x, int &y) {
  static bool touching = false;
  uint8_t data[5];
  if (!readRegs(0x15, 0x02, data, sizeof(data))) return false;
  bool down = (data[0] & 0x0f) == 1;
  const bool edge = down && !touching;
  touching = down;
  x = ((data[1] & 15) << 8) | data[2];
  y = ((data[3] & 15) << 8) | data[4];
  return edge && x < 466 && y < 466;
}
