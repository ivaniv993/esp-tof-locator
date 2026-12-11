// Tag firmware: SX1280 ranging master that computes its own position from
// the beacons, without GNSS.
//
// M1: ranges one beacon (`set target N`) every `period` ms and reports a
// `range` event per measurement. Polling of all beacons follows in M2, the
// position solver in M3.

#include <Arduino.h>

#include "app.h"
#include "display.h"
#include "phy.h"
#include "ranging.h"

namespace {

ranging::Master master(app::radio());
uint32_t seenGeneration = 0;
uint32_t drawnCount = UINT32_MAX;
uint32_t lastDrawMs = 0;

void applySettings() {
  const config::Settings& s = app::settings().settings();
  const double bwKhz = config::bandwidthKhz(s.bw);
  ranging::MasterConfig c;
  c.beacon = s.target;
  c.address = config::beaconAddress(s.target);
  c.bwKhz = bwKhz;
  c.offsetM = s.offset;
  c.periodMs = static_cast<uint32_t>(s.period);
  c.timeoutMs = ranging::exchangeTimeoutMs(static_cast<int>(s.sf), bwKhz);
  master.configure(c);
  seenGeneration = app::configGeneration();
}

void draw(bool force) {
  const uint32_t now = millis();
  const uint32_t count = master.okCount() + master.failCount();
  if (!force && (count == drawnCount || now - lastDrawMs < 250)) return;
  lastDrawMs = now;
  drawnCount = count;

  const config::Settings& s = app::settings().settings();
  char line0[display::kLineLength + 1];
  char line1[display::kLineLength + 1];
  char line2[display::kLineLength + 1];
  char line3[display::kLineLength + 1];
  if (!master.hasResult()) {
    snprintf(line0, sizeof(line0), "B%ld: -", s.target);
  } else if (master.lastOk()) {
    snprintf(line0, sizeof(line0), "B%ld: %.2f m", s.target, master.lastMeters());
  } else {
    snprintf(line0, sizeof(line0), "B%ld: no answer", s.target);
  }
  snprintf(line1, sizeof(line1), "ok %lu fail %lu", static_cast<unsigned long>(master.okCount()),
           static_cast<unsigned long>(master.failCount()));
  app::radioSummary(line2, sizeof(line2));
  if (s.period == 0) {
    snprintf(line3, sizeof(line3), "paused (period 0)");
  } else {
    snprintf(line3, sizeof(line3), "every %ld ms", s.period);
  }
  const char* lines[] = {line0, line1, line2, line3};
  display::show("ToF TAG", lines, 4);
}

}  // namespace

void setup() {
  app::begin(app::Role::Tag);
  applySettings();
  draw(true);
}

void loop() {
  app::poll();
  if (app::configGeneration() != seenGeneration) {
    applySettings();
    draw(true);
  }
  master.poll(millis(), app::out());
  draw(false);
  delay(1);
}
