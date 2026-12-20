#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

#include "../helpers/fakes.h"
#include "cli.h"
#include "geo.h"
#include "locator.h"
#include "settings.h"
#include "store.h"

using fakes::CaptureOutput;
using fakes::contains;
using fakes::FakeRadio;
using fakes::MemoryStorage;

namespace {

constexpr double kBw = 1625.0;

// Tag at (tx, ty); beacons 1..4 on a 20 m square. Raw values follow the true
// distances plus a per-beacon bias.
struct Rig {
  MemoryStorage storage;
  config::Store store{config::kTag, storage};
  FakeRadio radio;
  locator::Locator loc{radio, store};
  cli::Shell shell;
  CaptureOutput out;
  uint32_t now = 0;
  double tx = 6.0, ty = 14.0;
  double bias[9] = {0};

  Rig() {
    store.registerCommands(shell);
    loc.registerCommands(shell);
    run("beacon 1 pos 0 0");
    run("beacon 2 pos 20 0");
    run("beacon 3 pos 20 20");
    run("beacon 4 pos 0 20");
    radio.rawFor = [this](uint32_t address) {
      const long id = static_cast<long>(address - config::beaconAddress(0));
      const config::BeaconEntry& b = store.settings().beacon[id - 1];
      const double d = sqrt((tx - b.x) * (tx - b.x) + (ty - b.y) * (ty - b.y)) + bias[id];
      return fakes::rawForMeters(d, kBw);
    };
    loc.applySettings();
  }

