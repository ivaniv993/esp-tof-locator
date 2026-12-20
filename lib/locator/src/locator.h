#pragma once

#include <stddef.h>
#include <stdint.h>

#include "cli.h"
#include "output.h"
#include "poller.h"
#include "solver.h"
#include "store.h"

// Tag application logic: polls the enabled beacons, solves the position
// after every cycle and runs calibration jobs.
//
// Events: `range` (per beacon, from the Poller), `position` (per cycle),
// `calibration`, `ref`.
//
// Commands:
//   beacon                          table of all beacons
//   beacon <n>                      one beacon
//   beacon <n> on|off               poll it or not
//   beacon <n> pos <x> <y> [z]      position in local metres
//   beacon <n> geo <lat> <lon> [z]  position from GNSS (needs olat/olon);
//                                   z = antenna height, as in `pos`
//   calibrate <n> <metres> [samples]  measure at a known distance and set
//                                     the beacon's offset (`save` to keep)
//   ref <lat> <lon> [acc_m] [label]   reference point: where the tag really
//                                     is (phone GNSS); `ref` event with x/y
//                                     and the distance to the last fix
//
// Hardware-independent.

namespace locator {

constexpr uint8_t kCalibrationSamples = 20;
constexpr size_t kMaxRefLabel = 15;

class Locator {
 public:
  Locator(ranging::Radio& radio, config::Store& store) : poller_(radio), store_(store) {}

  // Re-reads the settings (call after every settings change).
  void applySettings();
  void registerCommands(cli::Shell& shell);
  void poll(uint32_t nowMs, telemetry::Output& out);

  bool hasFix() const { return fixes_ + failedFixes_ > 0; }
  const solver::Fix& fix() const { return fix_; }
  uint32_t fixes() const { return fixes_; }
  const ranging::Poller& poller() const { return poller_; }
  ranging::Poller& poller() { return poller_; }
  config::Store& store() { return store_; }

 private:
  void solveCycle(telemetry::Output& out);
  void finishCalibration(telemetry::Output& out);

  ranging::Poller poller_;
  config::Store& store_;
  solver::Fix fix_;
  uint32_t fixes_ = 0;
  uint32_t failedFixes_ = 0;
};

}  // namespace locator
