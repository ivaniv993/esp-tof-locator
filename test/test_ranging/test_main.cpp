#include <string.h>
#include <unity.h>

#include <deque>
#include <string>
#include <vector>

#include "phy.h"
#include "ranging.h"

namespace {

struct CaptureOutput : telemetry::Output {
  std::vector<std::string> lines;
  void line(const char* text) override { lines.emplace_back(text); }
};

bool contains(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

// Scripted radio: each poll() pops the next event (None when empty).
struct FakeRadio : ranging::Radio {
  bool startOk = true;
  int masterStarts = 0;
  int slaveStarts = 0;
  int aborts = 0;
  uint32_t lastAddress = 0;
  std::deque<ranging::Event> events;
  ranging::Result result;

  bool startMaster(uint32_t a) override {
    ++masterStarts;
    lastAddress = a;
    return startOk;
  }
  bool startSlave(uint32_t a) override {
    ++slaveStarts;
    lastAddress = a;
    return startOk;
  }
  ranging::Event poll(ranging::Result* r) override {
    if (events.empty()) return ranging::Event::None;
    const ranging::Event e = events.front();
    events.pop_front();
    if (e == ranging::Event::MasterDone && r != nullptr) *r = result;
    return e;
  }
  void abort() override { ++aborts; }
  int lastError() const override { return -707; }
};

ranging::MasterConfig masterConfig() {
  ranging::MasterConfig c;
  c.beacon = 2;
  c.address = 0x544F4602u;
  c.bwKhz = 1625.0;
  c.offsetM = 0.5;
  c.periodMs = 100;
  c.timeoutMs = 20;
  return c;
}

}  // namespace

void setUp() {}
void tearDown() {}

// ------------------------------------------------------------- phy ----

void test_raw_to_meters() {
  // d = raw * 150 / (4096 * BW[MHz])
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 150.0 / 1.625, ranging::rawToMeters(4096, 1625.0));
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 0.0, ranging::rawToMeters(0, 812.5));
  TEST_ASSERT_TRUE(ranging::rawToMeters(-100, 1625.0) < 0.0);  // short distances can be negative
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 2.0 * ranging::rawToMeters(1000, 812.5), ranging::rawToMeters(1000, 406.25));
}

void test_symbol_and_master_timing() {
  TEST_ASSERT_DOUBLE_WITHIN(0.01, 39.38, ranging::symbolUs(6, 1625.0));
  // datasheet 7.5.4.1: SF6, 1625 kHz, preamble 12 -> master TX 1.86 ms
  TEST_ASSERT_DOUBLE_WITHIN(5.0, 1860.0, ranging::masterTxUs(6, 1625.0));
  const uint32_t sw = ranging::masterSwitchUs(6, 1625.0, 0);
  TEST_ASSERT_TRUE(sw > ranging::masterTxUs(6, 1625.0));
  TEST_ASSERT_TRUE(sw < ranging::masterTxUs(6, 1625.0) + ranging::symbolUs(6, 1625.0));
  TEST_ASSERT_EQUAL_UINT32(sw + 100, ranging::masterSwitchUs(6, 1625.0, 100));
  TEST_ASSERT_EQUAL_UINT32(1, ranging::masterSwitchUs(6, 1625.0, -100000));
}

void test_exchange_timeout() {
  TEST_ASSERT_EQUAL_UINT32(20, ranging::exchangeTimeoutMs(6, 1625.0));  // floor
  const uint32_t slow = ranging::exchangeTimeoutMs(10, 406.25);
  TEST_ASSERT_TRUE(slow > 300 && slow < 1000);
  TEST_ASSERT_TRUE(ranging::exchangeTimeoutMs(9, 812.5) < slow);
}

void test_power_clamp() {
  TEST_ASSERT_EQUAL(5, ranging::clampChipPower(13, 5));
  TEST_ASSERT_EQUAL(3, ranging::clampChipPower(3, 5));
  TEST_ASSERT_EQUAL(-18, ranging::clampChipPower(-30, 5));
}

