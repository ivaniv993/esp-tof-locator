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
// While it runs, the OLED shows the role (beacon number and name once the
// settings are loaded) and the current start-up step.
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
// A second receiver of every line out() and the command shell write (events
// and replies alike), e.g. the tag's test-session log; nullptr = none.
void setLogSink(telemetry::Output* sink);
// A third receiver of the same lines, e.g. the event list the tag's field
// Wi-Fi page polls; nullptr = none.
void setEventSink(telemetry::Output* sink);

// Runs one console line as if it came over the serial port. What the command
// prints goes to `capture` and to the serial port and the log sink, but not to
// the event sink (the caller has the reply already). A line longer than
// cli::Shell::kMaxLine is refused with an error reply.
void execute(const char* line, telemetry::Output& capture);

config::Store& settings();
radio::Sx1280Radio& radio();

// Incremented after every settings change (the radio is already
// reconfigured when the role code sees the new value).
uint32_t configGeneration();

// Wi-Fi update mode (docs/ota.md): stops ranging, starts the access point
// with the upload page and restarts the device after an update or
// ota::kIdleTimeoutMs without one. Entered by BOOT within ota::kBootWindowMs
// after the start or by the `ota` command. Never returns.
[[noreturn]] void runUpdateMode(const char* reason);
// Called first thing in runUpdateMode(), e.g. to stop the tag's field Wi-Fi.
void setBeforeUpdateMode(void (*fn)());

// Short radio status for the OLED, e.g. "2450 SF8 BW1625" / "radio ERR -2".
void radioSummary(char* buffer, size_t size);

// How long the start-up took, in ms. Reported in the boot event and by
// `info`, so a slow step can be found even when the boot event was missed.
struct BootTimes {
  uint32_t beforeSetup = 0;  // reset to setup(): bootloader, PSRAM, static init
  uint32_t display = 0;      // OLED probe and first screen
  uint32_t settings = 0;     // NVS open and settings load
  uint32_t radio = 0;        // SX1280 init
  uint32_t total = 0;        // reset to the end of begin()
};
const BootTimes& bootTimes();

}  // namespace app
