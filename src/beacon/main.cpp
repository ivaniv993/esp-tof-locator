// Beacon firmware: SX1280 ranging slave at a known position.
//
// Stays armed as ranging slave with the address of its beacon number
// (`set id N`) and answers every request for that address.

#include <Arduino.h>

#include "app.h"
#include "display.h"
#include "ranging.h"

namespace {

ranging::Slave slave(app::radio());
uint32_t seenGeneration = 0;
uint32_t drawnResponses = UINT32_MAX;
uint32_t drawnDiscards = UINT32_MAX;
uint32_t lastDrawMs = 0;

void applySettings() {
  const config::Settings& s = app::settings().settings();
  slave.configure(s.id, config::beaconAddress(s.id));
  seenGeneration = app::configGeneration();
}

void draw(bool force) {
  const uint32_t now = millis();
  const bool changed = slave.responses() != drawnResponses || slave.discards() != drawnDiscards;
  if (!force && (!changed || now - lastDrawMs < 250)) return;
  lastDrawMs = now;
  drawnResponses = slave.responses();
  drawnDiscards = slave.discards();

  const config::Settings& s = app::settings().settings();
  char title[display::kLineLength + 1];
  char line0[display::kLineLength + 1];
  char line1[display::kLineLength + 1];
  char line3[display::kLineLength + 1];
  snprintf(title, sizeof(title), "BEACON #%ld", s.id);
  snprintf(line0, sizeof(line0), "%s", s.name[0] != '\0' ? s.name : app::version());
  app::radioSummary(line1, sizeof(line1));
  snprintf(line3, sizeof(line3), "resp %lu disc %lu", static_cast<unsigned long>(drawnResponses),
           static_cast<unsigned long>(drawnDiscards));
  const char* lines[] = {line0, line1, app::radio().ok() ? "slave: listening" : "slave: no radio", line3};
  display::show(title, lines, 4);
}

}  // namespace

void setup() {
  app::begin(app::Role::Beacon);
  applySettings();
  draw(true);
}

void loop() {
  app::poll();
  if (app::configGeneration() != seenGeneration) {
    applySettings();
    draw(true);
  }
  slave.poll(millis(), app::out());
  draw(false);
  delay(1);
}
