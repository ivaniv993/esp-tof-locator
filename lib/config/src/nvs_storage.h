#pragma once

// config::Storage on top of ESP32 NVS (Arduino Preferences).
// NVS lives in its own flash partition (0x9000), which the web flasher never
// writes, so settings survive firmware updates.

#ifdef ARDUINO

#include <Preferences.h>

#include "store.h"

namespace config {

class NvsStorage : public Storage {
 public:
  // Opens the namespace; false if NVS is not usable.
  bool begin(const char* ns = "tof");

  bool readInt(const char* key, long* value) override;
  bool readDouble(const char* key, double* value) override;
  bool readText(const char* key, char* buffer, size_t capacity) override;
  bool writeInt(const char* key, long value) override;
  bool writeDouble(const char* key, double value) override;
  bool writeText(const char* key, const char* value) override;

 private:
  Preferences prefs_;
  bool open_ = false;
};

}  // namespace config

#endif  // ARDUINO
