#pragma once

#include <stddef.h>
#include <stdint.h>

#include "cli.h"
#include "settings.h"

// Settings in RAM plus persistence and the serial commands:
//
//   get                 all general settings of this role (the tag's beacon
//                       table is listed by the `beacon` command)
//   get <key>           one setting
//   set <key> <value>   change in RAM (applied at once, kept until reboot)
//   save                write all settings to flash
//   defaults            factory values in RAM (`save` to keep them)

namespace config {

// Key/value persistence (NVS on the device, a map in unit tests).
class Storage {
 public:
  virtual ~Storage() = default;
  virtual bool readInt(const char* key, long* value) = 0;
  virtual bool readDouble(const char* key, double* value) = 0;
  virtual bool readText(const char* key, char* buffer, size_t capacity) = 0;
  virtual bool writeInt(const char* key, long value) = 0;
  virtual bool writeDouble(const char* key, double value) = 0;
  virtual bool writeText(const char* key, const char* value) = 0;
};

class Store {
 public:
  // Called after a successful `set` or `defaults` (field == nullptr means
  // "everything may have changed").
  using ChangeHandler = void (*)(const Field* field, void* user);

  Store(RoleMask role, Storage& storage);

  // Defaults, then every valid stored value. Returns the number loaded.
  size_t load();
  // Writes every field of this role. False if any write failed.
  bool save();

  const Settings& settings() const { return settings_; }
  Settings& mutableSettings() { return settings_; }
  RoleMask role() const { return role_; }
  bool dirty() const { return dirty_; }
  bool applies(const Field& f) const { return (f.roles & role_) != 0; }

  bool set(const char* key, const char* text, const char** err);
  // Same for a value computed on the device (calibration, geo conversion).
  bool setDouble(const char* key, double value, const char** err);
  void resetToDefaults();

  void onChange(ChangeHandler handler, void* user);

  // Adds `key: value` of `f` to a JSON line.
  void writeField(telemetry::JsonLine& json, const Field& f) const;

  // Registers get/set/save/defaults.
  void registerCommands(cli::Shell& shell);

 private:
  void notify(const Field* f);

  RoleMask role_;
  Storage& storage_;
  Settings settings_;
  bool dirty_ = false;
  ChangeHandler handler_ = nullptr;
  void* handlerUser_ = nullptr;
};

}  // namespace config
