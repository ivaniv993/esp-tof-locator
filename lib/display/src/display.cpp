#include "display.h"

#include <Arduino.h>
#include <U8g2lib.h>
#include <Wire.h>
#include <string.h>

#include "board_pins.h"

namespace display {

namespace {

// No clock/data pins here on purpose: U8g2's GPIO init (part of begin())
// calls pinMode(OUTPUT) on every pin it was given, which on the ESP32 takes
// SCL/SDA away from the I2C controller. The bus then looks stuck and every
// transfer hangs until the IDF driver gives up (at least 1 s). The bus is
// started by board::begin(); U8g2's own Wire.begin() sees it running and
// returns without touching it.
U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE);
Diagnostics diag;
char title[kLineLength + 1] = {0};
char lines[kMaxLines][kLineLength + 1] = {{0}};

// Byte length of the UTF-8 sequence that starts with `lead`.
size_t sequenceLength(unsigned char lead) {
  if (lead < 0x80) return 1;
  if ((lead >> 5) == 0x6) return 2;
  if ((lead >> 4) == 0xE) return 3;
  if ((lead >> 3) == 0x1E) return 4;
  return 1;  // stray continuation byte: treat as one character
}

// Copies at most kLineChars characters (and kLineLength bytes) of `src`,
// never cutting a multi-byte character in half.
void copyText(char* dst, const char* src) {
  if (src == nullptr) src = "";
  size_t bytes = 0;
  size_t chars = 0;
  while (src[bytes] != '\0' && chars < kLineChars) {
    const size_t len = sequenceLength(static_cast<unsigned char>(src[bytes]));
    if (bytes + len > kLineLength) break;
    size_t k = 1;
    while (k < len && src[bytes + k] != '\0') ++k;
    if (k < len) break;  // truncated sequence at the end of the string
    bytes += len;
    ++chars;
  }
  memcpy(dst, src, bytes);
  dst[bytes] = '\0';
}

Transfer timedWrite(const uint8_t* bytes, size_t count) {
  Transfer t;
  const unsigned long start = micros();
  Wire.beginTransmission(board::pins::kOledAddress);
  if (count > 0) Wire.write(bytes, count);
  t.err = Wire.endTransmission();
  t.us = micros() - start;
  return t;
}

bool passed(const Transfer& t) { return t.err == 0 && t.us < kSlowTransferUs; }

void redraw() {
  if (diag.state != State::Ok) return;
  const unsigned long start = millis();
  oled.clearBuffer();
  oled.setFont(u8g2_font_6x12_t_cyrillic);
  oled.drawUTF8(0, 10, title);
  oled.drawHLine(0, 12, 128);
  for (size_t i = 0; i < kMaxLines; ++i) {
    oled.drawUTF8(0, 25 + static_cast<int>(i) * 12, lines[i]);
  }
  oled.sendBuffer();
  diag.lastRedrawMs = millis() - start;
  if (diag.lastRedrawMs > diag.maxRedrawMs) diag.maxRedrawMs = diag.lastRedrawMs;
  ++diag.redraws;
  // Never let the display stall the device again: switch it off.
  if (diag.lastRedrawMs > kMaxRedrawMs) diag.state = State::Slow;
}

// Probe, test transfers, then U8g2 init and a redraw if they pass.
bool bringUp() {
  diag.command = Transfer();
  diag.data = Transfer();
  diag.probe = timedWrite(nullptr, 0);
  if (diag.probe.err == 2) {
    diag.state = State::Absent;
    return false;
  }
  if (diag.probe.err == 0) {
    static const uint8_t kNop[] = {0x00, 0xE3};  // command stream: NOP
    diag.command = timedWrite(kNop, sizeof(kNop));
  }
  if (diag.command.err == 0) {
    uint8_t blank[25] = {0x40};  // data stream: 24 blank bytes at the RAM pointer
    diag.data = timedWrite(blank, sizeof(blank));
  }
  if (!passed(diag.probe) || !passed(diag.command) || !passed(diag.data)) {
    const bool error = diag.probe.err != 0 || diag.command.err != 0 || diag.data.err != 0;
    diag.state = error ? State::I2cError : State::Slow;
    return false;
  }

  // Same clock as the bus, so U8g2's Wire.setClock() per transfer is a no-op.
  oled.setBusClock(diag.busClockHz);
  const unsigned long start = millis();
  oled.begin();
  diag.initMs = millis() - start;
  if (diag.initMs > kMaxRedrawMs) {
    diag.state = State::Slow;
    return false;
  }
  diag.state = State::Ok;
  redraw();
  return diag.state == State::Ok;
}

}  // namespace

bool begin() {
  diag = Diagnostics();
  diag.busClockHz = board::kI2cClockHz;
  return bringUp();
}

bool present() { return diag.state == State::Ok; }

const Diagnostics& diagnostics() { return diag; }

const char* stateName(State state) {
  switch (state) {
    case State::Absent: return "absent";
    case State::Ok: return "ok";
    case State::I2cError: return "i2c error";
    case State::Slow: return "slow";
  }
  return "?";
}

bool retest() { return bringUp(); }

bool restartBus(unsigned long hz) {
  Wire.end();
  Wire.begin(board::pins::kI2cSda, board::pins::kI2cScl, static_cast<uint32_t>(hz));
  diag.busClockHz = hz;
  return bringUp();
}

void show(const char* newTitle, const char* const* newLines, size_t lineCount) {
  copyText(title, newTitle);
  for (size_t i = 0; i < kMaxLines; ++i) {
    copyText(lines[i], i < lineCount ? newLines[i] : "");
  }
  redraw();
}

void setLine(size_t index, const char* text) {
  if (index >= kMaxLines) return;
  copyText(lines[index], text);
  redraw();
}

}  // namespace display
