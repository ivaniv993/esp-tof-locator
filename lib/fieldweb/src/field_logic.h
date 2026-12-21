#pragma once

#include <stddef.h>
#include <stdint.h>

#include "line_ring.h"

// Hardware-independent parts of the tag's field Wi-Fi mode (docs/field-wifi.md):
// the Wi-Fi channel, the BOOT long press and the JSON the page polls.

namespace fieldweb {

// Wi-Fi channel 1 (2412 MHz) or 13 (2472 MHz), whichever is farther from the
// SX1280 ranging frequency, so that the access point disturbs ranging least.
int pickChannel(double sx1280FreqMhz);

// How long BOOT must be held to switch the field Wi-Fi on or off.
constexpr uint32_t kLongPressMs = 2000;

// Reports a long press once per press: update() returns true the moment the
// button has been held for holdMs. Bounces shorter than 50 ms are ignored.
class LongPress {
 public:
  explicit LongPress(uint32_t holdMs = kLongPressMs) : holdMs_(holdMs) {}
  bool update(bool pressed, uint32_t nowMs);

 private:
  uint32_t holdMs_;
  bool down_ = false;
  bool fired_ = false;
  uint32_t since_ = 0;
};

// The events the page polls: the last kEventLines lines the tag reported.
constexpr size_t kEventLines = 48;
constexpr size_t kEventWidth = 384;
using EventRing = telemetry::LineRing<kEventLines, kEventWidth>;

// At most this many lines per answer, so that one answer stays small.
constexpr size_t kMaxLinesPerAnswer = 24;

// Appends `text` to the JSON array being built in out[0..size), with a comma
// when *count > 0. Only JSON objects ('{' ... ) are taken. Returns false (and
// leaves out unchanged) when the line is not an object or does not fit.
bool appendJsonLine(char* out, size_t size, size_t* used, size_t* count, const char* text);

}  // namespace fieldweb
