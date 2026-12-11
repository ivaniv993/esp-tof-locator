#ifdef ARDUINO

#include "nvs_storage.h"

#include <string.h>

namespace config {

bool NvsStorage::begin(const char* ns) {
  open_ = prefs_.begin(ns, false);
  return open_;
}

bool NvsStorage::readInt(const char* key, long* value) {
  if (!open_ || !prefs_.isKey(key)) return false;
  *value = prefs_.getLong(key, 0);
  return true;
}

bool NvsStorage::readDouble(const char* key, double* value) {
  if (!open_ || !prefs_.isKey(key)) return false;
  *value = prefs_.getDouble(key, 0.0);
  return true;
}

bool NvsStorage::readText(const char* key, char* buffer, size_t capacity) {
  if (!open_ || !prefs_.isKey(key) || capacity == 0) return false;
  const size_t n = prefs_.getString(key, buffer, capacity);
  if (n == 0) buffer[0] = '\0';
  return true;
}

bool NvsStorage::writeInt(const char* key, long value) {
  if (!open_) return false;
  if (prefs_.isKey(key) && prefs_.getLong(key, value + 1) == value) return true;
  return prefs_.putLong(key, value) == sizeof(int32_t);
}

bool NvsStorage::writeDouble(const char* key, double value) {
  if (!open_) return false;
  if (prefs_.isKey(key) && prefs_.getDouble(key, value + 1.0) == value) return true;
  return prefs_.putDouble(key, value) == sizeof(double);
}

bool NvsStorage::writeText(const char* key, const char* value) {
  if (!open_) return false;
  // putString returns 0 for an empty string, so compare instead.
  prefs_.putString(key, value);
  char check[64] = {0};
  prefs_.getString(key, check, sizeof(check));
  return strcmp(check, value) == 0;
}

}  // namespace config

#endif  // ARDUINO
