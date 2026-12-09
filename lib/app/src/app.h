#pragma once

#include <stdint.h>

#include "cli.h"
#include "output.h"

// Common application shell for both firmwares.
//
// begin() brings up the board, the OLED and the serial command shell with
// the commands every device has (version, info, reboot) and reports a boot
// event. Role-specific modules add their own commands through shell() and
// get called from the role's main loop.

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

}  // namespace app
