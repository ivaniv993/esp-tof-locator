#pragma once

#include <stddef.h>
#include <stdint.h>

#include "output.h"

// The last `Lines` output lines, each numbered (1, 2, 3 ...), for clients
// that poll instead of reading a stream: the tag's Wi-Fi page asks for
// "everything after number N". Lines longer than `Width - 1` bytes are not
// kept (only counted), so a client never gets a cut JSON line.
//
// Hardware-independent, no heap.

namespace telemetry {

template <size_t Lines, size_t Width>
class LineRing : public Output {
 public:
  void line(const char* text) override {
    ++seq_;
    size_t n = 0;
    while (text[n] != '\0' && n < Width) ++n;
    if (n >= Width) {
      ++dropped_;
      return;
    }
    Slot& s = slots_[seq_ % Lines];
    for (size_t i = 0; i <= n; ++i) s.text[i] = text[i];
    s.seq = seq_;
  }

  // Number of the newest line (0 before the first).
  uint32_t last() const { return seq_; }
  uint32_t dropped() const { return dropped_; }

  // Calls fn(seq, text) for every kept line numbered after `after`, oldest
  // first. Lines that dropped out of the ring are skipped.
  template <typename Fn>
  void forEachAfter(uint32_t after, Fn fn) const {
    const uint32_t first = seq_ > Lines ? seq_ - Lines + 1 : 1;
    for (uint32_t q = after + 1 < first ? first : after + 1; q <= seq_; ++q) {
      const Slot& s = slots_[q % Lines];
      if (s.seq == q) fn(q, s.text);
    }
  }

 private:
  struct Slot {
    uint32_t seq = 0;
    char text[Width];
  };
  Slot slots_[Lines];
  uint32_t seq_ = 0;
  uint32_t dropped_ = 0;
};

}  // namespace telemetry
