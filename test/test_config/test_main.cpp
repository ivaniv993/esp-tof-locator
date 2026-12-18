#include <string.h>
#include <unity.h>

#include <map>
#include <string>
#include <vector>

#include "cli.h"
#include "settings.h"
#include "store.h"

namespace {

struct CaptureOutput : telemetry::Output {
  std::vector<std::string> lines;
  void line(const char* text) override { lines.emplace_back(text); }
  const std::string& last() const { return lines.back(); }
};

struct MemoryStorage : config::Storage {
  std::map<std::string, long> ints;
  std::map<std::string, double> doubles;
  std::map<std::string, std::string> texts;
  bool failWrites = false;

  bool readInt(const char* k, long* v) override {
    auto it = ints.find(k);
    if (it == ints.end()) return false;
    *v = it->second;
    return true;
  }
  bool readDouble(const char* k, double* v) override {
    auto it = doubles.find(k);
    if (it == doubles.end()) return false;
    *v = it->second;
    return true;
  }
  bool readText(const char* k, char* b, size_t cap) override {
    auto it = texts.find(k);
    if (it == texts.end()) return false;
    strncpy(b, it->second.c_str(), cap - 1);
    b[cap - 1] = '\0';
    return true;
  }
  bool writeInt(const char* k, long v) override {
    if (failWrites) return false;
    ints[k] = v;
    return true;
  }
  bool writeDouble(const char* k, double v) override {
    if (failWrites) return false;
    doubles[k] = v;
    return true;
  }
  bool writeText(const char* k, const char* v) override {
    if (failWrites) return false;
    texts[k] = v;
    return true;
  }
};

bool contains(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

void run(cli::Shell& shell, const char* line, CaptureOutput& out) {
  char buf[cli::Shell::kMaxLine + 1];
  strncpy(buf, line, sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = '\0';
  shell.execute(buf, out);
}

int changes = 0;
const config::Field* lastChanged = nullptr;
void onChange(const config::Field* f, void*) {
  ++changes;
  lastChanged = f;
}

}  // namespace

void setUp() {
  changes = 0;
  lastChanged = nullptr;
}
void tearDown() {}

void test_schema_keys_are_unique_and_nvs_safe() {
  for (size_t i = 0; i < config::fieldCount(); ++i) {
    const config::Field& a = config::field(i);
    TEST_ASSERT_TRUE_MESSAGE(strlen(a.key) <= 15, a.key);  // NVS key limit
    for (size_t j = i + 1; j < config::fieldCount(); ++j) {
      TEST_ASSERT_TRUE(strcmp(a.key, config::field(j).key) != 0);
    }
  }
}

void test_defaults_are_valid() {
  config::Settings s;
  config::setDefaults(s);
  TEST_ASSERT_EQUAL(1, s.id);
  TEST_ASSERT_EQUAL(8, s.sf);
  TEST_ASSERT_EQUAL_DOUBLE(1625.0, config::bandwidthKhz(s.bw));
  TEST_ASSERT_EQUAL(3, s.power);
  // every default must pass its own validation
  for (size_t i = 0; i < config::fieldCount(); ++i) {
    const config::Field& f = config::field(i);
    config::Settings copy = s;
    switch (f.kind) {
      case config::Kind::Int:
      case config::Kind::Choice:
        TEST_ASSERT_TRUE_MESSAGE(config::putInt(copy, f, config::getInt(s, f)), f.key);
        break;
      case config::Kind::Double:
        TEST_ASSERT_TRUE_MESSAGE(config::putDouble(copy, f, config::getDouble(s, f)), f.key);
        break;
      case config::Kind::Text:
        TEST_ASSERT_TRUE_MESSAGE(config::putText(copy, f, config::getText(s, f)), f.key);
        break;
    }
  }
}

void test_set_from_text_validates() {
  config::Settings s;
  config::setDefaults(s);
  const char* err = nullptr;
  const config::Field& sf = *config::findField("sf");
  TEST_ASSERT_TRUE(config::setFromText(s, sf, "10", &err));
  TEST_ASSERT_EQUAL(10, s.sf);
  TEST_ASSERT_FALSE(config::setFromText(s, sf, "11", &err));  // ranging allows SF5..10 only
  TEST_ASSERT_EQUAL_STRING("out of range", err);
  TEST_ASSERT_FALSE(config::setFromText(s, sf, "8x", &err));
  TEST_ASSERT_EQUAL_STRING("not an integer", err);

  const config::Field& power = *config::findField("power");
  TEST_ASSERT_FALSE(config::setFromText(s, power, "6", &err));  // PA protection
  TEST_ASSERT_TRUE(config::setFromText(s, power, "-18", &err));

  const config::Field& bw = *config::findField("bw");
  TEST_ASSERT_TRUE(config::setFromText(s, bw, "812", &err));
  TEST_ASSERT_EQUAL_DOUBLE(812.5, config::bandwidthKhz(s.bw));
  TEST_ASSERT_FALSE(config::setFromText(s, bw, "203", &err));
  TEST_ASSERT_EQUAL_STRING("unknown choice", err);

  const config::Field& name = *config::findField("name");
  TEST_ASSERT_TRUE(config::setFromText(s, name, "north mast", &err));
  TEST_ASSERT_EQUAL_STRING("north mast", s.name);
  TEST_ASSERT_FALSE(config::setFromText(s, name, "a name that is far too long", &err));

  const config::Field& freq = *config::findField("freq");
  TEST_ASSERT_FALSE(config::setFromText(s, freq, "2399.9", &err));
  TEST_ASSERT_FALSE(config::setFromText(s, freq, "nan", &err));
}

void test_ota_password_setting() {
  config::Settings s;
  config::setDefaults(s);
  TEST_ASSERT_EQUAL_STRING("tof-update", s.otaPass);
  const config::Field& f = *config::findField("ota_pass");
  TEST_ASSERT_EQUAL(config::kBoth, f.roles);
  const char* err = nullptr;
  TEST_ASSERT_FALSE(config::setFromText(s, f, "1234567", &err));  // WPA2 needs 8
  TEST_ASSERT_EQUAL_STRING("too short", err);
  TEST_ASSERT_FALSE(config::setFromText(s, f, "a password that is far too long", &err));
  TEST_ASSERT_EQUAL_STRING("too long or invalid characters", err);
  TEST_ASSERT_TRUE(config::setFromText(s, f, "field-2026", &err));
  TEST_ASSERT_EQUAL_STRING("field-2026", s.otaPass);
  // the name may still be empty
  TEST_ASSERT_TRUE(config::setFromText(s, *config::findField("name"), "", &err));
}

void test_beacon_address() {
  TEST_ASSERT_EQUAL_HEX32(0x544F4601u, config::beaconAddress(1));
  TEST_ASSERT_EQUAL_HEX32(0x544F4604u, config::beaconAddress(4));
  TEST_ASSERT_NOT_EQUAL(config::beaconAddress(1), config::beaconAddress(2));
}

void test_load_ignores_invalid_and_missing_values() {
  MemoryStorage storage;
  storage.ints["sf"] = 6;
  storage.ints["power"] = 13;  // above the PA limit: ignored
  storage.texts["name"] = "west";
  config::Store store(config::kBeacon, storage);
  TEST_ASSERT_EQUAL_UINT(2, store.load());
  TEST_ASSERT_EQUAL(6, store.settings().sf);
  TEST_ASSERT_EQUAL(3, store.settings().power);  // default kept
  TEST_ASSERT_EQUAL_STRING("west", store.settings().name);
  TEST_ASSERT_FALSE(store.dirty());
}

void test_save_writes_only_role_fields() {
  MemoryStorage storage;
  config::Store store(config::kTag, storage);
  TEST_ASSERT_TRUE(store.set("samples", "3", nullptr));
  TEST_ASSERT_TRUE(store.dirty());
  TEST_ASSERT_TRUE(store.save());
  TEST_ASSERT_FALSE(store.dirty());
  TEST_ASSERT_EQUAL(3, storage.ints["samples"]);
  TEST_ASSERT_EQUAL(0u, storage.ints.count("id"));      // beacon only
  TEST_ASSERT_EQUAL(0u, storage.doubles.count("lat"));  // beacon only

  config::Store reloaded(config::kTag, storage);
  reloaded.load();
  TEST_ASSERT_EQUAL(3, reloaded.settings().samples);

  storage.failWrites = true;
  store.set("period", "500", nullptr);
  TEST_ASSERT_FALSE(store.save());
  TEST_ASSERT_TRUE(store.dirty());
}

void test_role_filter_and_change_callback() {
  MemoryStorage storage;
  config::Store store(config::kBeacon, storage);
  store.onChange(onChange, nullptr);
  const char* err = nullptr;
  TEST_ASSERT_FALSE(store.set("samples", "2", &err));  // tag only
  TEST_ASSERT_EQUAL_STRING("unknown key", err);
  TEST_ASSERT_EQUAL(0, changes);
  TEST_ASSERT_TRUE(store.set("freq", "2420.5", &err));
  TEST_ASSERT_EQUAL(1, changes);
  TEST_ASSERT_NOT_NULL(lastChanged);
  TEST_ASSERT_TRUE(lastChanged->radio);
  store.resetToDefaults();
  TEST_ASSERT_EQUAL(2, changes);
  TEST_ASSERT_NULL(lastChanged);
  TEST_ASSERT_EQUAL_DOUBLE(2450.0, store.settings().freq);
}

void test_commands() {
  MemoryStorage storage;
  config::Store store(config::kBeacon, storage);
  cli::Shell shell;
  store.registerCommands(shell);
  CaptureOutput out;

  run(shell, "set id 4", out);
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"reply\",\"cmd\":\"set\",\"id\":4,\"saved\":false,\"ok\":true}",
                           out.last().c_str());

  run(shell, "set name \"north mast\"", out);
  TEST_ASSERT_TRUE(contains(out.last(), "\"name\":\"north mast\""));

  run(shell, "set bw 406", out);
  TEST_ASSERT_TRUE(contains(out.last(), "\"bw\":\"406\""));

  run(shell, "set sf 12", out);
  TEST_ASSERT_EQUAL_STRING(
      "{\"type\":\"reply\",\"cmd\":\"set\",\"key\":\"sf\",\"err\":\"out of range\",\"ok\":false}",
      out.last().c_str());

  run(shell, "set samples 2", out);  // tag key on a beacon
  TEST_ASSERT_TRUE(contains(out.last(), "\"err\":\"unknown key\""));

  run(shell, "set id", out);
  TEST_ASSERT_TRUE(contains(out.last(), "\"err\":\"usage: set <key> <value>\""));

  run(shell, "get id", out);
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"reply\",\"cmd\":\"get\",\"id\":4,\"ok\":true}", out.last().c_str());

