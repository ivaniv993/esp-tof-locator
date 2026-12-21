#include "field_logic.h"

#include <string.h>

namespace fieldweb {

int pickChannel(double sx1280FreqMhz) {
  const double ch1 = 2412.0, ch13 = 2472.0;
  const double d1 = sx1280FreqMhz > ch1 ? sx1280FreqMhz - ch1 : ch1 - sx1280FreqMhz;
  const double d13 = sx1280FreqMhz > ch13 ? sx1280FreqMhz - ch13 : ch13 - sx1280FreqMhz;
  return d1 >= d13 ? 1 : 13;
}

bool LongPress::update(bool pressed, uint32_t nowMs) {
  if (!pressed) {
    down_ = false;
    fired_ = false;
    return false;
  }
  if (!down_) {
    down_ = true;
    since_ = nowMs;
    return false;
  }
  if (!fired_ && nowMs - since_ >= holdMs_) {
    fired_ = true;
    return true;
  }
  return false;
}

bool appendJsonLine(char* out, size_t size, size_t* used, size_t* count, const char* text) {
  if (text == nullptr || text[0] != '{') return false;
  const size_t n = strlen(text);
  const size_t need = n + (*count > 0 ? 1 : 0);
  if (*used + need + 1 > size) return false;
  if (*count > 0) out[(*used)++] = ',';
  memcpy(out + *used, text, n);
  *used += n;
  out[*used] = '\0';
  ++*count;
  return true;
}

}  // namespace fieldweb
