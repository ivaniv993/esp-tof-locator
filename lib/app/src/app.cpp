#include "app.h"

#include <Arduino.h>

#include "board.h"
#include "core_commands.h"
#include "display.h"
#include "json_line.h"
#include "stream_output.h"

#ifndef FW_VERSION
#define FW_VERSION "0.0.0-dev"
#endif

namespace app {

namespace {

Role currentRole = Role::Beacon;
cli::Shell commandShell;
telemetry::StreamOutput serialOutput(Serial);

void reportBoot() {
  telemetry::JsonLineBuf<192> event;
  event.field("type", "boot")
      .field("role", roleName(currentRole))
      .field("version", version())
      .field("mac", board::macString())
      .field("reset", board::resetReason());
  serialOutput.line(event.finish());
}

void showSplash() {
  char line0[display::kLineLength + 1];
  snprintf(line0, sizeof(line0), "fw %s", version());
  const char* lines[] = {line0, board::macString(), "", "M0: no radio yet"};
  display::show(currentRole == Role::Beacon ? "ToF BEACON" : "ToF TAG", lines, 4);
}

}  // namespace

const char* roleName(Role role) { return role == Role::Beacon ? "beacon" : "tag"; }

const char* version() { return FW_VERSION; }

void begin(Role role) {
  currentRole = role;
  board::begin();
  display::begin();
  registerCoreCommands(commandShell);
  showSplash();
  reportBoot();
}

void poll() {
  while (Serial.available() > 0) {
    commandShell.feed(static_cast<char>(Serial.read()), serialOutput);
  }
  board::heartbeat(millis());
}

Role role() { return currentRole; }
cli::Shell& shell() { return commandShell; }
telemetry::Output& out() { return serialOutput; }

}  // namespace app
