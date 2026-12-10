#include "display.h"

#include <Arduino.h>
#include <U8g2lib.h>
#include <Wire.h>
#include <string.h>

#include "board_pins.h"

namespace display {

namespace {

U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE, board::pins::kI2cScl,
                                         board::pins::kI2cSda);
bool found = false;
char title[kLineLength + 1] = {0};
char lines[kMaxLines][kLineLength + 1] = {{0}};

void copyText(char* dst, const char* src) {
  if (src == nullptr) src = "";
  strncpy(dst, src, kLineLength);
  dst[kLineLength] = '\0';
}

void redraw() {
  if (!found) return;
  oled.clearBuffer();
  oled.setFont(u8g2_font_6x10_tf);
  oled.drawStr(0, 9, title);
  oled.drawHLine(0, 12, 128);
  for (size_t i = 0; i < kMaxLines; ++i) {
    oled.drawStr(0, 25 + static_cast<int>(i) * 12, lines[i]);
  }
  oled.sendBuffer();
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
