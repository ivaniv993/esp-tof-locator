#pragma once

#include <stddef.h>
#include <stdint.h>

// Hardware-independent parts of the Wi-Fi update mode (docs/ota.md).

namespace ota {

// A BOOT press within this time after the start enters the update mode.
constexpr uint32_t kBootWindowMs = 2000;
// The update mode ends (restart) after this long without an upload.
constexpr uint32_t kIdleTimeoutMs = 10UL * 60UL * 1000UL;
// Buffer size for an SSID: 32 characters and the NUL.
constexpr size_t kSsidSize = 33;

// WPA2 passphrase: 8..63 printable ASCII characters.
bool validPassword(const char* password);

// "TOF-BEACON-<id>-<MAC4>" or "TOF-TAG-<MAC4>"; MAC4 = last two MAC bytes in hex.
void makeSsid(char* out, size_t size, bool beacon, long id, const uint8_t mac[6]);

// Finds "TOF-ROLE=<role>" followed by its NUL in a byte stream that arrives in
// chunks (a marker may span two chunks).
class MarkerMatcher {
 public:
  explicit MarkerMatcher(const char* role);
  void reset();
  void feed(const uint8_t* data, size_t size);
  bool found() const { return found_; }

 private:
  enum { kMaxPattern = 32 };
  uint8_t pattern_[kMaxPattern];
  uint8_t fail_[kMaxPattern];  // KMP failure function
  size_t length_ = 0;
  size_t state_ = 0;
  bool found_ = false;
};

// An uploaded image may be installed only if it carries the marker of this
// device's role and not the marker of the other role.
class RoleCheck {
 public:
  RoleCheck(const char* ownRole, const char* otherRole) : own_(ownRole), other_(otherRole) {}
  void reset() {
    own_.reset();
    other_.reset();
  }
  void feed(const uint8_t* data, size_t size) {
    own_.feed(data, size);
    other_.feed(data, size);
  }
  bool foundOwn() const { return own_.found(); }
  bool foundOther() const { return other_.found(); }
  // nullptr if the image may be installed, otherwise why not (Ukrainian, for the page).
  const char* verdict() const;

 private:
  MarkerMatcher own_;
  MarkerMatcher other_;
};

// Role of the marker built into this firmware: "beacon", "tag" or "none".
const char* imageRole();

}  // namespace ota
