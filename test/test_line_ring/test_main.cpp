#include <stdio.h>
#include <unity.h>

#include <string>
#include <vector>

#include "line_ring.h"

void setUp() {}
void tearDown() {}

namespace {

std::vector<std::string> after(const telemetry::LineRing<4, 16>& r, uint32_t n) {
  std::vector<std::string> v;
  r.forEachAfter(n, [&](uint32_t q, const char* t) { v.push_back(std::to_string(q) + ":" + t); });
  return v;
}

}  // namespace

void test_keeps_the_last_lines() {
  telemetry::LineRing<4, 16> r;
  TEST_ASSERT_EQUAL_UINT32(0, r.last());
  TEST_ASSERT_EQUAL(0, after(r, 0).size());
  char buf[8];
  for (int i = 1; i <= 6; ++i) {
    snprintf(buf, sizeof(buf), "L%d", i);
    r.line(buf);
  }
  TEST_ASSERT_EQUAL_UINT32(6, r.last());
  auto v = after(r, 0);  // 1 and 2 dropped out
  TEST_ASSERT_EQUAL(4, v.size());
  TEST_ASSERT_EQUAL_STRING("3:L3", v[0].c_str());
  TEST_ASSERT_EQUAL_STRING("6:L6", v[3].c_str());
  v = after(r, 5);
  TEST_ASSERT_EQUAL(1, v.size());
  TEST_ASSERT_EQUAL_STRING("6:L6", v[0].c_str());
  TEST_ASSERT_EQUAL(0, after(r, 6).size());
}

void test_too_long_lines_are_skipped_not_cut() {
  telemetry::LineRing<4, 16> r;
  r.line("short");
  r.line("this line is far too long");
  r.line("{\"a\":1}");
  TEST_ASSERT_EQUAL_UINT32(3, r.last());
  TEST_ASSERT_EQUAL_UINT32(1, r.dropped());
  auto v = after(r, 0);
  TEST_ASSERT_EQUAL(2, v.size());
  TEST_ASSERT_EQUAL_STRING("1:short", v[0].c_str());
  TEST_ASSERT_EQUAL_STRING("3:{\"a\":1}", v[1].c_str());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_keeps_the_last_lines);
  RUN_TEST(test_too_long_lines_are_skipped_not_cut);
  return UNITY_END();
}
