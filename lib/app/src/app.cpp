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
BootTimes boot;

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
  telemetry::JsonLineBuf<320> event;
  event.field("type", "boot")
      .field("role", roleName(currentRole))
      .field("version", version())
      .field("mac", board::macString())
      .field("reset", board::resetReason())
      .field("nvs", nvsOk)
      .field("radio", sx1280.ok())
      .field("oled", display::stateName(display::diagnostics().state));
  if (!sx1280.ok()) event.field("radio_err", sx1280.lastError());
  event.field("ms_setup", static_cast<unsigned long>(boot.beforeSetup))
      .field("ms_display", static_cast<unsigned long>(boot.display))
      .field("ms_settings", static_cast<unsigned long>(boot.settings))
      .field("ms_radio", static_cast<unsigned long>(boot.radio))
      .field("ms_total", static_cast<unsigned long>(boot.total));
  serialOutput.line(event.finish());
}

// Start-up screen: the role (beacon number and name once the settings are
// loaded) and the step that is running now, so the OLED is never blank
// while a slow step runs. The role mains replace it with their own screen.
void showStage(const char* stage, bool settingsLoaded) {
  const bool beacon = currentRole == Role::Beacon;
  char title[display::kLineLength + 1];
  char line0[display::kLineLength + 1];
  char line3[display::kLineLength + 1];
  if (beacon && settingsLoaded) {
    snprintf(title, sizeof(title), "МАЯК #%ld", store->settings().id);
  } else {
    snprintf(title, sizeof(title), "%s", beacon ? "МАЯК" : "ТЕГ");
  }
  if (!settingsLoaded) {
    line0[0] = '\0';
  } else if (beacon) {
    const char* name = store->settings().name;
    snprintf(line0, sizeof(line0), "%s", name[0] != '\0' ? name : "без імені");
  } else {
    snprintf(line0, sizeof(line0), "координат ще немає");
  }
  snprintf(line3, sizeof(line3), "fw %s", version());
  const char* lines[] = {line0, "", stage, line3};
  display::show(title, lines, 4);
}

}  // namespace

const char* roleName(Role role) { return role == Role::Beacon ? "beacon" : "tag"; }

const char* version() { return FW_VERSION; }

void begin(Role role) {
  boot = BootTimes();
  boot.beforeSetup = millis();
  currentRole = role;
  board::begin();

  uint32_t t = millis();
  display::begin();
  showStage("старт: налаштування", false);
  boot.display = millis() - t;

  static config::Store settingsStore(role == Role::Beacon ? config::kBeacon : config::kTag, nvs);
  store = &settingsStore;
  t = millis();
  nvsOk = nvs.begin();
  store->load();
  store->onChange(onSettingsChange, nullptr);
  boot.settings = millis() - t;

  showStage("старт: радіо", true);
  t = millis();
  sx1280.begin(radioParams(store->settings()));
  boot.radio = millis() - t;

  registerCoreCommands(commandShell);
  store->registerCommands(commandShell);
  commandShell.add({"radio", "radio", "SX1280 status and parameters", cmdRadio, nullptr});

  if (sx1280.ok()) {
    showStage("старт завершено", true);
  } else {
    char err[display::kLineLength + 1];
    snprintf(err, sizeof(err), "радіо: помилка %d", sx1280.lastError());
    showStage(err, true);
  }
  boot.total = millis();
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
const BootTimes& bootTimes() { return boot; }

void radioSummary(char* buffer, size_t size) {
  if (!sx1280.ok()) {
    snprintf(buffer, size, "radio ERR %d", sx1280.lastError());
    return;
  }
  const radio::Params& p = sx1280.params();
  snprintf(buffer, size, "%.0f SF%d BW%.0f %ddBm", p.freqMhz, p.sf, p.bwKhz, sx1280.appliedPowerDbm());
}

}  // namespace app
