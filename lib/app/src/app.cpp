#include "app.h"

#include <Arduino.h>

#include "board.h"
#include "core_commands.h"
#include "display.h"
#include "json_line.h"
#include "nvs_storage.h"
#include "stream_output.h"

#ifndef FW_VERSION
#define FW_VERSION "0.0.0-dev"
#endif

namespace app {

namespace {

Role currentRole = Role::Beacon;
cli::Shell commandShell;
telemetry::StreamOutput serialOutput(Serial);
config::NvsStorage nvs;
config::Store* store = nullptr;
radio::Sx1280Radio sx1280;
uint32_t generation = 0;
bool nvsOk = false;

radio::Params radioParams(const config::Settings& s) {
  radio::Params p;
  p.freqMhz = s.freq;
  p.sf = static_cast<int>(s.sf);
  p.bwKhz = config::bandwidthKhz(s.bw);
  p.powerDbm = static_cast<int>(s.power);
  p.rfsw = static_cast<config::RfSwitch>(s.rfsw);
  p.trimUs = static_cast<int32_t>(s.rfswTrim);
  return p;
}

void onSettingsChange(const config::Field* field, void*) {
  if (field == nullptr || field->radio) {
    if (!sx1280.configure(radioParams(store->settings()))) {
      telemetry::JsonLineBuf<96> j;
      j.field("type", "error").field("err", "radio reconfigure failed").field("code", sx1280.lastError());
      serialOutput.line(j.finish());
    }
  }
  ++generation;
}

bool cmdRadio(const cli::Args&, cli::Context& ctx) {
  const radio::Params& p = sx1280.params();
  ctx.reply.field("chip_ok", sx1280.ok())
      .field("freq", p.freqMhz, 3)
      .field("sf", p.sf)
      .field("bw", p.bwKhz, 2)
      .field("power", sx1280.appliedPowerDbm())
      .field("rfsw", config::kRfSwitchNames[static_cast<int>(p.rfsw)])
      .field("last_err", sx1280.lastError());
  return true;
}

void reportBoot() {
  telemetry::JsonLineBuf<256> event;
  event.field("type", "boot")
      .field("role", roleName(currentRole))
      .field("version", version())
      .field("mac", board::macString())
      .field("reset", board::resetReason())
      .field("nvs", nvsOk)
      .field("radio", sx1280.ok());
  if (!sx1280.ok()) event.field("radio_err", sx1280.lastError());
  serialOutput.line(event.finish());
}

void showSplash() {
  char line0[display::kLineLength + 1];
  char line2[display::kLineLength + 1];
  snprintf(line0, sizeof(line0), "fw %s", version());
  radioSummary(line2, sizeof(line2));
  const char* lines[] = {line0, board::macString(), line2, ""};
  display::show(currentRole == Role::Beacon ? "ToF BEACON" : "ToF TAG", lines, 4);
}

}  // namespace

const char* roleName(Role role) { return role == Role::Beacon ? "beacon" : "tag"; }

const char* version() { return FW_VERSION; }

void begin(Role role) {
  currentRole = role;
  board::begin();
  display::begin();

  static config::Store settingsStore(role == Role::Beacon ? config::kBeacon : config::kTag, nvs);
  store = &settingsStore;
  nvsOk = nvs.begin();
  store->load();
  store->onChange(onSettingsChange, nullptr);

  sx1280.begin(radioParams(store->settings()));

  registerCoreCommands(commandShell);
  store->registerCommands(commandShell);
  commandShell.add({"radio", "radio", "SX1280 status and parameters", cmdRadio, nullptr});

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
config::Store& settings() { return *store; }
radio::Sx1280Radio& radio() { return sx1280; }
uint32_t configGeneration() { return generation; }

void radioSummary(char* buffer, size_t size) {
  if (!sx1280.ok()) {
    snprintf(buffer, size, "radio ERR %d", sx1280.lastError());
    return;
  }
  const radio::Params& p = sx1280.params();
  snprintf(buffer, size, "%.0f SF%d BW%.0f %ddBm", p.freqMhz, p.sf, p.bwKhz, sx1280.appliedPowerDbm());
}

}  // namespace app
