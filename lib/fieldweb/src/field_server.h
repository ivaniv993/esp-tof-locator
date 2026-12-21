#pragma once

#include <stddef.h>
#include <stdint.h>

#include "field_logic.h"
#include "output.h"

// The tag's field Wi-Fi mode (docs/field-wifi.md): an access point with the
// field page (web/field.html, embedded at build time by
// scripts/embed_field_web.py) for a phone without Web Serial, e.g. an iPhone.
// Ranging keeps running while it is on.
//
//   GET  /                     the page and its scripts (gzip)
//   POST /api/cmd              body: one console line; answer:
//                              {"lines":[<every line the command printed>]}
//   GET  /api/events?after=N   {"last":M,"lines":[<lines numbered N+1..M>]}
//
// Arduino only.

namespace fieldweb {

struct Config {
  const char* ssid = nullptr;
  const char* password = nullptr;  // WPA2, 8..63 characters
  int channel = 1;
};

// Runs one console line; every line the command prints goes to `capture`
// (and wherever the application sends its output otherwise).
using CommandRunner = void (*)(const char* line, telemetry::Output& capture);

// Lines the tag reports go here; the page polls them from /api/events.
telemetry::Output& events();

// Starts the access point (192.168.4.1) and the web server; false if the
// access point did not start.
bool start(const Config& config, CommandRunner runner);
void stop();
bool active();
// Phones connected to the access point.
int stations();

// Serves the clients; call often while active.
void poll();

}  // namespace fieldweb
