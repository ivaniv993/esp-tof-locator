#pragma once

#include <stddef.h>
#include <stdint.h>

// Access point and upload page of the Wi-Fi update mode (docs/ota.md).
//
// The uploaded firmware.bin is streamed into the other OTA slot (Arduino
// Update). The device switches to it only if the whole image was written and
// it carries this role's marker (RoleCheck); the caller restarts the device.
//
// Arduino only.

namespace ota {

struct ServerConfig {
  const char* ssid = nullptr;
  const char* password = nullptr;   // WPA2, see validPassword()
  const char* ownRole = nullptr;    // the image must carry this role's marker ...
  const char* otherRole = nullptr;  // ... and not this one's
  const char* version = nullptr;    // shown on the page
  const char* mac = nullptr;        // shown on the page
};

enum class Phase : uint8_t { Waiting, Receiving, Done, Failed };

struct Progress {
  Phase phase = Phase::Waiting;
  size_t received = 0;          // bytes of the current or last upload
  const char* error = nullptr;  // reason of the last failure
  uint32_t lastActivityMs = 0;  // last request or upload chunk (millis)
};

// Starts the access point (192.168.4.1) and the web server. False if the
// access point did not start.
bool start(const ServerConfig& config);

// Serves the clients; call often.
void poll();

const Progress& progress();

}  // namespace ota
