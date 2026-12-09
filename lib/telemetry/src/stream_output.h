#pragma once

// Arduino adapter: telemetry::Output on top of a Stream (e.g. Serial).

#ifdef ARDUINO

#include <Arduino.h>

#include "output.h"

namespace telemetry {

class StreamOutput : public Output {
 public:
  explicit StreamOutput(Print& stream) : stream_(stream) {}

  void line(const char* text) override {
    stream_.print(text);
    stream_.print('\n');
  }

 private:
  Print& stream_;
};

}  // namespace telemetry

#endif  // ARDUINO