  run(shell, "get", out);
  TEST_ASSERT_TRUE(contains(out.last(), "\"id\":4"));
  TEST_ASSERT_TRUE(contains(out.last(), "\"rfsw\":\"auto\""));
  TEST_ASSERT_TRUE(contains(out.last(), "\"lat\":"));
  TEST_ASSERT_FALSE(contains(out.last(), "\"samples\""));
  TEST_ASSERT_TRUE(contains(out.last(), "\"dirty\":true"));
  TEST_ASSERT_TRUE(contains(out.last(), "\"ok\":true"));
  TEST_ASSERT_FALSE(contains(out.last(), "overflow"));

  run(shell, "save", out);
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"reply\",\"cmd\":\"save\",\"ok\":true}", out.last().c_str());
  TEST_ASSERT_EQUAL(4, storage.ints["id"]);
  TEST_ASSERT_EQUAL_STRING("north mast", storage.texts["name"].c_str());

  run(shell, "defaults", out);
  TEST_ASSERT_EQUAL(1, store.settings().id);
  TEST_ASSERT_TRUE(store.dirty());
}

void test_tag_beacon_table() {
  MemoryStorage storage;
  config::Store store(config::kTag, storage);
  // beacons 1..4 are polled by default
  TEST_ASSERT_EQUAL(1, store.settings().beacon[0].on);
  TEST_ASSERT_EQUAL(1, store.settings().beacon[3].on);
  TEST_ASSERT_EQUAL(0, store.settings().beacon[4].on);

  TEST_ASSERT_TRUE(store.set("b2x", "12.5", nullptr));
  TEST_ASSERT_TRUE(store.setDouble("b2off", 0.25, nullptr));
  TEST_ASSERT_EQUAL_DOUBLE(12.5, store.settings().beacon[1].x);
  TEST_ASSERT_EQUAL_DOUBLE(0.25, store.settings().beacon[1].offset);
  TEST_ASSERT_FALSE(store.setDouble("b2off", 1000.0, nullptr));  // out of range
  TEST_ASSERT_FALSE(store.setDouble("samples", 3.0, nullptr));   // not a double field
  TEST_ASSERT_FALSE(store.set("b9x", "1", nullptr));

  TEST_ASSERT_TRUE(store.save());
  TEST_ASSERT_EQUAL_DOUBLE(12.5, storage.doubles["b2x"]);
  config::Store reloaded(config::kTag, storage);
  reloaded.load();
  TEST_ASSERT_EQUAL_DOUBLE(0.25, reloaded.settings().beacon[1].offset);

  cli::Shell shell;
  store.registerCommands(shell);
  CaptureOutput out;
  run(shell, "get", out);
  TEST_ASSERT_FALSE(contains(out.last(), "\"b1on\""));  // table is listed by `beacon`
  TEST_ASSERT_TRUE(contains(out.last(), "\"samples\":5"));
  TEST_ASSERT_TRUE(contains(out.last(), "\"ok\":true"));
  TEST_ASSERT_FALSE(contains(out.last(), "overflow"));
  run(shell, "get b2x", out);
  TEST_ASSERT_TRUE(contains(out.last(), "\"b2x\":12.5"));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_schema_keys_are_unique_and_nvs_safe);
  RUN_TEST(test_defaults_are_valid);
  RUN_TEST(test_set_from_text_validates);
  RUN_TEST(test_ota_password_setting);
  RUN_TEST(test_beacon_address);
  RUN_TEST(test_load_ignores_invalid_and_missing_values);
  RUN_TEST(test_save_writes_only_role_fields);
  RUN_TEST(test_role_filter_and_change_callback);
  RUN_TEST(test_commands);
  RUN_TEST(test_tag_beacon_table);
  return UNITY_END();
}
