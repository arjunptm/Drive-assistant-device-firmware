#include "../keychain_os/navigation.h"
#include "../keychain_os/appearance.h"
#include "../keychain_os/perimeter.h"
#include "../keychain_os/frame.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <cmath>
#include <algorithm>

static uint16_t pixels[nav::side * nav::side];
static LiveData data;
static nav::View previous;
static int frames;

static void send(const std::string &line) {
  assert(data.apply(reinterpret_cast<const uint8_t *>(line.c_str()), line.size(), 0));
}
static void show(const char *name, bool connected = true, bool awaiting = false) {
  const auto next = nav::present(connected, data.navigation, awaiting, 509);
  if (next == previous) {
    assert(!name);
    return;
  }
  assert(name && nav::render(pixels, next));
  ++frames;
  previous = next;
  for (int y = 0; y < nav::side; ++y)
    for (int x = 0; x < nav::side; ++x)
      if (pixels[y * nav::side + x] == 0xffff)
        assert(std::hypot(x - 232.5, y - 232.5) < 220);
  auto *f = fopen((std::string(name) + ".rgb565").c_str(), "wb");
  assert(f && fwrite(pixels, 1, sizeof pixels, f) == sizeof pixels && !fclose(f));
}

int main() {
  using namespace nav;
  assert(!render(nullptr, previous));
  assert(parseDistance("2 mi").fraction == 0 && parseDistance("1.9 mi").fraction == 0);
  auto ring = [](const char *d, double fraction) {
    const auto parsed = parseDistance(d);
    assert(parsed.valid() && fabs(parsed.fraction - fraction) < .0001);
  };
  ring("2000 ft", 0);
  ring("0.4 mi", 0);
  ring("0.3 mi", .1386667);
  ring("0.2 mi", .3146667);
  ring("0.1 mi", .4906667);
  ring("500 ft", .50);
  ring("400 ft", .60);
  ring("300 ft", .70);
  ring("250 ft", .75);
  ring("200 ft", .80);
  ring("100 ft", .90);
  ring("50 ft", .95);
  ring("0 ft", 1);
  ring("609.6 m", 0);
  ring("0,3048 km", 1. / 3);
  ring("76.2 m", .75);
  ring("30.48 m", .9);
  assert(parseDistance("501 ft").fraction < parseDistance("500 ft").fraction);
  assert(parseDistance("499 ft").fraction > parseDistance("500 ft").fraction);
  assert(parseDistance("500ft").fraction == .5f);
  assert(parseDistance("0 m").fraction == 1);
  assert(fabs(parseDistance("0,1524 km").fraction - .5f) < .001f);
  ring("0.125 mi", 1340. / 3000);
  assert(fabs(parseDistance(" 152.4 M ").fraction - .5f) < .001f);
  for (auto d : {"", "-1 m", "near", "400", "1. m", "1.2.3 km", "5 mi now", "NaN km",
                 "1,000 ft", "1.250 m", "1000 miles", "1e3 ft", "1|", "1,2,3ft", "123456789 m"})
    assert(!parseDistance(d).valid());
  appearance::Brightness b;
  b.restore(0);
  assert(b.value() == 64 && !b.due(10000));
  b.restore(208);
  assert(b.step(345, 230, 100) && b.value() == 255 && !b.step(345, 230, 200));
  assert(!b.due(1599) && b.due(1600));
  assert(b.step(103, 230, 1700) && !b.due(5000));
  assert(!b.step(220, 230, 6000) && !b.step(320, 300, 6000));
  while (b.step(100, 230, 0xfffffff0u)) {}
  assert(b.value() == 24 && b.due(1600));
  b.failed = true;
  assert(!b.due(3000));

  send("Nturn-left|0.4 mi|Juniper Way");
  show("01-left");
  auto unchanged = previous;
  send("Mplay|Fictional track|Sample artist");
  show(nullptr);
  send("Nturn-left|0.4 mi|Juniper Way");
  show(nullptr);
  assert(frames == 1 && previous == unchanged);
  const std::string road = "North Arbor Heights Memorial Parkway East";
  for (int feet : {1200, 1000, 750, 500, 100, 600}) {
    send("Nturn-right|" + std::to_string(feet) + " ft|" + road);
    show(("02-" + std::to_string(feet)).c_str());
    assert(!strcmp(previous.street, road.c_str()));
    const float expected = feet > 500 ? (2000 - feet) / 3000.f : 1.f - feet / 1000.f;
    assert(fabs(previous.distance.fraction - expected) < .001);
  }
  send("Nslight-left|125 ft|Exit 28B for I-480 North toward Willow Springs West");
  show("03-exit");
  const auto stable = previous;
  send("Nslight-left|125 ft|Cedar Run");
  show("04-slight");
  static uint16_t reference[side * side];
  assert(render(reference, stable));
  assert(!memcmp(reference + 150 * side, pixels + 150 * side, (side - 150) * side * 2));
  send("Nslight-right|700 ft|Exit 42B toward Fictional Observatory and North Example District / I-98 West");
  show("04-highway");
  assert(strstr(previous.street, "I-98 West"));
  send("Nsharp-right|75 m|Pinecrest Bend");
  show("05-sharp");
  send("Nmerge|0,2 km|Route 67 South");
  show("06-merge");
  send("Nuturn|0 ft|Brook Loop");
  show("07-uturn");
  // No inferred right-hand return for an unsided maneuver.
  assert(pixels[275 * side + 273] == 0);
  static uint8_t alpha[artworkSide * artworkSide];
  assert(render(reference, previous, alpha));
  assert(!memcmp(reference, pixels, sizeof pixels));
  for (int i = 0; i < artworkSide * artworkSide; ++i)
    alpha[i] = i % artworkSide < 60 ? 127 : 255;
  assert(render(reference, previous, alpha));
  assert(reference[150 * side + 150] == edge::rgb(127, 127, 127));
  assert(reference[315 * side + 315] == 0xffff);
  for (int i = 0; i < side * side; ++i) {
    int x = i % side, y = i / side;
    if (x < 150 || y < 150 || x >= 316 || y >= 316)
      assert(reference[i] == pixels[i]);
  }
  memset(alpha, 0, sizeof alpha);
  for (int y = 10; y < 110; ++y) memset(alpha + y * artworkSide + 25, 255, 50);
  assert(render(reference, previous, alpha));
  assert(reference[150 * side + 191] == 0xffff);
  assert(reference[315 * side + 273] == 0xffff);
  assert(!reference[200 * side + 190] && !reference[200 * side + 274]);
  send("Nroundabout|50 m|Sunset Square");
  show("08-roundabout");
  send("Nstraight|bad|Copper Valley Road");
  show("09-no-distance");
  assert(!previous.distance.valid() && previous.distance.fraction == 0);
  send("Nstraight||Copper Valley Road");
  show(nullptr);
  send("Nunknown|300 ft|Exit 7 toward Hawthorn");
  show("10-unknown");
  assert(previous.symbol == Symbol::Text);
  send("Nend||");
  show("11-waiting");
  assert(previous.status == Status::Waiting && !*previous.street);
  send("Nturn-right|250 ft|Mock Drive");
  show("12-live");
  data.clearPrivate();
  show("13-offline", false, true);
  assert(previous.status == Status::Offline && !*previous.street && !previous.distance.valid());
  assert(render(reference, previous, alpha));
  assert(!memcmp(reference, pixels, sizeof pixels));
  show("14-reconnect", true, true);
  assert(previous.status == Status::Reconnected && !*previous.street);
  send("Nslight-right|30 m|Sequoia Heights");
  show("15-recovered");
  assert(previous.status == Status::Guiding);
  const std::string prefix = "Nsharp-left|25 m|Exit 16B ";
  const std::string suffix = " Route 682 East";
  send(prefix + std::string(193 - prefix.size() - suffix.size(), 'W') + suffix);
  show("16-overflow");
  assert(strlen(previous.street) == 192 - strlen("sharp-left|25 m|"));
  send("Nstraight|0.1 mi|Northbound Expressway");
  show("17-straight");
  memset(reference, 0, sizeof reference);
  memset(pixels, 0, sizeof pixels);
  edge::paint(reference, side, .875f);
  edge::paint(pixels, side, 1);
  int lit = 0, total = 0;
  for (int i = 0; i < side * side; ++i) {
    int x = i % side, y = i / side;
    double radius = std::hypot(x - 232.5, y - 232.5);
    if (radius < 220 || radius > 233) {
      assert(!pixels[i] && !reference[i]);
      continue;
    }
    assert(pixels[i] && reference[i]);
    ++total;
    if (reference[i] != edge::track) {
      assert(reference[i] == pixels[i]);
      ++lit;
    }
  }
  assert(fabs(double(lit) / total - .875) < .001);
  assert(pixels[233] == edge::ice && pixels[232] != edge::ice);
  assert(edge::gradient(.75f) == edge::ice && edge::gradient(.8f) != edge::ice);
  printf("Navigation PASS (%d synthetic RGB565 frames)\n", frames);
}
