#ifdef ARDUINO

#include "field_server.h"

#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>
#include <stdlib.h>
#include <string.h>

// Generated before every tag build from web/ (scripts/embed_field_web.py).
#include "field_assets.h"

namespace fieldweb {

namespace {

EventRing ring;
WebServer* server = nullptr;
CommandRunner runCommand = nullptr;
bool running = false;

// Collects what one command prints, as a JSON array body.
class Capture : public telemetry::Output {
 public:
  void line(const char* text) override { appendJsonLine(buf, sizeof(buf), &used, &count, text); }
  char buf[6144] = {0};
  size_t used = 0;
  size_t count = 0;
};

void sendJson(const String& body) {
  server->sendHeader("Cache-Control", "no-store");
  server->send(200, "application/json; charset=utf-8", body);
}

void handleAsset() {
  String path = server->uri();
  if (path == "/") path = "/field.html";
  for (size_t i = 0; i < kAssetCount; ++i) {
    const Asset& a = kAssets[i];
    if (path != a.path) continue;
    server->sendHeader("Content-Encoding", "gzip");
    server->sendHeader("Cache-Control", "no-cache");
    server->send_P(200, a.mime, reinterpret_cast<const char*>(a.data), a.size);
    return;
  }
  server->sendHeader("Location", "/");
  server->send(302, "text/plain", "");
}

void handleCommand() {
  if (runCommand == nullptr) {
    server->send(503, "application/json", "{\"lines\":[]}");
    return;
  }
  String line = server->arg("plain");
  line.trim();
  static Capture capture;  // 6 KB: off the loop task's stack
  capture.used = 0;
  capture.count = 0;
  capture.buf[0] = '\0';
  runCommand(line.c_str(), capture);
  String body;
  body.reserve(capture.used + 16);
  body += "{\"lines\":[";
  body += capture.buf;
  body += "]}";
  sendJson(body);
}

void handleEvents() {
  const uint32_t after = static_cast<uint32_t>(strtoul(server->arg("after").c_str(), nullptr, 10));
  // Only the newest lines when the page fell far behind (or just opened).
  uint32_t from = after;
  if (ring.last() > from + kMaxLinesPerAnswer) from = ring.last() - kMaxLinesPerAnswer;
  static char lines[kMaxLinesPerAnswer * kEventWidth];
  size_t used = 0, count = 0;
  lines[0] = '\0';
  uint32_t last = from;
  ring.forEachAfter(from, [&](uint32_t seq, const char* text) {
    if (appendJsonLine(lines, sizeof(lines), &used, &count, text)) last = seq;
  });
  if (count == 0) last = ring.last();
  String body;
  body.reserve(used + 40);
  body += "{\"last\":";
  body += String(static_cast<unsigned long>(last));
  body += ",\"lines\":[";
  body += lines;
  body += "]}";
  sendJson(body);
}

}  // namespace

telemetry::Output& events() { return ring; }

bool start(const Config& config, CommandRunner runner) {
  if (running) return true;
  runCommand = runner;
  WiFi.persistent(false);  // keep the access point settings out of the NVS flash
  WiFi.mode(WIFI_AP);
  if (!WiFi.softAP(config.ssid, config.password, config.channel, 0, 4)) {
    WiFi.mode(WIFI_OFF);
    return false;
  }
  // Enough for a phone within some tens of metres, and less noise for ranging.
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
  if (server == nullptr) {
    server = new WebServer(80);
    server->on("/api/cmd", HTTP_POST, handleCommand);
    server->on("/api/events", HTTP_GET, handleEvents);
    server->onNotFound(handleAsset);
  }
  server->begin();
  running = true;
  return true;
}

void stop() {
  if (!running) return;
  server->stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_OFF);
  running = false;
}

bool active() { return running; }

int stations() { return running ? WiFi.softAPgetStationNum() : 0; }

void poll() {
  if (running) server->handleClient();
}

}  // namespace fieldweb

#endif  // ARDUINO
