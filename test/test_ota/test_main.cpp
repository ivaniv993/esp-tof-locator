#include <string.h>
#include <unity.h>

#include <string>
#include <vector>

#include "ota_logic.h"

void setUp() {}
void tearDown() {}

namespace {

// The marker as it sits in a firmware image: the C string with its NUL.
std::vector<uint8_t> image(const std::string& before, const char* marker, const std::string& after) {
  std::vector<uint8_t> v(before.begin(), before.end());
  if (marker != nullptr) {
    v.insert(v.end(), marker, marker + strlen(marker) + 1);
  }
  v.insert(v.end(), after.begin(), after.end());
  return v;
}

void feedInChunks(ota::RoleCheck& check, const std::vector<uint8_t>& data, size_t chunk) {
  for (size_t i = 0; i < data.size(); i += chunk) {
    const size_t n = data.size() - i < chunk ? data.size() - i : chunk;
    check.feed(data.data() + i, n);
  }
}

}  // namespace

void test_valid_password() {
  TEST_ASSERT_TRUE(ota::validPassword("tof-update"));
  TEST_ASSERT_TRUE(ota::validPassword("12345678"));
  TEST_ASSERT_TRUE(ota::validPassword(std::string(63, 'a').c_str()));
  TEST_ASSERT_FALSE(ota::validPassword("1234567"));                     // too short for WPA2
  TEST_ASSERT_FALSE(ota::validPassword(std::string(64, 'a').c_str()));  // too long
  TEST_ASSERT_FALSE(ota::validPassword("пароль123"));                   // not ASCII
  TEST_ASSERT_FALSE(ota::validPassword("pass\tword"));
  TEST_ASSERT_FALSE(ota::validPassword(nullptr));
}

void test_ssid() {
  const uint8_t mac[6] = {0x90, 0xDA, 0x72, 0x4A, 0x96, 0x8C};
  char ssid[ota::kSsidSize];
  ota::makeSsid(ssid, sizeof(ssid), true, 2, mac);
  TEST_ASSERT_EQUAL_STRING("TOF-BEACON-2-968C", ssid);
  ota::makeSsid(ssid, sizeof(ssid), false, 2, mac);
  TEST_ASSERT_EQUAL_STRING("TOF-TAG-968C", ssid);
  char small[8];
  ota::makeSsid(small, sizeof(small), true, 2, mac);  // truncated, still terminated
  TEST_ASSERT_EQUAL_STRING("TOF-BEA", small);
}

void test_marker_found_in_one_chunk() {
  ota::MarkerMatcher m("beacon");
  const std::vector<uint8_t> data = image("\xE9 header ", "TOF-ROLE=beacon", " rest");
  m.feed(data.data(), data.size());
  TEST_ASSERT_TRUE(m.found());
}

void test_marker_split_across_chunks() {
  for (size_t chunk = 1; chunk <= 7; ++chunk) {
    ota::RoleCheck check("tag", "beacon");
    feedInChunks(check, image(std::string(100, 'x'), "TOF-ROLE=tag", std::string(50, 'y')), chunk);
    TEST_ASSERT_TRUE(check.foundOwn());
    TEST_ASSERT_FALSE(check.foundOther());
  }
}

void test_marker_needs_its_nul() {
  ota::MarkerMatcher m("beacon");
  const char text[] = "TOF-ROLE=beaconX";  // longer word, not the marker
  m.feed(reinterpret_cast<const uint8_t*>(text), strlen(text));
  TEST_ASSERT_FALSE(m.found());
  ota::MarkerMatcher prefix("beacon");
  const std::vector<uint8_t> partial = image("", "TOF-ROLE=beac", "");
  prefix.feed(partial.data(), partial.size());
  TEST_ASSERT_FALSE(prefix.found());
}

void test_marker_after_repeated_prefix() {
  // Needs the failure function: the first "TOF-" is a false start.
  ota::MarkerMatcher m("tag");
  const std::vector<uint8_t> data = image("TOF-TOF-ROLE=TOF-", "TOF-ROLE=tag", "");
  m.feed(data.data(), data.size());
  TEST_ASSERT_TRUE(m.found());
}

void test_reset() {
  ota::MarkerMatcher m("tag");
  const std::vector<uint8_t> data = image("", "TOF-ROLE=tag", "");
  m.feed(data.data(), data.size());
  TEST_ASSERT_TRUE(m.found());
  m.reset();
  TEST_ASSERT_FALSE(m.found());
  const char junk[] = "no marker here";
  m.feed(reinterpret_cast<const uint8_t*>(junk), sizeof(junk));
  TEST_ASSERT_FALSE(m.found());
}

void test_verdicts() {
  ota::RoleCheck own("beacon", "tag");
  feedInChunks(own, image("a", "TOF-ROLE=beacon", "b"), 16);
  TEST_ASSERT_NULL(own.verdict());

  ota::RoleCheck other("beacon", "tag");
  feedInChunks(other, image("a", "TOF-ROLE=tag", "b"), 16);
  TEST_ASSERT_EQUAL_STRING("це прошивка для іншої ролі", other.verdict());

  ota::RoleCheck none("beacon", "tag");
  feedInChunks(none, image("plain firmware without marker", nullptr, ""), 16);
  TEST_ASSERT_EQUAL_STRING("це не прошивка ToF Locator", none.verdict());

  ota::RoleCheck both("beacon", "tag");
  std::vector<uint8_t> data = image("", "TOF-ROLE=beacon", "");
  const std::vector<uint8_t> more = image("", "TOF-ROLE=tag", "");
  data.insert(data.end(), more.begin(), more.end());
  feedInChunks(both, data, 16);
  TEST_ASSERT_EQUAL_STRING("образ містить мітки обох ролей", both.verdict());
}

void test_image_role_of_host_build() {
  TEST_ASSERT_EQUAL_STRING("none", ota::imageRole());  // no FW_ROLE_* on the host
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_valid_password);
  RUN_TEST(test_ssid);
  RUN_TEST(test_marker_found_in_one_chunk);
  RUN_TEST(test_marker_split_across_chunks);
  RUN_TEST(test_marker_needs_its_nul);
  RUN_TEST(test_marker_after_repeated_prefix);
  RUN_TEST(test_reset);
  RUN_TEST(test_verdicts);
  RUN_TEST(test_image_role_of_host_build);
  return UNITY_END();
}
