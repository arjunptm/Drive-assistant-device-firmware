// C++17. Run without arguments for synthetic receiver tests, or feed a private
// length-prefixed Android replay transcript made by the central host tools.
#include "../keychain_os/artwork.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <algorithm>
using Bytes = std::vector<uint8_t>;

static artwork::Receiver cache;
static LiveData live;
static Bytes guide(uint8_t revision, uint8_t id, const char *s) {
  Bytes f{'G',0,0,0,revision,0,0,0,id};
  f.insert(f.end(), s, s + strlen(s));
  return f;
}
static bool send(const Bytes &v) {
  return v[0] == 'G' ? cache.guidance(live, v.data(), v.size()) :
                       cache.chunk(v.data(), v.size());
}
static Bytes block(uint8_t id, const Bytes &bytes, size_t pos) {
  Bytes frame{'I',0,0,0,id,uint8_t(bytes.size() >> 8),uint8_t(bytes.size()),
              uint8_t(pos >> 8),uint8_t(pos)};
  frame.insert(frame.end(), bytes.begin() + pos, bytes.begin() + std::min(pos + 184, bytes.size()));
  return frame;
}
static void synthetic() {
  // A plane of constant 127, encoded with 142 repeats of 128 and one of 49.
  Bytes packed{0,0,0,0};
  for (int i=0; i<142; ++i) { packed.push_back(255); packed.push_back(127); }
  packed.push_back(48 | 128); packed.push_back(127);
  uint32_t crc = 0xffffffff;
  for (size_t i=4; i<packed.size(); ++i) {
    crc ^= packed[i];
    for (int j=0; j<8; ++j) crc = (crc >> 1) ^ (0xedb88320U * (crc & 1));
  }
  for (int i=0; i<4; ++i) packed[i] = uint8_t((~crc) >> (24 - i * 8));
  assert(!send(block(1, packed, 0)));
  assert(send(guide(1,1,"unknown|500 ft|Exit 5")));
  assert(!send(guide(1,2,"unknown|300 ft|Exit 6")));
  assert(!send(block(1, packed, 184)));
  assert(send(block(1, packed, 0)));
  assert(send(guide(2,1,"unknown|400 ft|Exit 5")));
  assert(!cache.visible());
  assert(send(block(1, packed, 184)));
  assert(cache.visible() == 1 && cache.find(1)->bytes[artwork::plane-1] == 127);
  assert(send(guide(3,1,"unknown||Lake Rd exit")) && cache.visible() == 1);
  assert(send(guide(4,2,"roundabout||2nd exit / North Rd")) && !cache.visible());
  assert(send(block(2, packed, 0)));
  assert(send(guide(5,3,"roundabout||3rd exit / East Rd")));
  assert(!send(block(2, packed, 184)));
  assert(!send(Bytes{'I',0,0,0,3,16,1,0,0,1}));
  auto damaged = packed;
  damaged[5] ^= 1;
  assert(send(block(3, damaged, 0)) && !send(block(3, damaged, 184)));
  assert(!cache.visible());
  assert(send(guide(6,0,"end||")) && !live.navigation[0]);
  assert(!send(block(3, packed, 0)));
  for (int id=3; id<=7; ++id) {
    assert(send(guide(7+id,id,"turn-left||")));
    assert(send(block(id,packed,0)) && send(block(id,packed,184)));
  }
  assert(!cache.find(3) && cache.find(7));
  cache.reset();
  assert(!cache.visible() && !cache.find(7));
  assert(!send(block(7, packed, 0)));
  assert(send(guide(1,7,"turn-left||")) && !cache.visible());
  assert(live.apply((const uint8_t*)"Nturn-right||",13,0));
}
static void replay(FILE *f) {
  cache.reset();
  live.clearPrivate();
  int n, count = 0, completed = 0;
  while ((n = fgetc(f)) != EOF) {
    assert(n >= 9 && n <= 193);
    Bytes frame(n);
    assert(fread(frame.data(),1,n,f) == size_t(n));
    assert(send(frame));
    int visible = fgetc(f);
    assert(visible == 0 || visible == 1);
    assert(bool(cache.visible()) == bool(visible));
    if (visible) {
      Bytes alpha(artwork::plane);
      assert(fread(alpha.data(),1,alpha.size(),f) == alpha.size());
      auto *s = cache.find(cache.visible());
      assert(s && !memcmp(s->bytes,alpha.data(),alpha.size()));
      if (frame[0] == 'I') ++completed;
    }
    ++count;
  }
  assert(!ferror(f) && count);
  printf("Verified %d frames, %d image completions\n",count,completed);
}
int main(int argc,char **argv) {
  synthetic();
  for (int i=1; i<argc; ++i) {
    FILE *f = fopen(argv[i],"rb");
    assert(f);
    replay(f);
    fclose(f);
  }
  puts("Artwork PASS");
}