// ---------------------------------------------------------- Master ----

void test_master_reports_distance() {
  FakeRadio radio;
  radio.result.raw = 4096;
  radio.result.rssiRaw = 77;
  radio.result.sw = ranging::Switch::Timer;
  ranging::Master master(radio);
  master.configure(masterConfig());
  CaptureOutput out;

  master.poll(1000, out);  // starts at once
  TEST_ASSERT_EQUAL(1, radio.masterStarts);
  TEST_ASSERT_EQUAL_HEX32(0x544F4602u, radio.lastAddress);
  TEST_ASSERT_TRUE(master.busy());

  radio.events.push_back(ranging::Event::MasterDone);
  master.poll(1005, out);
  TEST_ASSERT_FALSE(master.busy());
  TEST_ASSERT_EQUAL_UINT(1, out.lines.size());
  TEST_ASSERT_EQUAL_STRING(
      "{\"type\":\"range\",\"beacon\":2,\"raw\":4096,\"m\":91.808,\"rssi_raw\":77,\"sw\":\"timer\",\"ok\":true}",
      out.lines[0].c_str());
  TEST_ASSERT_DOUBLE_WITHIN(1e-6, 150.0 / 1.625 - 0.5, master.lastMeters());
  TEST_ASSERT_EQUAL_UINT32(1, master.okCount());

  master.poll(1050, out);  // period 100 ms from start: not yet
  TEST_ASSERT_EQUAL(1, radio.masterStarts);
  master.poll(1100, out);
  TEST_ASSERT_EQUAL(2, radio.masterStarts);
}

void test_master_software_timeout() {
  FakeRadio radio;
  ranging::Master master(radio);
  master.configure(masterConfig());
  CaptureOutput out;
  master.poll(0, out);
  master.poll(19, out);
  TEST_ASSERT_TRUE(out.lines.empty());
  master.poll(20, out);
  TEST_ASSERT_EQUAL(1, radio.aborts);
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"range\",\"beacon\":2,\"ok\":false,\"err\":\"timeout\"}", out.lines[0].c_str());
  TEST_ASSERT_EQUAL_UINT32(1, master.failCount());
  TEST_ASSERT_FALSE(master.lastOk());
}

void test_master_chip_timeout_and_errors() {
  FakeRadio radio;
  ranging::Master master(radio);
  master.configure(masterConfig());
  CaptureOutput out;
  master.poll(0, out);
  radio.events.push_back(ranging::Event::MasterTimeout);
  master.poll(3, out);
  TEST_ASSERT_TRUE(contains(out.lines.back(), "\"err\":\"timeout\""));

  radio.startOk = false;
  master.poll(100, out);
  TEST_ASSERT_TRUE(contains(out.lines.back(), "\"err\":\"radio error\",\"code\":-707"));
  TEST_ASSERT_FALSE(master.busy());
  master.poll(150, out);  // waits for the next period after a failed start
  TEST_ASSERT_EQUAL(2, radio.masterStarts);
}

void test_master_slow_exchange_and_pause() {
  FakeRadio radio;
  ranging::Master master(radio);
  ranging::MasterConfig c = masterConfig();
  c.timeoutMs = 500;
  master.configure(c);
  CaptureOutput out;
  master.poll(0, out);
  radio.events.push_back(ranging::Event::MasterDone);
  master.poll(150, out);  // took longer than the period
  master.poll(151, out);  // next one starts right away
  TEST_ASSERT_EQUAL(2, radio.masterStarts);

  c.periodMs = 0;  // pause: aborts the running exchange
  master.configure(c);
  TEST_ASSERT_EQUAL(1, radio.aborts);
  master.poll(1000, out);
  TEST_ASSERT_EQUAL(2, radio.masterStarts);
}

