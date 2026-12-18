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
bool found = false;
unsigned long lastRedraw = 0;
unsigned long maxRedraw = 0;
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

void redraw() {
  if (!found) return;
  const unsigned long start = millis();
  oled.clearBuffer();
  oled.setFont(u8g2_font_6x12_t_cyrillic);
  oled.drawUTF8(0, 10, title);
  oled.drawHLine(0, 12, 128);
  for (size_t i = 0; i < kMaxLines; ++i) {
    oled.drawUTF8(0, 25 + static_cast<int>(i) * 12, lines[i]);
  }
  oled.sendBuffer();
  lastRedraw = millis() - start;
  if (lastRedraw > maxRedraw) maxRedraw = lastRedraw;
}

}  // namespace

bool begin() {
  // Probe first: u8g2 does not report a missing display.
  Wire.beginTransmission(board::pins::kOledAddress);
  found = Wire.endTransmission() == 0;
  if (found) {
    oled.begin();
    redraw();
  }
  return found;
}

bool present() { return found; }
unsigned long lastRedrawMs() { return lastRedraw; }
unsigned long maxRedrawMs() { return maxRedraw; }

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
