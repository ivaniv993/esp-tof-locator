#pragma once

#include <stddef.h>

// Minimal single-object JSON writer into a caller-provided buffer.
//
//   telemetry::JsonLineBuf<128> j;
//   j.field("type", "range").field("beacon", 2).field("m", 12.345, 2);
//   out.line(j.finish());   // {"type":"range","beacon":2,"m":12.35}
//
// No heap allocation. If the buffer is too small the line is replaced by
// {"type":"error","err":"json overflow"} so the host never sees broken JSON.

namespace telemetry {

class JsonLine {
 public:
  JsonLine(char* buffer, size_t capacity);

  // Starts a new, empty object (the buffer is reused).
  void reset();

  JsonLine& field(const char* key, const char* value);
  JsonLine& field(const char* key, bool value);
  JsonLine& field(const char* key, int value) { return integer(key, value); }
  JsonLine& field(const char* key, long value) { return integer(key, value); }
  JsonLine& field(const char* key, long long value) { return integer(key, value); }
  JsonLine& field(const char* key, unsigned value) { return unsignedInteger(key, value); }
  JsonLine& field(const char* key, unsigned long value) { return unsignedInteger(key, value); }
  JsonLine& field(const char* key, unsigned long long value) { return unsignedInteger(key, value); }
  // NaN and infinity are written as null (JSON has no representation for them).
  JsonLine& field(const char* key, double value, int decimals = 3);

  // Inserts `json` verbatim as the value of `key` (caller guarantees validity).
  JsonLine& raw(const char* key, const char* json);

  // Closes the object and returns the NUL-terminated text. The returned
  // pointer stays valid until the next reset() or field() call.
  const char* finish();

  bool overflowed() const { return overflow_; }

 private:
  JsonLine& integer(const char* key, long long value);
  JsonLine& unsignedInteger(const char* key, unsigned long long value);
  bool beginField(const char* key);
  void put(char c);
  void puts(const char* s);
  void putEscaped(const char* s);

  char* buf_;
  size_t cap_;
  size_t len_ = 0;
  bool hasFields_ = false;
  bool finished_ = false;
  bool overflow_ = false;
};

// JsonLine with its own storage.
template <size_t N>
class JsonLineBuf : public JsonLine {
 public:
  JsonLineBuf() : JsonLine(storage_, N) {}

 private:
  char storage_[N];
};

}  // namespace telemetry
