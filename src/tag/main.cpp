// Tag firmware: SX1280 ranging master that computes its own position from
// the beacons, without GNSS.
//
// M0: application shell only (serial commands, OLED, version).
// Ranging is added in M1, polling of all beacons in M2, the solver in M3.

#include <Arduino.h>

#include "app.h"

void setup() { app::begin(app::Role::Tag); }

void loop() {
  app::poll();
  delay(1);
}
