#include "app.h"

#include <Arduino.h>
#include <string.h>

#include "board.h"
#include "core_commands.h"
#include "display.h"
#include "json_line.h"
#include "nvs_storage.h"
#include "ota_logic.h"
#include "ota_server.h"
#include "stream_output.h"

#ifndef FW_VERSION
#define FW_VERSION "0.0.0-dev"
#endif

namespace app {

namespace {

Role currentRole = Role::Beacon;
cli::Shell commandShell;
telemetry::StreamOutput serialPort(Serial);

// Everything the device reports goes to the serial port and, when a test
// session is being logged (tag, lib/sessionlog), to the log as well; on the
// tag also to the event list of the field Wi-Fi page (lib/fieldweb).
class TeeOutput : public telemetry::Output {
 public:
  void line(const char* text) override {
    serialPort.line(text);
    if (sink != nullptr) sink->line(text);
    if (events != nullptr) events->line(text);
  }
  telemetry::Output* sink = nullptr;
  telemetry::Output* events = nullptr;
};
TeeOutput serialOutput;

// Output of a command that came from the field Wi-Fi page.
class CaptureTee : public telemetry::Output {
 public:
  explicit CaptureTee(telemetry::Output& capture) : capture_(capture) {}
  void line(const char* text) override {
    serialPort.line(text);
    if (serialOutput.sink != nullptr) serialOutput.sink->line(text);
    capture_.line(text);
  }

