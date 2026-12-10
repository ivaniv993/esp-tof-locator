#pragma once

// Line-oriented output sink.
//
// Everything the firmware reports to the host (replies, events, measurements)
// is one line of JSON. Modules write through this interface so they do not
// depend on Arduino's Serial and can be unit-tested on the host.

namespace telemetry {

class Output {
 public:
  virtual ~Output() = default;

  // Writes one complete line; the implementation appends the line ending.
  virtual void line(const char* text) = 0;
};

}  // namespace telemetry
