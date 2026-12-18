#pragma once

#include <stddef.h>

// Status screen on the 128x64 SSD1306 OLED: a title line plus up to
// kMaxLines text lines.
//
// Text is UTF-8. The font has Latin and Cyrillic, including the Ukrainian
// і, ї and є (ґ is not in the font). Each line shows at most kLineChars
// characters and is cut at a character boundary. If no OLED answers on I2C
// every call is a no-op, so the firmware runs headless too.

namespace display {

constexpr size_t kMaxLines = 4;
constexpr size_t kLineChars = 21;   // characters per line with the 6x12 font
constexpr size_t kLineLength = 64;  // buffer size per line in bytes (UTF-8)

// Call after board::begin() (needs the I2C bus). Returns true if found.
bool begin();
bool present();

// Replaces the whole screen content and redraws it.
void show(const char* title, const char* const* lines, size_t lineCount);

// Replaces one line (0..kMaxLines-1) and redraws.
void setLine(size_t index, const char* text);

// Duration of the last and of the slowest redraw (I2C transfer), in ms.
// A healthy redraw takes a few ms; seconds mean the I2C writes time out.
unsigned long lastRedrawMs();
unsigned long maxRedrawMs();

}  // namespace display
