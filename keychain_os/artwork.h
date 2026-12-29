#pragma once
#include "frame.h"

// One instance per encrypted connection. Wire integers are unsigned, big endian.
namespace artwork {
constexpr size_t side = 135, plane = side * side, capacity = 4096, header = 9;
inline uint32_t read32(const uint8_t *p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}

// Four CRC bytes followed by literal or repeated spans of 1..128 alpha values.
// No embedded dimensions, allocation, dictionary, or unbounded decode.
inline bool unpack(const uint8_t *p, size_t n, uint8_t *dst) {
  if (n < 6 || n > capacity) return false;
  uint32_t crc = ~uint32_t(0);
  size_t pos = 0;
  for (size_t i = 4; i < n; ++i) {
    crc ^= p[i];
    for (int b = 0; b != 8; ++b)
      crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320U : 0U);
  }
  if (~crc != read32(p)) return false;
  for (size_t i = 4; i < n;) {
    uint8_t op = p[i++];
    size_t len = 1 + (op & 127);
    if (len > plane - pos) return false;
    if (op & 128) {
      if (i == n) return false;
      memset(dst + pos, p[i++], len);
    } else {
      if (len > n - i) return false;
      memcpy(dst + pos, p + i, len);
      i += len;
    }
    pos += len;
  }
  return pos == plane;
}

struct Receiver {
  struct Slot { uint32_t id, used; uint8_t bytes[plane]; };
  Slot slots[4];
  uint8_t staging[capacity];
  uint32_t revision, wanted;
  size_t received, expected;
  void reset() { memset(this, 0, sizeof(*this)); }
  void cancel() { wanted = 0; received = expected = 0; }
  Slot *find(uint32_t id) {
    if (id) for (auto &s : slots) if (s.id == id) return &s;
    return nullptr;
  }
  uint32_t visible() { return find(wanted) ? wanted : 0; }

  bool guidance(LiveData &live, const uint8_t *p, size_t n) {
    if (n < header + 2 || n > 193 || p[0] != 'G') return false;
    const uint32_t rev = read32(p + 1), id = read32(p + 5);
    if (!rev || rev <= revision) return false;
    uint8_t frame[193] = {'N'};
    memcpy(frame + 1, p + header, n - header);
    if (!live.apply(frame, n - header + 1, 0)) return false;
    revision = rev;
    if (id != wanted || !live.navigation[0]) cancel();
    wanted = live.navigation[0] ? id : 0;
    if (auto *s = find(wanted)) s->used = rev;
    return true;
  }

  bool chunk(const uint8_t *p, size_t n) {
    if (n <= header || n > 193 || p[0] != 'I' || !wanted ||
        read32(p + 1) != wanted || find(wanted)) return false;
    const size_t length = (p[5] << 8) | p[6], offset = (p[7] << 8) | p[8];
    const size_t count = n - header;
    if (length < 6 || length > capacity || offset >= length || count > length - offset)
      return false;
    if (!offset) { received = 0; expected = length; }
    if (offset != received || length != expected) return false;
    memcpy(staging + offset, p + header, count);
    received += count;
    if (received < expected) return true;
    received = expected = 0;
    Slot *slot = slots;
    for (auto &s : slots) if (s.used < slot->used) slot = &s;
    slot->id = slot->used = 0;
    if (!unpack(staging, length, slot->bytes)) return false;
    slot->id = wanted;
    slot->used = revision;
    return true;
  }
};
} // namespace artwork
