#pragma once

// Arduino adapter: sessionlog::FileSystem on the T3S3's microSD slot (its own
// SPI bus, board::pins::kSd*), so the SX1280 bus is never shared.

#ifdef ARDUINO

#include <FS.h>

#include "session_log.h"

namespace sessionlog {

class SdFileSystem : public FileSystem {
 public:
  bool mount() override;
  bool exists(const char* path) override;
  bool makeDirectory(const char* path) override;
  bool open(const char* path) override;
  bool write(const char* data, size_t size) override;
  bool flush() override;
  void close() override;

 private:
  bool mounted_ = false;
  fs::File file_;
};

}  // namespace sessionlog

#endif  // ARDUINO
