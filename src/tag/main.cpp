// Tag firmware: SX1280 ranging master that computes its own position from
// the beacons, without GNSS.
//
// Polls every enabled beacon (`beacon <n> on`), takes the median of
// `samples` exchanges per beacon, solves the 2D position after every cycle
// and reports `range` / `position` events (lib/locator).
//
// The OLED shows the computed position: latitude/longitude when the origin
// of the local frame is set (olat/olon), local X/Y metres otherwise.
//
// `log start` writes everything the tag reports, and the `ref` points the
// phone sends, to a new file on the microSD card (lib/sessionlog).
//
// Field Wi-Fi (lib/fieldweb, docs/field-wifi.md): BOOT held for 2 s, or
// `wifi on`, starts an access point with the field page for a phone without
// Web Serial (iPhone). Ranging keeps running; the same again switches it off.

#include <Arduino.h>
#include <string.h>

#include "app.h"
#include "board.h"
#include "display.h"
#include "field_server.h"
#include "geo.h"
#include "json_line.h"
#include "locator.h"
#include "ota_logic.h"
#include "sd_file_system.h"
#include "session_log.h"

namespace {

// Created in setup(): the settings store exists only after app::begin().
locator::Locator* tagLocator = nullptr;
sessionlog::SdFileSystem sdCard;
uint32_t clockMs() { return millis(); }
sessionlog::SessionLog sessionLog(sdCard, clockMs);
bool drawnLogging = false;
uint32_t seenGeneration = 0;
uint32_t drawnCycles = UINT32_MAX;
bool drawnCalibrating = false;
uint32_t lastDrawMs = 0;

// ------------------------------------------------------- field Wi-Fi ----

enum class WifiRequest : uint8_t { None, On, Off };
WifiRequest wifiRequest = WifiRequest::None;  // applied in loop(), after the reply is out
fieldweb::LongPress bootHold;
char wifiSsid[ota::kSsidSize] = "";
int wifiChannel = 0;
uint32_t wifiInfoUntil = 0;  // show SSID and password full screen until then
bool drawnWifi = false;

void runFromPage(const char* line, telemetry::Output& capture) { app::execute(line, capture); }

// The same password as the update mode: ota_pass, or the factory one when
// ota_pass is not a valid WPA2 password.
const char* wifiPassword() {
  const char* own = app::settings().settings().otaPass;
  return ota::validPassword(own) ? own : config::kDefaultOtaPassword;
}

void reportWifi(const char* state, const char* err = nullptr) {
  telemetry::JsonLineBuf<192> j;
  j.field("type", "wifi").field("state", state);
  if (fieldweb::active()) {
    j.field("ssid", wifiSsid).field("ip", "192.168.4.1").field("channel", wifiChannel);
  }
  if (err != nullptr) j.field("err", err);
  app::out().line(j.finish());
}

void wifiOn() {
  if (fieldweb::active()) return;
  uint8_t mac[6] = {0};
  board::macBytes(mac);
  ota::makeSsid(wifiSsid, sizeof(wifiSsid), false, 0, mac);
  wifiChannel = fieldweb::pickChannel(app::settings().settings().freq);
  fieldweb::Config cfg;
  cfg.ssid = wifiSsid;
  cfg.password = wifiPassword();
  cfg.channel = wifiChannel;
  if (!fieldweb::start(cfg, runFromPage)) {
    reportWifi("failed", "access point did not start");
    return;
  }
  wifiInfoUntil = millis() + 8000;
  reportWifi("on");
}

void wifiOff() {
  if (!fieldweb::active()) return;
  fieldweb::stop();
  wifiInfoUntil = 0;
  reportWifi("off");
}

bool cmdWifi(const cli::Args& args, cli::Context& ctx) {
  const char* what = args.arg(0);
  if (args.argc() > 1 || (what != nullptr && strcmp(what, "on") != 0 && strcmp(what, "off") != 0)) {
    ctx.reply.field("err", "usage: wifi [on|off]");
    return false;
  }
  if (what != nullptr) wifiRequest = strcmp(what, "on") == 0 ? WifiRequest::On : WifiRequest::Off;
  const bool on = what != nullptr ? strcmp(what, "on") == 0 : fieldweb::active();
  ctx.reply.field("on", on);
  if (fieldweb::active()) {
    ctx.reply.field("ssid", wifiSsid).field("ip", "192.168.4.1").field("channel", wifiChannel);
    ctx.reply.field("stations", fieldweb::stations());
  }
  return true;
}

void showWifiInfo() {
  char line1[display::kLineLength + 1];
  // Only the factory password is shown: an own one stays off the screen.
  if (strcmp(wifiPassword(), config::kDefaultOtaPassword) == 0) {
    snprintf(line1, sizeof(line1), "пароль %s", wifiPassword());
  } else {
    snprintf(line1, sizeof(line1), "пароль: ota_pass");
  }
  const char* lines[] = {wifiSsid, line1, "http://192.168.4.1", "BOOT 2 с: вимкнути"};
  display::show("WI-FI", lines, 4);
}

// Solver errors (lib/solver) as shown on the OLED.
const char* fixErrorText(const char* err) {
  if (err == nullptr) return "немає позиції";
  if (strcmp(err, "need 3 beacons") == 0) return "треба 3 маяки";
  if (strcmp(err, "geometry") == 0) return "погана геометрія";
  if (strcmp(err, "no convergence") == 0) return "не сходиться";
  return err;
}

void draw(bool force) {
  const ranging::Poller& poller = tagLocator->poller();
  const uint32_t now = millis();
  if (wifiInfoUntil != 0) {
    if (static_cast<int32_t>(wifiInfoUntil - now) > 0) {
      if (force || now - lastDrawMs >= 1000) {
        lastDrawMs = now;
        showWifiInfo();
      }
      return;
    }
    wifiInfoUntil = 0;
    force = true;
  }
  const bool changed = poller.cycles() != drawnCycles || poller.calibrating() != drawnCalibrating ||
                       sessionLog.active() != drawnLogging || fieldweb::active() != drawnWifi;
  if (!force && (!changed || now - lastDrawMs < 250)) return;
  lastDrawMs = now;
  drawnCycles = poller.cycles();
  drawnCalibrating = poller.calibrating();
  drawnLogging = sessionLog.active();
  drawnWifi = fieldweb::active();

  const config::Settings& s = app::settings().settings();
  const solver::Fix& fix = tagLocator->fix();
  char line0[display::kLineLength + 1];
  char line1[display::kLineLength + 1];
  char line2[display::kLineLength + 1];
  char line3[display::kLineLength + 1];

  if (poller.calibrating()) {
    snprintf(line0, sizeof(line0), "калібрування...");
    line1[0] = '\0';
  } else if (!tagLocator->hasFix()) {
    snprintf(line0, sizeof(line0), "%s", s.period == 0 ? "пауза (period 0)" : "шукаю маяки...");
    line1[0] = '\0';
  } else if (fix.ok && config::originSet(s)) {
    geo::Origin origin;
    origin.lat = s.olat;
    origin.lon = s.olon;
    geo::Enu local;
    local.e = fix.x;
    local.n = fix.y;
    local.u = s.height;
    const geo::Geodetic g = geo::fromEnu(origin, local);
    snprintf(line0, sizeof(line0), "шир %.7f", g.lat);
    snprintf(line1, sizeof(line1), "дов %.7f", g.lon);
  } else if (fix.ok) {
    snprintf(line0, sizeof(line0), "X %.2f м", fix.x);
    snprintf(line1, sizeof(line1), "Y %.2f м", fix.y);
  } else {
    snprintf(line0, sizeof(line0), "немає позиції");
    snprintf(line1, sizeof(line1), "%s", fixErrorText(fix.err));
  }

  // Which beacons answered in the last cycle, e.g. "маяки 1 2 4 / 4".
  size_t pos = static_cast<size_t>(snprintf(line2, sizeof(line2), "маяки"));
  for (size_t i = 0; i < poller.rangeCount() && pos < sizeof(line2); ++i) {
    if (!poller.ranges()[i].ok) continue;
    pos += static_cast<size_t>(snprintf(line2 + pos, sizeof(line2) - pos, " %ld", poller.ranges()[i].id));
  }
  if (pos < sizeof(line2)) {
    pos += static_cast<size_t>(
        snprintf(line2 + pos, sizeof(line2) - pos, " / %u", static_cast<unsigned>(poller.config().count)));
  }
  // A test session is being written to the microSD card.
  if (sessionLog.active() && pos < sizeof(line2)) snprintf(line2 + pos, sizeof(line2) - pos, "  SD");

  if (fieldweb::active()) {
    snprintf(line3, sizeof(line3), "WiFi %s", wifiSsid);
  } else if (fix.ok && tagLocator->hasFix() && !poller.calibrating()) {
    snprintf(line3, sizeof(line3), "hdop %.1f rms %.2f", fix.hdop, fix.rms);
  } else {
    app::radioSummary(line3, sizeof(line3));
  }

  const char* lines[] = {line0, line1, line2, line3};
  display::show("ТЕГ", lines, 4);
}

}  // namespace

void setup() {
  app::begin(app::Role::Tag);
  static locator::Locator instance(app::radio(), app::settings());
  tagLocator = &instance;
  tagLocator->registerCommands(app::shell());
  sessionLog.registerCommands(app::shell());
  app::setLogSink(&sessionLog);
  app::setEventSink(&fieldweb::events());
  app::setBeforeUpdateMode(fieldweb::stop);
  app::shell().add({"wifi", "wifi [on|off]", "Field Wi-Fi with the page for a phone (docs/field-wifi.md)", cmdWifi,
                    nullptr});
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
  sessionLog.poll(millis());

  fieldweb::poll();
  if (bootHold.update(digitalRead(board::pins::kBootButton) == LOW, millis())) {
    wifiRequest = fieldweb::active() ? WifiRequest::Off : WifiRequest::On;
  }
  if (wifiRequest != WifiRequest::None) {
    const WifiRequest r = wifiRequest;
    wifiRequest = WifiRequest::None;
    if (r == WifiRequest::On) {
      wifiOn();
    } else {
      wifiOff();
    }
    draw(true);
  }
  draw(false);
  delay(1);
}
