#include "../keychain_os/frame.h"
#include <cassert>

int main() {
  LiveData data;
  auto send = [&](const char *s) { return data.apply(reinterpret_cast<const uint8_t *>(s), strlen(s), 123); };
  assert(send("Nturn-right|200 m|Example Lane"));
  assert(send("Mplay|Example track|Example artist"));
  assert(!send("Nmissing fields"));
  assert(!send("Ntoo|many|fields|here"));
  assert(!send("Xbad||"));
  assert(!strcmp(data.navigation, "turn-right|200 m|Example Lane"));
  assert(send("Nend||") && !*data.navigation && *data.media);
  const uint8_t midnight[] = {'T',0,0,0}, invalid[] = {'T',1,0x51,0x80};
  const uint8_t premature[] = {'N','x','|','|'};
  assert(!data.startWithClock(premature, sizeof(premature), 100) && !data.hasTime);
  assert(!data.startWithClock(midnight, 3, 100) && !data.hasTime);
  assert(!data.startWithClock(invalid, 4, 100) && !data.hasTime);
  assert(data.startWithClock(midnight, 4, 123) && data.hasTime && data.clockAt == 123);
  assert(!data.apply(invalid, 4, 456) && data.clockAt == 123);
  assert(send("Mnone||") && !*data.media);
  assert(send("Nstraight|100 m|Example Road") && send("Mpause|Track|Artist"));
  data.clearPrivate();
  assert(!*data.navigation && !*data.media && data.hasTime);
}