 private:
  telemetry::Output& capture_;
};
config::NvsStorage nvs;
config::Store* store = nullptr;
radio::Sx1280Radio sx1280;
uint32_t generation = 0;
bool nvsOk = false;
BootTimes boot;
bool updateRequested = false;  // `ota` command: enter the update mode from poll()
bool inUpdateMode = false;
void (*beforeUpdateMode)() = nullptr;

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
      .field("radio", sx1280.ok());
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

// ---------------------------------------------------- Wi-Fi update mode ----

// True if BOOT is pressed (debounced) within `windowMs`; the OLED says so
// meanwhile. Holding BOOT through the reset itself never gets here: GPIO0 is
// a strapping pin and the ESP32-S3 starts its ROM download mode instead.
bool bootPressedWithin(uint32_t windowMs) {
  showStage("BOOT: оновлення", true);
  const uint32_t start = millis();
  uint32_t lowSince = 0;
  bool low = false;
  while (millis() - start < windowMs) {
    if (digitalRead(board::pins::kBootButton) == LOW) {
      if (!low) {
        low = true;
        lowSince = millis();
      } else if (millis() - lowSince >= 50) {
        return true;
      }
    } else {
      low = false;
    }
    delay(5);
  }
  return false;
}

bool cmdOta(const cli::Args&, cli::Context& ctx) {
  if (inUpdateMode) {
    ctx.reply.field("err", "already in update mode");
    return false;
  }
  updateRequested = true;  // poll() enters the update mode after this reply is out
  ctx.reply.field("msg", "entering update mode");
  return true;
}

void showUpdateScreen(const char* ssid, const char* passwordLine, const char* status) {
  const char* lines[] = {ssid, passwordLine, "192.168.4.1", status};
  display::show("ОНОВЛЕННЯ", lines, 4);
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

  registerCoreCommands(commandShell);
  store->registerCommands(commandShell);
  commandShell.add({"radio", "radio", "SX1280 status and parameters", cmdRadio, nullptr});
  commandShell.add({"ota", "ota", "Wi-Fi update mode (docs/ota.md)", cmdOta, nullptr});

  // Before the radio, so that a fault in the rest of the start cannot lock
  // the update mode out.
  if (bootPressedWithin(ota::kBootWindowMs)) runUpdateMode("button");

  showStage("старт: радіо", true);
  t = millis();
  sx1280.begin(radioParams(store->settings()));
  boot.radio = millis() - t;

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
  if (updateRequested) runUpdateMode("command");
  board::heartbeat(millis());
}

void runUpdateMode(const char* reason) {
  if (beforeUpdateMode != nullptr) beforeUpdateMode();
  inUpdateMode = true;
  updateRequested = false;
  sx1280.abort();  // stop ranging: Wi-Fi uses the same 2.4 GHz band

  const config::Settings& s = store->settings();
  const bool beacon = currentRole == Role::Beacon;
  uint8_t mac[6] = {0};
  board::macBytes(mac);
  char ssid[ota::kSsidSize];
  ota::makeSsid(ssid, sizeof(ssid), beacon, s.id, mac);
  const bool ownPasswordOk = ota::validPassword(s.otaPass);
  const char* password = ownPasswordOk ? s.otaPass : config::kDefaultOtaPassword;
  // Only the factory password is shown: an own one stays off the screen.
  char passwordLine[display::kLineLength + 1];
  if (strcmp(password, config::kDefaultOtaPassword) == 0) {
    snprintf(passwordLine, sizeof(passwordLine), "пароль %s", password);
  } else {
    snprintf(passwordLine, sizeof(passwordLine), "пароль: ota_pass");
  }

  ota::ServerConfig cfg;
  cfg.ssid = ssid;
  cfg.password = password;
  // This firmware's role marker (role_marker.cpp). Reading it here is also
  // what keeps it in the image: the linker (--gc-sections) drops data that
  // nothing refers to, and an image without its marker is refused by the
  // update mode of every board.
  cfg.ownRole = ota::imageRole();
  cfg.otherRole = strcmp(cfg.ownRole, "beacon") == 0 ? "tag" : "beacon";
  cfg.version = version();
  cfg.mac = board::macString();
  const bool started = ota::start(cfg);

  telemetry::JsonLineBuf<320> ready;
  ready.field("type", "ota")
      .field("state", started ? "ready" : "failed")
      .field("reason", reason)
      .field("ssid", ssid)
      .field("ip", "192.168.4.1")
      .field("timeout_s", static_cast<unsigned long>(ota::kIdleTimeoutMs / 1000));
  if (!ownPasswordOk) ready.field("warn", "ota_pass is not a valid WPA2 password, the factory one is used");
  if (!started) ready.field("err", "access point did not start");
  serialOutput.line(ready.finish());

  if (!started) {
    showUpdateScreen(ssid, passwordLine, "Wi-Fi не стартував");
    delay(5000);
    ESP.restart();
  }

  ota::Phase shown = ota::Phase::Waiting;
  uint32_t drawnAt = 0;
  bool redraw = true;
  for (;;) {
    ota::poll();
    while (Serial.available() > 0) {  // the console keeps working
      commandShell.feed(static_cast<char>(Serial.read()), serialOutput);
    }
    const uint32_t now = millis();
    board::heartbeat(now, 250);  // fast blink: update mode
    const ota::Progress& p = ota::progress();

    if (p.phase != shown) {
      shown = p.phase;
      redraw = true;
      telemetry::JsonLineBuf<192> e;
      e.field("type", "ota");
      switch (p.phase) {
        case ota::Phase::Waiting: e.field("state", "ready"); break;
        case ota::Phase::Receiving: e.field("state", "receiving"); break;
        case ota::Phase::Done:
          e.field("state", "done").field("bytes", static_cast<unsigned long>(p.received));
          break;
        case ota::Phase::Failed: e.field("state", "failed").field("err", p.error != nullptr ? p.error : "?"); break;
      }
      serialOutput.line(e.finish());
    }

    if (p.phase == ota::Phase::Done) {
      showUpdateScreen(ssid, passwordLine, "готово, перезапуск");
      const uint32_t until = millis() + 1500;  // let the HTTP reply go out
      while (static_cast<int32_t>(until - millis()) > 0) {
        ota::poll();
        delay(5);
      }
      ESP.restart();
    }

    const uint32_t idle = now - p.lastActivityMs;
    if (p.phase != ota::Phase::Receiving && idle >= ota::kIdleTimeoutMs) {
      telemetry::JsonLineBuf<64> e;
      e.field("type", "ota").field("state", "timeout");
      serialOutput.line(e.finish());
      delay(100);
      ESP.restart();
    }

    if (redraw || now - drawnAt >= 1000) {
      redraw = false;
      drawnAt = now;
      const unsigned long left = idle >= ota::kIdleTimeoutMs ? 0 : (ota::kIdleTimeoutMs - idle) / 1000;
      char status[display::kLineLength + 1];
      switch (p.phase) {
        case ota::Phase::Receiving:
          snprintf(status, sizeof(status), "запис %lu КБ", static_cast<unsigned long>(p.received / 1024));
          break;
        case ota::Phase::Failed:
          snprintf(status, sizeof(status), "помилка, ще %lu:%02lu", left / 60, left % 60);
          break;
        default:
          snprintf(status, sizeof(status), "чекаю файл %lu:%02lu", left / 60, left % 60);
          break;
      }
      showUpdateScreen(ssid, passwordLine, status);
    }
    delay(2);
  }
}

Role role() { return currentRole; }
cli::Shell& shell() { return commandShell; }
telemetry::Output& out() { return serialOutput; }
void setLogSink(telemetry::Output* sink) { serialOutput.sink = sink; }
void setEventSink(telemetry::Output* sink) { serialOutput.events = sink; }
void setBeforeUpdateMode(void (*fn)()) { beforeUpdateMode = fn; }

void execute(const char* line, telemetry::Output& capture) {
  CaptureTee out(capture);
  const size_t n = strlen(line);
  if (n > cli::Shell::kMaxLine) {
    telemetry::JsonLineBuf<96> j;
    j.field("type", "reply").field("cmd", "?").field("ok", false).field("err", "line too long");
    out.line(j.finish());
    return;
  }
  char copy[cli::Shell::kMaxLine + 1];
  memcpy(copy, line, n + 1);
  commandShell.execute(copy, out);
}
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
