#pragma once

#include <stddef.h>

// Status screen on the 128x64 SSD1306 OLED: a title line plus up to
// kMaxLines text lines.
//
// Text is UTF-8. The font has Latin and Cyrillic, including the Ukrainian
// і, ї and є (ґ is not in the font). Each line shows at most kLineChars
// characters and is cut at a character boundary.
//
// I2C: board::begin() starts the bus (pins, board::kI2cClockHz). U8g2 gets
// no pins and the same clock. Given the pins, U8g2's GPIO init set SCL/SDA
// to OUTPUT and so disconnected them from the I2C controller: every transfer
// after oled.begin() hung until the IDF driver gave up (at least 1 s each),
// one screen took ~64 s and nothing reached the display. With the same
// clock, U8g2's Wire.setClock() before every transfer does nothing either.
//
// Before the display is used, one command and one data transfer are timed.
// If they fail or are slow, or a later redraw takes longer than
// kMaxRedrawMs, the display is switched off so it can never stall the
// device. The `oled` console command shows why and can retry (retest(),
// restartBus()). While the display is off every call is a no-op.

namespace display {

constexpr size_t kMaxLines = 4;
constexpr size_t kLineChars = 21;   // characters per line with the 6x12 font
constexpr size_t kLineLength = 64;  // buffer size per line in bytes (UTF-8)

// A 25-byte transfer takes ~3 ms at 100 kHz, a full screen ~100 ms.
constexpr unsigned long kSlowTransferUs = 50000;
constexpr unsigned long kMaxRedrawMs = 1000;

enum class State : unsigned char {
  Absent,    // no acknowledge at the OLED address
  Ok,        // in use
  I2cError,  // a test transfer failed (codes in Diagnostics)
  Slow,      // a test transfer, the init or a redraw was too slow: switched off
};

struct Transfer {
  int err = -1;           // Wire.endTransmission(): 0 ok, 2 NACK, 5 timeout, 4 other; -1 not run
  unsigned long us = 0;   // duration
};

struct Diagnostics {
  State state = State::Absent;
  unsigned long busClockHz = 0;
  Transfer probe;              // address only
  Transfer command;            // command stream with one NOP (2 bytes)
  Transfer data;               // data stream with 24 blank bytes (25 bytes)
  unsigned long initMs = 0;    // U8g2 init (init sequence and a blank screen)
  unsigned long lastRedrawMs = 0;
  unsigned long maxRedrawMs = 0;
  unsigned long redraws = 0;
};

// Call after board::begin() (needs the I2C bus). True if the display is in use.
bool begin();
// True while the display is in use (State::Ok).
bool present();

const Diagnostics& diagnostics();
const char* stateName(State state);  // "absent", "ok", "i2c error", "slow"

// Runs the probe and the test transfers again at the current clock and
// takes the display back into use if they pass.
bool retest();

// Restarts the I2C bus at `hz` (full driver re-init, no setClock()), then
// as retest(). Lasts until the next reset.
bool restartBus(unsigned long hz);

// Replaces the whole screen content and redraws it.
void show(const char* title, const char* const* lines, size_t lineCount);

// Replaces one line (0..kMaxLines-1) and redraws.
void setLine(size_t index, const char* text);

}  // namespace display
