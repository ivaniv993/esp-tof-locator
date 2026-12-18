#pragma once

#include <stddef.h>
#include <stdint.h>

// Device settings: one struct for both roles, described by a schema table
// (key, type, limits, roles) that drives validation, the get/set commands and
// persistence. Hardware-independent: storage goes through config::Storage.

namespace config {

// Which firmware a setting applies to (bit mask).
enum RoleMask : uint8_t { kBeacon = 1, kTag = 2, kBoth = kBeacon | kTag };

// RF switch handling during ranging, see lib/radio/src/radio.h.
enum class RfSwitch : uint8_t { Auto = 0, HoldRx = 1, HoldTx = 2, Off = 3 };

constexpr size_t kNameLength = 23;  // longest text setting (name, ota_pass)
// Factory Wi-Fi password of the update mode (docs/ota.md). The repository is
// public, so it is known: change it with `set ota_pass ...` and `save`.
constexpr char kDefaultOtaPassword[] = "tof-update";
constexpr uint8_t kMaxBeaconId = 8;

// What the tag knows about one beacon (keys b<N>on, b<N>x, b<N>y, b<N>z,
// b<N>off). Positions are local metres: x east, y north, z up, relative to
// the origin (olat/olon) when that is used.
struct BeaconEntry {
  long on;        // 1 = poll this beacon
  double x;
  double y;
  double z;       // antenna height
  double offset;  // calibration: metres subtracted from its distance
};

struct Settings {
  // identity
  long id;                      // beacon number 1..kMaxBeaconId (beacon)
  char name[kNameLength + 1];   // free text label
  char otaPass[kNameLength + 1];  // Wi-Fi password of the update mode, 8..23 ASCII characters
  // radio, must be identical on the tag and all beacons
  double freq;                  // MHz
  long sf;                      // spreading factor 5..10 (ranging limit)
  long bw;                      // index into kBandwidthNames
  long power;                   // SX1280 chip output, dBm (the PA adds ~15 dB)
  long rfsw;                    // RfSwitch
  // own position of a beacon (informational, the tag uses its beacon table)
  double lat;
  double lon;
  // tag
  long samples;                 // exchanges per beacon and cycle (median)
  long period;                  // ms between polling cycles, 0 = paused
  double height;                // tag antenna height (z), m
  double olat;                  // origin of the local frame (0/0 = not set)
  double olon;
  double maxRms;                // residual above which the solver drops a beacon
  long rfswTrim;                // µs added to the master TX->RX switch timer
  BeaconEntry beacon[kMaxBeaconId];
};

// Bandwidths usable for ranging, as typed in `set bw ...`.
extern const char* const kBandwidthNames[];  // "406", "812", "1625"
double bandwidthKhz(long index);             // 406.25 / 812.5 / 1625.0

extern const char* const kRfSwitchNames[];   // "auto", "rx", "tx", "off"

enum class Kind : uint8_t { Int, Double, Text, Choice };

struct Field {
  const char* key;    // command key, also the NVS key (max 15 chars)
  Kind kind;
  uint8_t roles;      // RoleMask
  bool radio;         // changing it requires reconfiguring the radio
  double min;         // Int/Double limits (inclusive)
  double max;
  const char* const* choices;  // Choice: nullptr-terminated names
  size_t offset;      // offsetof(Settings, member)
  const char* help;
  uint8_t beacon;     // 0 = general setting, N = entry of beacon N (shown by `beacon`)
};

// True when olat/olon hold an origin (both exactly 0 means "not set").
bool originSet(const Settings& s);

size_t fieldCount();
const Field& field(size_t i);
const Field* findField(const char* key);

void setDefaults(Settings& s);

// Parses `text` for `f` and stores it in `s` if valid. On failure returns
// false and sets *err to a short reason.
bool setFromText(Settings& s, const Field& f, const char* text, const char** err);

// Value accessors used by the storage and JSON code.
long getInt(const Settings& s, const Field& f);         // Int and Choice
double getDouble(const Settings& s, const Field& f);
const char* getText(const Settings& s, const Field& f);
// Store a value already read from storage; false if out of limits.
bool putInt(Settings& s, const Field& f, long v);
bool putDouble(Settings& s, const Field& f, double v);
bool putText(Settings& s, const Field& f, const char* v);

// SX1280 ranging address of beacon `id`.
uint32_t beaconAddress(long id);

}  // namespace config
