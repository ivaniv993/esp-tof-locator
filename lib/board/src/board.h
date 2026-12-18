#pragma once

#include <stdint.h>

#include "board_pins.h"

// Board bring-up: USB serial, status LED, I2C bus.

namespace board {

// Call once at the start of setup().
void begin();

// Blinks the status LED; call from loop(). `periodMs` is one on+off cycle.
void heartbeat(uint32_t nowMs, uint32_t periodMs = 1000);

// "AA:BB:CC:DD:EE:FF" of the ESP32's base MAC, unique per board.
const char* macString();
// The same MAC as 6 bytes.
void macBytes(uint8_t out[6]);

// Human-readable reason for the last reset ("power-on", "software", ...).
const char* resetReason();

}  // namespace board
