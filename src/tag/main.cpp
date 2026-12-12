// Tag firmware: SX1280 ranging master that computes its own position from
// the beacons, without GNSS.
//
// Polls every enabled beacon (`beacon <n> on`), takes the median of
// `samples` exchanges per beacon, solves the 2D position after every cycle
// and reports `range` / `position` events (lib/locator).

#include <Arduino.h>

#include "app.h"
#include "display.h"
#include "locator.h"

namespace {

// Created in setup(): the settings store exists only after app::begin().
locator::Locator* tagLocator = nullptr;
uint32_t seenGeneration = 0;
uint32_t drawnCycles = UINT32_MAX;
bool drawnCalibrating = false;
uint32_t lastDrawMs = 0;

void draw(bool force) {
  const ranging::Poller& poller = tagLocator->poller();
  const uint32_t now = millis();
  const bool changed = poller.cycles() != drawnCycles || poller.calibrating() != drawnCalibrating;
  if (!force && (!changed || now - lastDrawMs < 250)) return;
  lastDrawMs = now;
  drawnCycles = poller.cycles();
  drawnCalibrating = poller.calibrating();

  const config::Settings& s = app::settings().settings();
  const solver::Fix& fix = tagLocator->fix();
  char line0[display::kLineLength + 1];
  char line1[display::kLineLength + 1];
  char line2[display::kLineLength + 1];
  char line3[display::kLineLength + 1];

  if (poller.calibrating()) {
    snprintf(line0, sizeof(line0), "calibrating...");
    line1[0] = '\0';
  } else if (!tagLocator->hasFix()) {
    snprintf(line0, sizeof(line0), s.period == 0 ? "paused (period 0)" : "waiting...");
    line1[0] = '\0';
  } else if (fix.ok) {
    snprintf(line0, sizeof(line0), "X%.2f Y%.2f", fix.x, fix.y);
    snprintf(line1, sizeof(line1), "hdop%.1f rms%.2f n%u", fix.hdop, fix.rms, static_cast<unsigned>(fix.used));
  } else {
    snprintf(line0, sizeof(line0), "no fix: %s", fix.err);
    line1[0] = '\0';
  }

  // Which beacons answered in the last cycle, e.g. "ok 1 2 4 / 4".
  size_t pos = static_cast<size_t>(snprintf(line2, sizeof(line2), "ok"));
  for (size_t i = 0; i < poller.rangeCount() && pos < sizeof(line2); ++i) {
    if (!poller.ranges()[i].ok) continue;
    pos += static_cast<size_t>(snprintf(line2 + pos, sizeof(line2) - pos, " %ld", poller.ranges()[i].id));
  }
  if (pos < sizeof(line2)) {
    snprintf(line2 + pos, sizeof(line2) - pos, " / %u", static_cast<unsigned>(poller.config().count));
  }
  app::radioSummary(line3, sizeof(line3));

  const char* lines[] = {line0, line1, line2, line3};
  display::show("ToF TAG", lines, 4);
}

}  // namespace

void setup() {
  app::begin(app::Role::Tag);
  static locator::Locator instance(app::radio(), app::settings());
  tagLocator = &instance;
  tagLocator->registerCommands(app::shell());
  tagLocator->applySettings();
  seenGeneration = app::configGeneration();
  draw(true);
}

void loop() {
  app::poll();
  if (app::configGeneration() != seenGeneration) {
    seenGeneration = app::configGeneration();
    tagLocator->applySettings();
    draw(true);
  }
  tagLocator->poll(millis(), app::out());
  draw(false);
  delay(1);
}
