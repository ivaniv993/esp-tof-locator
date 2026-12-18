#include "settings.h"

#include <math.h>
#include <string.h>

#include "cli.h"

namespace config {

const char* const kBandwidthNames[] = {"406", "812", "1625", nullptr};
const char* const kRfSwitchNames[] = {"auto", "rx", "tx", "off", nullptr};

namespace {

constexpr double kBandwidthKhz[] = {406.25, 812.5, 1625.0};

// "TOF" + beacon number: a fixed prefix keeps the address space of this
// project apart from other SX1280 ranging devices with small addresses.
constexpr uint32_t kAddressPrefix = 0x544F4600u;

#define FIELD_OFFSET(member) offsetof(Settings, member)

// Five entries of the tag's beacon table for beacon N (1-based).
#define BEACON_FIELDS(N)                                                                        \
  {"b" #N "on", Kind::Int, kTag, false, 0, 1, nullptr, FIELD_OFFSET(beacon[N - 1].on),         \
   "Poll beacon " #N " (1/0)", N},                                                             \
  {"b" #N "x", Kind::Double, kTag, false, -1e5, 1e5, nullptr, FIELD_OFFSET(beacon[N - 1].x),   \
   "Beacon " #N " x (east), m", N},                                                            \
  {"b" #N "y", Kind::Double, kTag, false, -1e5, 1e5, nullptr, FIELD_OFFSET(beacon[N - 1].y),   \
   "Beacon " #N " y (north), m", N},                                                           \
  {"b" #N "z", Kind::Double, kTag, false, -1e4, 1e4, nullptr, FIELD_OFFSET(beacon[N - 1].z),   \
   "Beacon " #N " antenna height, m", N},                                                      \
  {"b" #N "off", Kind::Double, kTag, false, -100.0, 100.0, nullptr,                            \
   FIELD_OFFSET(beacon[N - 1].offset), "Beacon " #N " calibration offset, m", N}

const Field kFields[] = {
    {"id", Kind::Int, kBeacon, false, 1, kMaxBeaconId, nullptr, FIELD_OFFSET(id),
     "Beacon number, defines its ranging address", 0},
    {"name", Kind::Text, kBoth, false, 0, kNameLength, nullptr, FIELD_OFFSET(name),
     "Free text label", 0},
    {"ota_pass", Kind::Text, kBoth, false, 8, kNameLength, nullptr, FIELD_OFFSET(otaPass),
     "Wi-Fi password of the update mode, 8..23 ASCII characters", 0},
    {"freq", Kind::Double, kBoth, true, 2400.0, 2500.0, nullptr, FIELD_OFFSET(freq),
     "Radio frequency, MHz", 0},
    {"sf", Kind::Int, kBoth, true, 5, 10, nullptr, FIELD_OFFSET(sf), "LoRa spreading factor", 0},
    {"bw", Kind::Choice, kBoth, true, 0, 0, kBandwidthNames, FIELD_OFFSET(bw),
     "LoRa bandwidth, kHz", 0},
    {"power", Kind::Int, kBoth, true, -18, 5, nullptr, FIELD_OFFSET(power),
     "SX1280 output before the PA, dBm", 0},
    {"rfsw", Kind::Choice, kBoth, true, 0, 0, kRfSwitchNames, FIELD_OFFSET(rfsw),
     "PA/LNA switch during ranging", 0},
    {"lat", Kind::Double, kBeacon, false, -90.0, 90.0, nullptr, FIELD_OFFSET(lat),
     "Beacon latitude, degrees (informational)", 0},
    {"lon", Kind::Double, kBeacon, false, -180.0, 180.0, nullptr, FIELD_OFFSET(lon),
     "Beacon longitude, degrees (informational)", 0},
    {"samples", Kind::Int, kTag, false, 1, 15, nullptr, FIELD_OFFSET(samples),
     "Exchanges per beacon and cycle (median)", 0},
    {"period", Kind::Int, kTag, false, 0, 10000, nullptr, FIELD_OFFSET(period),
     "Polling cycle period, ms (0 = paused)", 0},
    {"height", Kind::Double, kTag, false, -1e4, 1e4, nullptr, FIELD_OFFSET(height),
     "Tag antenna height (z), m", 0},
    {"olat", Kind::Double, kTag, false, -90.0, 90.0, nullptr, FIELD_OFFSET(olat),
     "Origin latitude of the local frame, degrees", 0},
    {"olon", Kind::Double, kTag, false, -180.0, 180.0, nullptr, FIELD_OFFSET(olon),
     "Origin longitude of the local frame, degrees", 0},
    {"max_rms", Kind::Double, kTag, false, 0.1, 100.0, nullptr, FIELD_OFFSET(maxRms),
     "Residual RMS above which one beacon is dropped, m", 0},
    {"rfsw_trim", Kind::Int, kTag, true, -1000, 1000, nullptr, FIELD_OFFSET(rfswTrim),
     "Correction of the TX->RX switch timer, us", 0},
    BEACON_FIELDS(1),
    BEACON_FIELDS(2),
    BEACON_FIELDS(3),
    BEACON_FIELDS(4),
    BEACON_FIELDS(5),
    BEACON_FIELDS(6),
    BEACON_FIELDS(7),
    BEACON_FIELDS(8),
};

static_assert(kMaxBeaconId == 8, "BEACON_FIELDS above cover beacons 1..8");

constexpr size_t kFieldCount = sizeof(kFields) / sizeof(kFields[0]);

template <typename T>
T& member(Settings& s, const Field& f) {
  return *reinterpret_cast<T*>(reinterpret_cast<char*>(&s) + f.offset);
}

template <typename T>
const T& member(const Settings& s, const Field& f) {
  return *reinterpret_cast<const T*>(reinterpret_cast<const char*>(&s) + f.offset);
}

long choiceCount(const Field& f) {
  long n = 0;
  while (f.choices[n] != nullptr) ++n;
  return n;
}

}  // namespace

double bandwidthKhz(long index) {
  if (index < 0 || index > 2) return kBandwidthKhz[2];
  return kBandwidthKhz[index];
}

size_t fieldCount() { return kFieldCount; }
const Field& field(size_t i) { return kFields[i]; }

const Field* findField(const char* key) {
  if (key == nullptr) return nullptr;
  for (const Field& f : kFields) {
    if (strcmp(f.key, key) == 0) return &f;
  }
  return nullptr;
}

void setDefaults(Settings& s) {
  memset(&s, 0, sizeof(s));
  s.id = 1;
  s.name[0] = '\0';
  strcpy(s.otaPass, kDefaultOtaPassword);
  s.freq = 2450.0;
  s.sf = 8;
  s.bw = 2;  // 1625 kHz: best ranging resolution
  s.power = 3;
  s.rfsw = static_cast<long>(RfSwitch::Auto);
  s.lat = 0.0;
  s.lon = 0.0;
  s.samples = 5;
  s.period = 500;
  s.height = 0.0;
  s.olat = 0.0;
  s.olon = 0.0;
  s.maxRms = 2.0;
  s.rfswTrim = 0;
  for (uint8_t i = 0; i < kMaxBeaconId; ++i) {
    s.beacon[i] = BeaconEntry{i < 4 ? 1L : 0L, 0.0, 0.0, 0.0, 0.0};  // the project uses 4 beacons
  }
}

bool originSet(const Settings& s) { return !(s.olat == 0.0 && s.olon == 0.0); }

long getInt(const Settings& s, const Field& f) { return member<long>(s, f); }
double getDouble(const Settings& s, const Field& f) { return member<double>(s, f); }
const char* getText(const Settings& s, const Field& f) { return &member<char>(s, f); }

bool putInt(Settings& s, const Field& f, long v) {
  if (f.kind == Kind::Choice) {
    if (v < 0 || v >= choiceCount(f)) return false;
  } else if (f.kind != Kind::Int || v < f.min || v > f.max) {
    return false;
  }
  member<long>(s, f) = v;
  return true;
}

bool putDouble(Settings& s, const Field& f, double v) {
  if (f.kind != Kind::Double || isnan(v) || v < f.min || v > f.max) return false;
  member<double>(s, f) = v;
  return true;
}

bool putText(Settings& s, const Field& f, const char* v) {
  if (f.kind != Kind::Text || v == nullptr) return false;
  const size_t n = strlen(v);
  if (n < static_cast<size_t>(f.min) || n > static_cast<size_t>(f.max)) return false;
  for (const char* p = v; *p != '\0'; ++p) {
    if (static_cast<unsigned char>(*p) < 0x20) return false;
  }
  strcpy(&member<char>(s, f), v);
  return true;
}

bool setFromText(Settings& s, const Field& f, const char* text, const char** err) {
  const char* dummy = nullptr;
  if (err == nullptr) err = &dummy;
  if (text == nullptr) {
    *err = "missing value";
    return false;
  }
  switch (f.kind) {
    case Kind::Int: {
      long v = 0;
      if (!cli::parseLong(text, &v)) {
        *err = "not an integer";
        return false;
      }
      if (!putInt(s, f, v)) {
        *err = "out of range";
        return false;
      }
      return true;
    }
    case Kind::Double: {
      double v = 0;
      if (!cli::parseDouble(text, &v)) {
        *err = "not a number";
        return false;
      }
      if (!putDouble(s, f, v)) {
        *err = "out of range";
        return false;
      }
      return true;
    }
    case Kind::Text:
      if (strlen(text) < static_cast<size_t>(f.min)) {
        *err = "too short";
        return false;
      }
      if (!putText(s, f, text)) {
        *err = "too long or invalid characters";
        return false;
      }
      return true;
    case Kind::Choice:
      for (long i = 0; f.choices[i] != nullptr; ++i) {
        if (strcmp(f.choices[i], text) == 0) return putInt(s, f, i);
      }
      *err = "unknown choice";
      return false;
  }
  *err = "unsupported";
  return false;
}

uint32_t beaconAddress(long id) {
  return kAddressPrefix | static_cast<uint32_t>(id & 0xFF);
}

}  // namespace config
