#include <math.h>
#include <unity.h>

#include "json_line.h"

using telemetry::JsonLine;
using telemetry::JsonLineBuf;

void setUp() {}
void tearDown() {}

static void test_empty_object() {
  JsonLineBuf<16> j;
  TEST_ASSERT_EQUAL_STRING("{}", j.finish());
}

static void test_string_and_numbers() {
  JsonLineBuf<128> j;
  j.field("type", "range").field("beacon", 2).field("neg", -15L).field("u", 4000000000UL);
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"range\",\"beacon\":2,\"neg\":-15,\"u\":4000000000}",
                           j.finish());
}

static void test_bool_and_null_string() {
  JsonLineBuf<64> j;
  j.field("ok", true).field("bad", false).field("s", static_cast<const char*>(nullptr));
  TEST_ASSERT_EQUAL_STRING("{\"ok\":true,\"bad\":false,\"s\":null}", j.finish());
}

static void test_double_decimals_and_nan() {
  JsonLineBuf<96> j;
  j.field("m", 12.3456, 2).field("z", 0.5).field("n", static_cast<double>(NAN)).field(
      "i", static_cast<double>(INFINITY), 1);
  TEST_ASSERT_EQUAL_STRING("{\"m\":12.35,\"z\":0.500,\"n\":null,\"i\":null}", j.finish());
}

static void test_float_goes_to_double_overload() {
  JsonLineBuf<32> j;
  j.field("f", 1.5f, 1);
  TEST_ASSERT_EQUAL_STRING("{\"f\":1.5}", j.finish());
}

static void test_escaping() {
  JsonLineBuf<96> j;
  j.field("s", "a\"b\\c\nd\te\x01");
  TEST_ASSERT_EQUAL_STRING("{\"s\":\"a\\\"b\\\\c\\nd\\te\\u0001\"}", j.finish());
}

static void test_raw_value() {
  JsonLineBuf<64> j;
  j.raw("pos", "[1.0,2.0]");
  TEST_ASSERT_EQUAL_STRING("{\"pos\":[1.0,2.0]}", j.finish());
}

static void test_overflow_returns_error_line() {
  JsonLineBuf<16> j;
  j.field("key", "this value is far too long");
  TEST_ASSERT_TRUE(j.overflowed());
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"error\",\"err\":\"json overflow\"}", j.finish());
}

static void test_exact_fit() {
  // {"a":1} is 7 characters + NUL = 8.
  JsonLineBuf<8> j;
  j.field("a", 1);
  TEST_ASSERT_FALSE(j.overflowed());
  TEST_ASSERT_EQUAL_STRING("{\"a\":1}", j.finish());
}

static void test_reuse_after_finish_and_reset() {
  JsonLineBuf<64> j;
  j.field("a", 1);
  TEST_ASSERT_EQUAL_STRING("{\"a\":1}", j.finish());
  TEST_ASSERT_EQUAL_STRING("{\"a\":1}", j.finish());  // finish is idempotent
  j.field("b", 2);                                    // starts a new object
  TEST_ASSERT_EQUAL_STRING("{\"b\":2}", j.finish());
  j.reset();
  TEST_ASSERT_EQUAL_STRING("{}", j.finish());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_empty_object);
  RUN_TEST(test_string_and_numbers);
  RUN_TEST(test_bool_and_null_string);
  RUN_TEST(test_double_decimals_and_nan);
  RUN_TEST(test_float_goes_to_double_overload);
  RUN_TEST(test_escaping);
  RUN_TEST(test_raw_value);
  RUN_TEST(test_overflow_returns_error_line);
  RUN_TEST(test_exact_fit);
  RUN_TEST(test_reuse_after_finish_and_reset);
  return UNITY_END();
}
