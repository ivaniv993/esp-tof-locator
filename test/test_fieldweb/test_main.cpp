#include <string.h>
#include <unity.h>

#include "field_logic.h"

void setUp() {}
void tearDown() {}

void test_channel_is_far_from_ranging() {
  TEST_ASSERT_EQUAL(1, fieldweb::pickChannel(2450.0));
  TEST_ASSERT_EQUAL(1, fieldweb::pickChannel(2480.0));
  TEST_ASSERT_EQUAL(13, fieldweb::pickChannel(2400.0));
  TEST_ASSERT_EQUAL(13, fieldweb::pickChannel(2420.0));
}

void test_long_press_fires_once() {
  fieldweb::LongPress p(2000);
  TEST_ASSERT_FALSE(p.update(false, 0));
  TEST_ASSERT_FALSE(p.update(true, 100));
  TEST_ASSERT_FALSE(p.update(true, 2000));
  TEST_ASSERT_TRUE(p.update(true, 2100));
  TEST_ASSERT_FALSE(p.update(true, 5000));  // still held: no second report
  TEST_ASSERT_FALSE(p.update(false, 5100));
  TEST_ASSERT_FALSE(p.update(true, 6000));
  TEST_ASSERT_TRUE(p.update(true, 8000));
}

void test_short_press_does_nothing() {
  fieldweb::LongPress p(2000);
  TEST_ASSERT_FALSE(p.update(true, 0));
  TEST_ASSERT_FALSE(p.update(false, 1500));
  TEST_ASSERT_FALSE(p.update(true, 1600));
  TEST_ASSERT_FALSE(p.update(true, 3000));  // the new press is only 1.4 s old
}

void test_json_lines_join_into_an_array() {
  char buf[32];
  size_t used = 0, count = 0;
  buf[0] = '\0';
  TEST_ASSERT_TRUE(fieldweb::appendJsonLine(buf, sizeof(buf), &used, &count, "{\"a\":1}"));
  TEST_ASSERT_FALSE(fieldweb::appendJsonLine(buf, sizeof(buf), &used, &count, "not json"));
  TEST_ASSERT_TRUE(fieldweb::appendJsonLine(buf, sizeof(buf), &used, &count, "{\"b\":2}"));
  TEST_ASSERT_EQUAL_STRING("{\"a\":1},{\"b\":2}", buf);
  TEST_ASSERT_EQUAL(2, count);
  // Does not fit: left unchanged.
  TEST_ASSERT_FALSE(fieldweb::appendJsonLine(buf, sizeof(buf), &used, &count, "{\"long\":\"xxxxxxxxxxxx\"}"));
  TEST_ASSERT_EQUAL_STRING("{\"a\":1},{\"b\":2}", buf);
  TEST_ASSERT_EQUAL(strlen(buf), used);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_channel_is_far_from_ranging);
  RUN_TEST(test_long_press_fires_once);
  RUN_TEST(test_short_press_does_nothing);
  RUN_TEST(test_json_lines_join_into_an_array);
  return UNITY_END();
}