void test_master_counter_wraparound() {
  FakeRadio radio;
  ranging::Master master(radio);
  master.configure(masterConfig());
  CaptureOutput out;
  const uint32_t t0 = 0xFFFFFFF0u;
  master.poll(t0, out);
  radio.events.push_back(ranging::Event::MasterDone);
  master.poll(t0 + 2, out);
  master.poll(t0 + 50, out);
  TEST_ASSERT_EQUAL(1, radio.masterStarts);
  master.poll(t0 + 100, out);  // wrapped past 0
  TEST_ASSERT_EQUAL(2, radio.masterStarts);
}

// ----------------------------------------------------------- Slave ----

void test_slave_rearms_after_each_event() {
  FakeRadio radio;
  ranging::Slave slave(radio);
  CaptureOutput out;
  slave.poll(0, out);  // not configured: nothing
  TEST_ASSERT_EQUAL(0, radio.slaveStarts);

  slave.configure(3, 0x544F4603u);
  slave.poll(0, out);
  TEST_ASSERT_EQUAL(1, radio.slaveStarts);
  TEST_ASSERT_EQUAL_HEX32(0x544F4603u, radio.lastAddress);
  TEST_ASSERT_TRUE(slave.armed());

  radio.events.push_back(ranging::Event::SlaveDone);
  slave.poll(1, out);
  TEST_ASSERT_FALSE(slave.armed());
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"response\",\"beacon\":3,\"count\":1}", out.lines.back().c_str());
  slave.poll(2, out);
  TEST_ASSERT_EQUAL(2, radio.slaveStarts);

  radio.events.push_back(ranging::Event::SlaveDiscard);
  slave.poll(3, out);
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"discard\",\"beacon\":3,\"count\":1}", out.lines.back().c_str());
  slave.poll(4, out);
  TEST_ASSERT_EQUAL(3, radio.slaveStarts);
  TEST_ASSERT_EQUAL_UINT32(1, slave.responses());
  TEST_ASSERT_EQUAL_UINT32(1, slave.discards());
}

void test_slave_retries_failed_start() {
  FakeRadio radio;
  radio.startOk = false;
  ranging::Slave slave(radio);
  slave.configure(1, 0x544F4601u);
  CaptureOutput out;
  slave.poll(10, out);
  TEST_ASSERT_EQUAL_UINT(1, out.lines.size());
  TEST_ASSERT_TRUE(contains(out.lines[0], "\"code\":-707"));
  slave.poll(500, out);  // waits kRetryMs
  TEST_ASSERT_EQUAL(1, radio.slaveStarts);
  slave.poll(10 + ranging::Slave::kRetryMs, out);
  TEST_ASSERT_EQUAL(2, radio.slaveStarts);
  TEST_ASSERT_EQUAL_UINT(1, out.lines.size());  // error reported once
  radio.startOk = true;
  slave.poll(10 + 2 * ranging::Slave::kRetryMs, out);
  TEST_ASSERT_TRUE(slave.armed());
}

void test_slave_reconfigure_aborts() {
  FakeRadio radio;
  ranging::Slave slave(radio);
  CaptureOutput out;
  slave.configure(1, 0x544F4601u);
  slave.poll(0, out);
  slave.configure(2, 0x544F4602u);
  TEST_ASSERT_EQUAL(1, radio.aborts);
  slave.poll(1, out);
  TEST_ASSERT_EQUAL_HEX32(0x544F4602u, radio.lastAddress);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_raw_to_meters);
  RUN_TEST(test_symbol_and_master_timing);
  RUN_TEST(test_exchange_timeout);
  RUN_TEST(test_power_clamp);
  RUN_TEST(test_master_reports_distance);
  RUN_TEST(test_master_software_timeout);
  RUN_TEST(test_master_chip_timeout_and_errors);
  RUN_TEST(test_master_slow_exchange_and_pause);
  RUN_TEST(test_master_counter_wraparound);
  RUN_TEST(test_slave_rearms_after_each_event);
  RUN_TEST(test_slave_retries_failed_start);
  RUN_TEST(test_slave_reconfigure_aborts);
  return UNITY_END();
}
