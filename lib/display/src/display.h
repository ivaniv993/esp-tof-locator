#pragma once

#include <stddef.h>

// Status screen on the 128x64 SSD1306 OLED.
//
// The screen is a title line plus up to kMaxLines text lines. If no OLED
// answers on I2C every call is a no-op, so the firmware runs headless too.

namespace display {

constexpr size_t kMaxLines = 4;
constexpr size_t kLineLength = 22;  // characters per line with the 6x10 font

// Call after board::begin() (needs the I2C bus). Returns true if found.
bool begin();
bool present();

// Replaces the whole screen content and redraws it.
void show(const char* title, const char* const* lines, size_t lineCount);

// Replaces one line (0..kMaxLines-1) and redraws.
void setLine(size_t index, const char* text);

}  // namespace display
