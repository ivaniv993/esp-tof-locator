#pragma once

#include <stddef.h>
#include <stdint.h>

#include "cli.h"
#include "output.h"
#include "radio.h"
#include "store.h"

// Common application shell for both firmwares.
//
// begin() brings up the board, the OLED, the settings (NVS), the SX1280 and
// the serial command shell with the commands every device has (version,
// info, reboot, get/set/save/defaults, radio) and reports a boot event.
// Role-specific code (beacon/tag main) runs the ranging logic and watches
// configGeneration() to pick up setting changes.

namespace app {

enum class Role : uint8_t { Beacon, Tag };

const char* roleName(Role role);  // "beacon" / "tag"
const char* version();            // firmware version string

void begin(Role role);

// Call on every loop(): serial input, LED heartbeat.
void poll();

Role role();
cli::Shell& shell();
telemetry::Output& out();

config::Store& settings();
radio::Sx1280Radio& radio();

// Incremented after every settings change (the radio is already
// reconfigured when the role code sees the new value).
uint32_t configGeneration();

// Short radio status for the OLED, e.g. "2450 SF8 BW1625" / "radio ERR -2".
void radioSummary(char* buffer, size_t size);

}  // namespace app
