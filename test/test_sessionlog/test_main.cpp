#include <string.h>
#include <unity.h>

#include <map>
#include <set>
#include <string>

#include "../helpers/fakes.h"
#include "cli.h"
#include "session_log.h"

using fakes::CaptureOutput;
using fakes::contains;

void setUp() {}
void tearDown() {}

namespace {

uint32_t fakeNow = 0;
uint32_t clock() { return fakeNow; }

struct FakeCard : sessionlog::FileSystem {
  bool present = true;
  bool failWrites = false;
  std::set<std::string> dirs;
  std::map<std::string, std::string> files;  // flushed content
  std::string openPath;
  std::string pending;  // written, not flushed yet
  int flushes = 0;

  bool mount() override { return present; }
  bool exists(const char* p) override { return dirs.count(p) > 0 || files.count(p) > 0; }
  bool makeDirectory(const char* p) override {
    dirs.insert(p);
    return true;
  }
  bool open(const char* p) override {
    openPath = p;
    files[p];
    return true;
  }
  bool write(const char* d, size_t n) override {
    if (failWrites || openPath.empty()) return false;
    pending.append(d, n);
    return true;
  }
  bool flush() override {
    ++flushes;
    files[openPath] += pending;
    pending.clear();
    return true;
  }
  void close() override {
    if (!openPath.empty()) flush();
    openPath.clear();
  }
};

struct Rig {
  FakeCard card;
  sessionlog::SessionLog log{card, clock};
  cli::Shell shell;
  CaptureOutput out;
  Rig() { log.registerCommands(shell); }
  void run(const char* cmd) {
    char line[160];
    strcpy(line, cmd);
    shell.execute(line, out);
  }
};

}  // namespace

void test_nothing_written_without_a_session() {
  Rig r;
  r.log.line("{\"type\":\"position\"}");
  TEST_ASSERT_TRUE(r.card.files.empty());
  r.run("log");
  TEST_ASSERT_TRUE(contains(r.out.last(), "\"active\":false"));
}

void test_session_file_and_timestamps() {
  Rig r;
  fakeNow = 5000;
  r.run("log start 1766245000123");
  TEST_ASSERT_TRUE(contains(r.out.last(), "\"ok\":true"));
  TEST_ASSERT_TRUE(contains(r.out.last(), "\"file\":\"/tof/s0001.jsonl\""));
  TEST_ASSERT_TRUE(r.card.dirs.count("/tof") == 1);

  fakeNow = 5600;
  r.log.line("{\"type\":\"position\",\"x\":1.000}");
  r.log.line("{}");
  r.log.line("plain text");
  r.log.poll(5700);  // < kFlushMs since the start: not flushed yet
  const std::string before = r.card.files["/tof/s0001.jsonl"];
  TEST_ASSERT_FALSE(contains(before, "position"));
  r.log.poll(6100);
  const std::string& f = r.card.files["/tof/s0001.jsonl"];
  TEST_ASSERT_TRUE(contains(f, "{\"t\":5000,\"type\":\"session\",\"state\":\"start\",\"file\":\"/tof/s0001.jsonl\",\"epoch_ms\":1766245000123}\n"));
  TEST_ASSERT_TRUE(contains(f, "{\"t\":5600,\"type\":\"position\",\"x\":1.000}\n"));
  TEST_ASSERT_TRUE(contains(f, "{\"t\":5600}\n"));
  TEST_ASSERT_TRUE(contains(f, "plain text\n"));
  TEST_ASSERT_EQUAL_UINT32(4, r.log.lines());

  r.run("log stop");
  TEST_ASSERT_TRUE(contains(r.out.last(), "\"active\":false"));
  TEST_ASSERT_TRUE(contains(r.card.files["/tof/s0001.jsonl"], "\"state\":\"stop\""));

  // The next session gets the next number.
  r.run("log start");
  TEST_ASSERT_TRUE(contains(r.out.last(), "\"file\":\"/tof/s0002.jsonl\""));
}

void test_errors() {
  Rig r;
  r.card.present = false;
  r.run("log start");
  TEST_ASSERT_TRUE(contains(r.out.last(), "\"err\":\"no card\""));
  r.run("log start abc");
  TEST_ASSERT_TRUE(contains(r.out.last(), "\"ok\":false"));
  r.run("log nonsense");
  TEST_ASSERT_TRUE(contains(r.out.last(), "\"ok\":false"));

  r.card.present = true;
  r.run("log start");
  TEST_ASSERT_TRUE(r.log.active());
  r.card.failWrites = true;
  r.log.line("{\"type\":\"range\"}");
  TEST_ASSERT_FALSE(r.log.active());
  r.run("log");
  TEST_ASSERT_TRUE(contains(r.out.last(), "\"log_err\":\"write failed\""));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_nothing_written_without_a_session);
  RUN_TEST(test_session_file_and_timestamps);
  RUN_TEST(test_errors);
  return UNITY_END();
}
