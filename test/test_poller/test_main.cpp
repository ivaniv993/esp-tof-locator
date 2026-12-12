#include <unity.h>

#include "../helpers/fakes.h"
#include "phy.h"
#include "poller.h"

using fakes::CaptureOutput;
using fakes::contains;
using fakes::FakeRadio;
using ranging::PollEvent;
using ranging::Poller;

namespace {

constexpr double kBw = 1625.0;

ranging::PollerConfig makeConfig(size_t count, uint8_t samples = 3) {
  ranging::PollerConfig c;
  for (size_t i = 0; i < count; ++i) {
    c.targets[i].id = static_cast<long>(i + 1);
    c.targets[i].address = static_cast<uint32_t>(100 + i + 1);
  }
  c.count = count;
  c.samples = samples;
  c.bwKhz = kBw;
  c.periodMs = 500;
  c.timeoutMs = 20;
  return c;
}

// Polls every millisecond from *now until an event (or `limit` ms pass).
PollEvent runUntilEvent(Poller& poller, uint32_t* now, CaptureOutput& out, uint32_t limit = 5000) {
  for (uint32_t i = 0; i < limit; ++i, ++*now) {
    const PollEvent e = poller.poll(*now, out);
    if (e != PollEvent::None) return e;
  }
  return PollEvent::None;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_median() {
  int32_t odd[] = {5, 1, 9, 3, 7};
  TEST_ASSERT_EQUAL_DOUBLE(5.0, ranging::median(odd, 5));
  TEST_ASSERT_EQUAL_INT32(1, odd[0]);  // sorted in place
  int32_t even[] = {4, 1, 3, 2};
  TEST_ASSERT_EQUAL_DOUBLE(2.5, ranging::median(even, 4));
  int32_t one[] = {-3};
  TEST_ASSERT_EQUAL_DOUBLE(-3.0, ranging::median(one, 1));
}

void test_cycle_visits_all_beacons_with_median() {
  FakeRadio radio;
  // beacon 1 (address 101) has one multipath outlier among three samples
  int call = 0;
  radio.rawFor = [&call](uint32_t address) {
    if (address == 101) {
      ++call;
      return call == 2 ? fakes::rawForMeters(30.0, kBw) : fakes::rawForMeters(10.0, kBw);
    }
    return fakes::rawForMeters(20.0, kBw);
  };
  Poller poller(radio);
  ranging::PollerConfig c = makeConfig(2);
  c.targets[1].offsetM = 0.5;
  poller.configure(c);
  CaptureOutput out;
  uint32_t now = 0;

  TEST_ASSERT_EQUAL(PollEvent::Cycle, runUntilEvent(poller, &now, out));
  TEST_ASSERT_EQUAL(6, radio.masterStarts);
  TEST_ASSERT_EQUAL_UINT(2, poller.rangeCount());
  const ranging::BeaconRange& b1 = poller.ranges()[0];
  TEST_ASSERT_TRUE(b1.ok);
  TEST_ASSERT_EQUAL(3, b1.good);
  TEST_ASSERT_DOUBLE_WITHIN(0.03, 10.0, b1.meters);  // outlier rejected by the median
  TEST_ASSERT_DOUBLE_WITHIN(0.05, 20.0, b1.spread);
  const ranging::BeaconRange& b2 = poller.ranges()[1];
  TEST_ASSERT_DOUBLE_WITHIN(0.03, 19.5, b2.meters);  // offset applied
  TEST_ASSERT_DOUBLE_WITHIN(0.03, 20.0, b2.rawMeters);

  const auto ranges = out.ofType("range");
  TEST_ASSERT_EQUAL_UINT(2, ranges.size());
  TEST_ASSERT_TRUE(contains(ranges[0], "\"beacon\":1"));
  TEST_ASSERT_TRUE(contains(ranges[0], "\"n\":3,\"of\":3"));
  TEST_ASSERT_TRUE(contains(ranges[0], "\"ok\":true"));
  TEST_ASSERT_EQUAL_UINT32(1, poller.cycles());
}

void test_unresponsive_beacon_is_skipped_quickly() {
  FakeRadio radio;
  radio.dead.insert(102);
  radio.rawFor = [](uint32_t) { return fakes::rawForMeters(5.0, kBw); };
  Poller poller(radio);
  poller.configure(makeConfig(3, 5));
  CaptureOutput out;
  uint32_t now = 0;
  TEST_ASSERT_EQUAL(PollEvent::Cycle, runUntilEvent(poller, &now, out));
  // 5 + 2 (skipped after two failures) + 5
  TEST_ASSERT_EQUAL(12, radio.masterStarts);
  TEST_ASSERT_FALSE(poller.ranges()[1].ok);
  TEST_ASSERT_EQUAL_STRING("timeout", poller.ranges()[1].err);
  TEST_ASSERT_TRUE(poller.ranges()[2].ok);
  TEST_ASSERT_TRUE(contains(out.ofType("range")[1], "\"n\":0,\"of\":2,\"ok\":false,\"err\":\"timeout\""));
}

void test_partial_failures_keep_sampling() {
  FakeRadio radio;
  radio.rawFor = [](uint32_t) { return fakes::rawForMeters(7.0, kBw); };
  // ok, timeout, timeout, ok: two failures after a success do not skip
  radio.script = {ranging::Event::MasterDone, ranging::Event::MasterTimeout, ranging::Event::MasterTimeout,
                  ranging::Event::MasterDone};
  Poller poller(radio);
  poller.configure(makeConfig(1, 4));
  CaptureOutput out;
  uint32_t now = 0;
  TEST_ASSERT_EQUAL(PollEvent::Cycle, runUntilEvent(poller, &now, out));
  TEST_ASSERT_EQUAL(4, radio.masterStarts);
  TEST_ASSERT_EQUAL(2, poller.ranges()[0].good);
  TEST_ASSERT_EQUAL(4, poller.ranges()[0].tried);
}

void test_period_and_pause() {
  FakeRadio radio;
  Poller poller(radio);
  poller.configure(makeConfig(1, 1));
  CaptureOutput out;
  uint32_t now = 1000;
  TEST_ASSERT_EQUAL(PollEvent::Cycle, runUntilEvent(poller, &now, out));
  const uint32_t firstEnd = now;
  ++now;
  TEST_ASSERT_EQUAL(PollEvent::Cycle, runUntilEvent(poller, &now, out));
  TEST_ASSERT_TRUE(now - firstEnd >= 490);  // next cycle starts 500 ms after the first
  TEST_ASSERT_TRUE(now - firstEnd <= 510);

  ranging::PollerConfig c = makeConfig(1, 1);
  c.periodMs = 0;
  poller.configure(c);
  ++now;
  TEST_ASSERT_EQUAL(PollEvent::None, runUntilEvent(poller, &now, out, 2000));
}

void test_radio_start_failure_is_reported() {
  FakeRadio radio;
  radio.startOk = false;
  Poller poller(radio);
  poller.configure(makeConfig(1, 5));
  CaptureOutput out;
  uint32_t now = 0;
  TEST_ASSERT_EQUAL(PollEvent::Cycle, runUntilEvent(poller, &now, out));
  TEST_ASSERT_EQUAL(2, radio.masterStarts);
  TEST_ASSERT_TRUE(contains(out.last(), "\"err\":\"radio error\",\"code\":-707"));
}

void test_calibration_interrupts_and_resumes() {
  FakeRadio radio;
  radio.rawFor = [](uint32_t address) { return fakes::rawForMeters(address == 103 ? 5.4 : 9.0, kBw); };
  Poller poller(radio);
  poller.configure(makeConfig(2, 3));
  CaptureOutput out;
  uint32_t now = 0;
  poller.poll(now++, out);  // cycle in progress
  TEST_ASSERT_TRUE(poller.calibrate(3, 103, 5.0, 10));
  TEST_ASSERT_TRUE(poller.calibrating());
  TEST_ASSERT_FALSE(poller.calibrate(3, 103, 5.0, 0));
  TEST_ASSERT_FALSE(poller.calibrate(3, 103, -1.0, 5));

  TEST_ASSERT_EQUAL(PollEvent::Calibration, runUntilEvent(poller, &now, out));
  const ranging::Calibration& cal = poller.calibration();
  TEST_ASSERT_TRUE(cal.ok);
  TEST_ASSERT_EQUAL(3, cal.id);
  TEST_ASSERT_EQUAL(10, cal.good);
  TEST_ASSERT_DOUBLE_WITHIN(0.03, 5.4, cal.measuredM);
  TEST_ASSERT_DOUBLE_WITHIN(0.03, 0.4, cal.offsetM);
  TEST_ASSERT_FALSE(poller.calibrating());

  // cycling resumes right away
  TEST_ASSERT_EQUAL(PollEvent::Cycle, runUntilEvent(poller, &now, out));
  TEST_ASSERT_EQUAL_UINT(2, poller.rangeCount());
}

void test_calibration_of_dead_beacon_gives_up() {
  FakeRadio radio;
  radio.dead.insert(104);
  Poller poller(radio);
  ranging::PollerConfig c = makeConfig(1, 3);
  c.periodMs = 0;  // calibration works while paused
  poller.configure(c);
  CaptureOutput out;
  uint32_t now = 0;
  TEST_ASSERT_TRUE(poller.calibrate(4, 104, 3.0, 20));
  TEST_ASSERT_EQUAL(PollEvent::Calibration, runUntilEvent(poller, &now, out));
  TEST_ASSERT_FALSE(poller.calibration().ok);
  TEST_ASSERT_EQUAL(Poller::kCalibrationGiveUp, poller.calibration().tried);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_median);
  RUN_TEST(test_cycle_visits_all_beacons_with_median);
  RUN_TEST(test_unresponsive_beacon_is_skipped_quickly);
  RUN_TEST(test_partial_failures_keep_sampling);
  RUN_TEST(test_period_and_pause);
  RUN_TEST(test_radio_start_failure_is_reported);
  RUN_TEST(test_calibration_interrupts_and_resumes);
  RUN_TEST(test_calibration_of_dead_beacon_gives_up);
  return UNITY_END();
}
