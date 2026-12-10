// Beacon firmware: SX1280 ranging slave at a known position.
//
// M0: application shell only (serial commands, OLED, version).
// The ranging slave is added in M1 (lib/radio, lib/ranging, lib/config).

#include <Arduino.h>

#include "app.h"

void setup() { app::begin(app::Role::Beacon); }

void loop() {
  app::poll();
  delay(1);
}
