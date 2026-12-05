#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

// Each secure channel write carries a single bounded update. UI text uses display ASCII.
struct LiveData {
  char navigation[193]{}, media[193]{};
  uint32_t clockAt = 0, seconds = 0;
  bool hasTime = false;

  void clearPrivate() {
    memset(navigation, 0, sizeof(navigation));
    memset(media, 0, sizeof(media));
  }
  bool startWithClock(const uint8_t *data, size_t size, uint32_t now) {
    return data && size == 4 && data[0] == 'T' && apply(data, size, now);
  }
  bool apply(const uint8_t *data, size_t size, uint32_t now) {
    if (!data || size < 2 || size > sizeof(navigation)) return false;
    if (data[0] == 'T') {
      if (size != 4) return false;
      uint32_t t = (uint32_t(data[1]) << 16) | (uint32_t(data[2]) << 8) | data[3];
      if (t >= 86400) return false;
      seconds = t; clockAt = now; hasTime = true;
      return true;
    }
    if (data[0] != 'N' && data[0] != 'M') return false;
    unsigned separators = 0;
    for (size_t i = 1; i < size; ++i) {
      if (data[i] < 32 || data[i] > 126) return false;
      if (data[i] == '|') ++separators;
    }
    if (separators != 2) return false;
    char *dst = data[0] == 'N' ? navigation : media;
    memset(dst, 0, sizeof(navigation));
    if (data[0] == 'N' && size == 6 && !memcmp(data + 1, "end||", 5)) return true;
    if (data[0] == 'M' && size == 7 && !memcmp(data + 1, "none||", 6)) return true;
    memcpy(dst, data + 1, size - 1);
    return true;
  }
};
