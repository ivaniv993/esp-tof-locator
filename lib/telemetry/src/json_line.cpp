#include "json_line.h"

#include <math.h>
#include <stdio.h>

namespace telemetry {

namespace {
const char kOverflowLine[] = "{\"type\":\"error\",\"err\":\"json overflow\"}";
}  // namespace

JsonLine::JsonLine(char* buffer, size_t capacity) : buf_(buffer), cap_(capacity) {}

void JsonLine::reset() {
  len_ = 0;
  hasFields_ = false;
  finished_ = false;
  overflow_ = false;
}

void JsonLine::put(char c) {
  // Always keep room for the closing '}' and the terminating NUL.
  if (len_ + 2 >= cap_) {
    overflow_ = true;
    return;
  }
  buf_[len_++] = c;
}

void JsonLine::puts(const char* s) {
  while (*s != '\0') put(*s++);
}

void JsonLine::putEscaped(const char* s) {
  put('"');
  for (; *s != '\0'; ++s) {
    const unsigned char c = static_cast<unsigned char>(*s);
    switch (c) {
      case '"': puts("\\\""); break;
      case '\\': puts("\\\\"); break;
      case '\n': puts("\\n"); break;
      case '\r': puts("\\r"); break;
      case '\t': puts("\\t"); break;
      default:
        if (c < 0x20) {
          char esc[7];
          snprintf(esc, sizeof(esc), "\\u%04x", c);
          puts(esc);
        } else {
          put(static_cast<char>(c));
        }
    }
  }
  put('"');
}

bool JsonLine::beginField(const char* key) {
  if (finished_) reset();
  put(hasFields_ ? ',' : '{');
  hasFields_ = true;
  putEscaped(key);
  put(':');
  return !overflow_;
}

JsonLine& JsonLine::field(const char* key, const char* value) {
  if (beginField(key)) {
    if (value == nullptr) {
      puts("null");
    } else {
      putEscaped(value);
    }
  }
  return *this;
}

JsonLine& JsonLine::field(const char* key, bool value) {
  if (beginField(key)) puts(value ? "true" : "false");
  return *this;
}

JsonLine& JsonLine::integer(const char* key, long long value) {
  if (beginField(key)) {
    char num[24];
    snprintf(num, sizeof(num), "%lld", value);
    puts(num);
  }
  return *this;
}

JsonLine& JsonLine::unsignedInteger(const char* key, unsigned long long value) {
  if (beginField(key)) {
    char num[24];
    snprintf(num, sizeof(num), "%llu", value);
    puts(num);
  }
  return *this;
}

JsonLine& JsonLine::field(const char* key, double value, int decimals) {
  if (beginField(key)) {
    if (isnan(value) || isinf(value)) {
      puts("null");
    } else {
      if (decimals < 0) decimals = 0;
      if (decimals > 9) decimals = 9;
      char num[40];
      snprintf(num, sizeof(num), "%.*f", decimals, value);
      puts(num);
    }
  }
  return *this;
}

JsonLine& JsonLine::raw(const char* key, const char* json) {
  if (beginField(key)) puts(json != nullptr ? json : "null");
  return *this;
}

const char* JsonLine::finish() {
  if (overflow_) return kOverflowLine;
  if (!finished_) {
    if (!hasFields_) buf_[len_++] = '{';
    buf_[len_++] = '}';  // room reserved by put()
    buf_[len_] = '\0';
    finished_ = true;
  }
  return buf_;
}

}  // namespace telemetry