  void run(const char* line) {
    char buf[cli::Shell::kMaxLine + 1];
    strncpy(buf, line, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    shell.execute(buf, out);
  }

  // Polls until a line of `type` appears (or a time limit).
  bool runUntil(const char* type, uint32_t limitMs = 5000) {
    const size_t before = out.ofType(type).size();
    for (uint32_t i = 0; i < limitMs; ++i, ++now) {
      loc.poll(now, out);
      if (out.ofType(type).size() > before) return true;
    }
    return false;
  }
};

}  // namespace

void setUp() {}
void tearDown() {}

void test_position_from_four_beacons() {
  Rig rig;
  TEST_ASSERT_TRUE(rig.runUntil("position"));
  TEST_ASSERT_EQUAL_UINT(4, rig.out.ofType("range").size());
  const solver::Fix& f = rig.loc.fix();
  TEST_ASSERT_TRUE(f.ok);
  TEST_ASSERT_DOUBLE_WITHIN(0.05, 6.0, f.x);
  TEST_ASSERT_DOUBLE_WITHIN(0.05, 14.0, f.y);
  const std::string pos = rig.out.ofType("position").back();
  TEST_ASSERT_TRUE(contains(pos, "\"n\":4"));
  TEST_ASSERT_TRUE(contains(pos, "\"ok\":true"));
  TEST_ASSERT_FALSE(contains(pos, "\"lat\""));  // no origin set
}

void test_disabled_and_dead_beacons() {
  Rig rig;
  rig.run("beacon 4 off");
  rig.radio.dead.insert(config::beaconAddress(3));
  rig.loc.applySettings();
  TEST_ASSERT_TRUE(rig.runUntil("position"));
  const std::string pos = rig.out.ofType("position").back();
  TEST_ASSERT_TRUE(contains(pos, "\"n\":2,\"ok\":false,\"err\":\"need 3 beacons\""));
  for (uint32_t a : rig.radio.started) TEST_ASSERT_NOT_EQUAL(config::beaconAddress(4), a);
}

void test_latlon_output_with_origin() {
  Rig rig;
  rig.run("set olat 50.45");
  rig.run("set olon 30.52");
  rig.loc.applySettings();
  TEST_ASSERT_TRUE(rig.runUntil("position"));
  const std::string pos = rig.out.ofType("position").back();
  TEST_ASSERT_TRUE(contains(pos, "\"lat\":50.4501"));  // 14 m north of 50.45
  TEST_ASSERT_TRUE(contains(pos, "\"lon\":30.5200"));  // 6 m east of 30.52

  // A reference point 3 m east of the true tag position: err ~ 3 m.
  geo::Origin origin;
  origin.lat = 50.45;
  origin.lon = 30.52;
  geo::Enu e;
  e.e = rig.tx + 3.0;
  e.n = rig.ty;
  const geo::Geodetic g = geo::fromEnu(origin, e);
  char cmd[96];
  snprintf(cmd, sizeof(cmd), "ref %.8f %.8f", g.lat, g.lon);
  rig.run(cmd);
  const std::string ref = rig.out.ofType("ref").back();
  TEST_ASSERT_TRUE(contains(ref, "\"fix_x\":"));
  const size_t at = ref.find("\"err\":");
  TEST_ASSERT_TRUE(at != std::string::npos);
  TEST_ASSERT_DOUBLE_WITHIN(0.1, 3.0, atof(ref.c_str() + at + 6));
}

void test_calibration_sets_offset_and_improves_fix() {
  Rig rig;
  rig.bias[2] = 0.8;  // beacon 2 measures 0.8 m too long
  // Calibrate beacon 2 at a known 5 m: place the tag 5 m from it.
  rig.tx = 15.0;
  rig.ty = 0.0;
  rig.run("calibrate 2 5");
  TEST_ASSERT_TRUE(contains(rig.out.last(), "\"started\":true"));
  TEST_ASSERT_TRUE(rig.runUntil("calibration"));
  const std::string cal = rig.out.ofType("calibration").back();
  TEST_ASSERT_TRUE(contains(cal, "\"ok\":true"));
  TEST_ASSERT_DOUBLE_WITHIN(0.03, 0.8, rig.store.settings().beacon[1].offset);
  TEST_ASSERT_TRUE(rig.store.dirty());

  rig.loc.applySettings();  // what the firmware does after a settings change
  rig.tx = 6.0;
  rig.ty = 14.0;
  TEST_ASSERT_TRUE(rig.runUntil("position"));
  TEST_ASSERT_DOUBLE_WITHIN(0.05, 6.0, rig.loc.fix().x);
  TEST_ASSERT_DOUBLE_WITHIN(0.05, 14.0, rig.loc.fix().y);
}

void test_beacon_commands() {
  Rig rig;
  rig.out.lines.clear();
  rig.run("beacon");
  TEST_ASSERT_EQUAL_UINT(config::kMaxBeaconId, rig.out.ofType("beacon").size());
  TEST_ASSERT_TRUE(contains(rig.out.lines[2], "\"n\":3,\"on\":true,\"x\":20.000,\"y\":20.000"));
  TEST_ASSERT_TRUE(contains(rig.out.last(), "\"count\":8"));

  rig.run("beacon 2 pos 1.5 -2 3");
  TEST_ASSERT_TRUE(contains(rig.out.last(), "\"x\":1.500,\"y\":-2.000,\"z\":3.000"));
  rig.run("beacon 9");
  TEST_ASSERT_TRUE(contains(rig.out.last(), "\"err\":\"beacon number 1..8\""));
  rig.run("beacon 2 pos 1");
  TEST_ASSERT_TRUE(contains(rig.out.last(), "\"ok\":false"));
  rig.run("beacon 2 geo 50.45 30.52");
  TEST_ASSERT_TRUE(contains(rig.out.last(), "\"err\":\"set olat/olon first\""));

  rig.run("set olat 50.45");
  rig.run("set olon 30.52");
  rig.run("beacon 2 geo 50.45009 30.52");  // ~10 m north of the origin
  TEST_ASSERT_TRUE(contains(rig.out.last(), "\"ok\":true"));
  TEST_ASSERT_DOUBLE_WITHIN(0.05, 10.01, rig.store.settings().beacon[1].y);
  TEST_ASSERT_DOUBLE_WITHIN(0.01, 0.0, rig.store.settings().beacon[1].x);
  // The third value is the antenna height, never a GNSS altitude.
  rig.run("beacon 3 geo 50.45 30.52014 1.8");  // ~10 m east of the origin
  TEST_ASSERT_TRUE(contains(rig.out.last(), "\"ok\":true"));
  TEST_ASSERT_DOUBLE_WITHIN(0.05, 9.95, rig.store.settings().beacon[2].x);
  TEST_ASSERT_DOUBLE_WITHIN(0.001, 1.8, rig.store.settings().beacon[2].z);

  // Reference point from the phone: local x/y, distance to the last fix.
  rig.run("ref 50.45 30.52 3.5 P1");
  TEST_ASSERT_TRUE(contains(rig.out.lines[rig.out.lines.size() - 2], "\"type\":\"ref\""));
  TEST_ASSERT_TRUE(contains(rig.out.lines[rig.out.lines.size() - 2], "\"acc\":3.5,\"label\":\"P1\",\"x\":0.000,\"y\":0.000"));
  TEST_ASSERT_TRUE(contains(rig.out.last(), "\"ok\":true"));
  rig.run("ref 50.45");
  TEST_ASSERT_TRUE(contains(rig.out.last(), "\"ok\":false"));
  rig.run("ref 50.45 30.52 2 a_very_long_label_x");
  TEST_ASSERT_TRUE(contains(rig.out.last(), "\"err\":\"label too long\""));

  rig.run("beacon 6 on");
  TEST_ASSERT_EQUAL(1, rig.store.settings().beacon[5].on);
  rig.run("calibrate 2");
  TEST_ASSERT_TRUE(contains(rig.out.last(), "\"ok\":false"));
  rig.run("calibrate 2 5 33");
  TEST_ASSERT_TRUE(contains(rig.out.last(), "\"ok\":false"));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_position_from_four_beacons);
  RUN_TEST(test_disabled_and_dead_beacons);
  RUN_TEST(test_latlon_output_with_origin);
  RUN_TEST(test_calibration_sets_offset_and_improves_fix);
  RUN_TEST(test_beacon_commands);
  return UNITY_END();
}
