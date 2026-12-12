#include <unity.h>

#include "../helpers/fakes.h"
#include "phy.h"
#include "ranging.h"

using fakes::CaptureOutput;
using fakes::contains;
using fakes::FakeRadio;
using ranging::Master;

void setUp() {}
void tearDown() {}

// ------------------------------------------------------------- phy ----

void test_raw_to_meters() {
  // d = raw * 150 / (4096 * BW[MHz])
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 150.0 / 1.625, ranging::rawToMeters(4096, 1625.0));
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 0.0, ranging::rawToMeters(0, 812.5));
  TEST_ASSERT_TRUE(ranging::rawToMeters(-100, 1625.0) < 0.0);  // short distances can be negative
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, 2.0 * ranging::rawToMeters(1000, 812.5), ranging::rawToMeters(1000, 406.25));
  TEST_ASSERT_DOUBLE_WITHIN(0.02, 12.0, ranging::rawToMeters(fakes::rawForMeters(12.0, 1625.0), 1625.0));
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

void test_master_done() {
  FakeRadio radio;
  radio.rawFor = [](uint32_t) { return 4096; };
  radio.result.rssiRaw = 77;
  radio.result.sw = ranging::Switch::Timer;
  Master master(radio);
  TEST_ASSERT_EQUAL(Master::Status::Idle, master.poll(0));
  TEST_ASSERT_TRUE(master.start(0x544F4602u, 1000, 20));
  TEST_ASSERT_TRUE(master.busy());
  TEST_ASSERT_EQUAL_HEX32(0x544F4602u, radio.lastAddress);
  TEST_ASSERT_EQUAL(Master::Status::Done, master.poll(1001));
  TEST_ASSERT_FALSE(master.busy());
  TEST_ASSERT_EQUAL_INT32(4096, master.result().raw);
  TEST_ASSERT_EQUAL_INT32(77, master.result().rssiRaw);
  TEST_ASSERT_EQUAL_STRING("timer", ranging::switchName(master.result().sw));
  TEST_ASSERT_EQUAL(Master::Status::Idle, master.poll(1002));
}

void test_master_software_timeout() {
  FakeRadio radio;
  radio.script = {ranging::Event::None, ranging::Event::None};
  Master master(radio);
  master.start(1, 0, 20);
  TEST_ASSERT_EQUAL(Master::Status::Busy, master.poll(19));
  radio.script = {ranging::Event::None};
  TEST_ASSERT_EQUAL(Master::Status::Failed, master.poll(20));
  TEST_ASSERT_EQUAL_STRING("timeout", master.error());
  TEST_ASSERT_EQUAL(1, radio.aborts);
}

void test_master_chip_timeout_and_errors() {
  FakeRadio radio;
  radio.dead.insert(7);
  Master master(radio);
  master.start(7, 0, 20);
  TEST_ASSERT_EQUAL(Master::Status::Failed, master.poll(1));
  TEST_ASSERT_EQUAL_STRING("timeout", master.error());

  radio.startOk = false;
  TEST_ASSERT_FALSE(master.start(1, 2, 20));
  TEST_ASSERT_EQUAL_STRING("radio error", master.error());
  TEST_ASSERT_EQUAL(-707, master.errorCode());
  TEST_ASSERT_FALSE(master.busy());

  radio.startOk = true;
  master.start(1, 3, 20);
  radio.script = {ranging::Event::SlaveDone};  // nonsense on a master
  TEST_ASSERT_EQUAL(Master::Status::Failed, master.poll(4));
  TEST_ASSERT_EQUAL_STRING("radio error", master.error());
}

void test_master_wraparound_timeout() {
  FakeRadio radio;
  Master master(radio);
  const uint32_t t0 = 0xFFFFFFF0u;
  master.start(1, t0, 20);
  radio.script = {ranging::Event::None};
  TEST_ASSERT_EQUAL(Master::Status::Busy, master.poll(t0 + 19));  // wrapped past 0
  radio.script = {ranging::Event::None};
  TEST_ASSERT_EQUAL(Master::Status::Failed, master.poll(t0 + 20));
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

  radio.script = {ranging::Event::SlaveDone};
  slave.poll(1, out);
  TEST_ASSERT_FALSE(slave.armed());
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"response\",\"beacon\":3,\"count\":1}", out.last().c_str());
  slave.poll(2, out);
  TEST_ASSERT_EQUAL(2, radio.slaveStarts);

  radio.script = {ranging::Event::SlaveDiscard};
  slave.poll(3, out);
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"discard\",\"beacon\":3,\"count\":1}", out.last().c_str());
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
  RUN_TEST(test_master_done);
  RUN_TEST(test_master_software_timeout);
  RUN_TEST(test_master_chip_timeout_and_errors);
  RUN_TEST(test_master_wraparound_timeout);
  RUN_TEST(test_slave_rearms_after_each_event);
  RUN_TEST(test_slave_retries_failed_start);
  RUN_TEST(test_slave_reconfigure_aborts);
  return UNITY_END();
}
