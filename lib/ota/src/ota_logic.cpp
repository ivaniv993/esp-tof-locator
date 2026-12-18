#include "ota_logic.h"

#include <stdio.h>
#include <string.h>

namespace ota {

bool validPassword(const char* password) {
  if (password == nullptr) return false;
  const size_t n = strlen(password);
  if (n < 8 || n > 63) return false;
  for (size_t i = 0; i < n; ++i) {
    const unsigned char c = static_cast<unsigned char>(password[i]);
    if (c < 0x20 || c > 0x7E) return false;
  }
  return true;
}

void makeSsid(char* out, size_t size, bool beacon, long id, const uint8_t mac[6]) {
  if (out == nullptr || size == 0) return;
  if (beacon) {
    snprintf(out, size, "TOF-BEACON-%ld-%02X%02X", id, mac[4], mac[5]);
  } else {
    snprintf(out, size, "TOF-TAG-%02X%02X", mac[4], mac[5]);
  }
}

MarkerMatcher::MarkerMatcher(const char* role) {
  // The pattern is assembled here at run time, so that no firmware contains
  // the full marker of a role except through role_marker.cpp.
  static const char kPrefix[] = "TOF-ROLE=";
  size_t n = 0;
  for (const char* p = kPrefix; *p != '\0' && n < kMaxPattern; ++p) pattern_[n++] = static_cast<uint8_t>(*p);
  for (const char* p = role; p != nullptr && *p != '\0' && n < kMaxPattern; ++p) {
    pattern_[n++] = static_cast<uint8_t>(*p);
  }
  if (n < kMaxPattern) pattern_[n++] = 0;  // the marker is a C string: its NUL is part of it
  length_ = n;

  fail_[0] = 0;
  size_t k = 0;
  for (size_t i = 1; i < length_; ++i) {
    while (k > 0 && pattern_[i] != pattern_[k]) k = fail_[k - 1];
    if (pattern_[i] == pattern_[k]) ++k;
    fail_[i] = static_cast<uint8_t>(k);
  }
}

void MarkerMatcher::reset() {
  state_ = 0;
  found_ = false;
}

void MarkerMatcher::feed(const uint8_t* data, size_t size) {
  if (found_ || length_ == 0 || data == nullptr) return;
  for (size_t i = 0; i < size; ++i) {
    while (state_ > 0 && data[i] != pattern_[state_]) state_ = fail_[state_ - 1];
    if (data[i] == pattern_[state_]) ++state_;
    if (state_ == length_) {
      found_ = true;
      return;
    }
  }
}

const char* RoleCheck::verdict() const {
  if (foundOwn() && !foundOther()) return nullptr;
  if (foundOwn()) return "образ містить мітки обох ролей";
  if (foundOther()) return "це прошивка для іншої ролі";
  return "це не прошивка ToF Locator";
}

}  // namespace ota
