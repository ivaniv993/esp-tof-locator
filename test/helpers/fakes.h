#pragma once

// Test doubles shared by the host test suites (not a suite itself).

#include <math.h>
#include <string.h>

#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "output.h"
#include "ranging.h"
#include "store.h"

namespace fakes {

struct CaptureOutput : telemetry::Output {
  std::vector<std::string> lines;
  void line(const char* text) override { lines.emplace_back(text); }
  const std::string& last() const { return lines.back(); }
  // Lines containing `"type":"<type>"`.
  std::vector<std::string> ofType(const char* type) const {
    const std::string tag = std::string("\"type\":\"") + type + "\"";
    std::vector<std::string> r;
    for (const auto& l : lines) {
      if (l.find(tag) != std::string::npos) r.push_back(l);
    }
    return r;
  }
};

inline bool contains(const std::string& s, const char* part) { return s.find(part) != std::string::npos; }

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

// Radio whose master exchanges finish on the first poll after start.
// `rawFor(address)` gives the raw result; addresses in `dead` time out
// (chip timeout event); `script` overrides the next outcomes in order.
struct FakeRadio : ranging::Radio {
  bool startOk = true;
  int masterStarts = 0;
  int slaveStarts = 0;
  int aborts = 0;
  uint32_t lastAddress = 0;
  std::vector<uint32_t> started;
  std::set<uint32_t> dead;
  std::function<int32_t(uint32_t)> rawFor = [](uint32_t) { return 0; };
  std::deque<ranging::Event> script;  // used first when not empty
  ranging::Result result;             // template for MasterDone
  bool pending = false;

  bool startMaster(uint32_t a) override {
    ++masterStarts;
    lastAddress = a;
    started.push_back(a);
    pending = startOk;
    return startOk;
  }
  bool startSlave(uint32_t a) override {
    ++slaveStarts;
    lastAddress = a;
    return startOk;
  }
  ranging::Event poll(ranging::Result* r) override {
    if (!script.empty()) {
      const ranging::Event e = script.front();
      script.pop_front();
      if (e == ranging::Event::MasterDone && r != nullptr) {
        *r = result;
        r->raw = rawFor(lastAddress);
      }
      if (e != ranging::Event::None) pending = false;
      return e;
    }
    if (!pending) return ranging::Event::None;
    pending = false;
    if (dead.count(lastAddress) != 0) return ranging::Event::MasterTimeout;
    if (r != nullptr) {
      *r = result;
      r->raw = rawFor(lastAddress);
    }
    return ranging::Event::MasterDone;
  }
  void abort() override {
    ++aborts;
    pending = false;
  }
  int lastError() const override { return -707; }
};

// Raw value the SX1280 would report for `metres` at `bwKhz` (inverse of
// ranging::rawToMeters).
inline int32_t rawForMeters(double metres, double bwKhz) {
  return static_cast<int32_t>(lround(metres * 4096.0 * (bwKhz / 1000.0) / 150.0));
}

}  // namespace fakes
