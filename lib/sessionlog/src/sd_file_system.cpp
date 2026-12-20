#ifdef ARDUINO

#include "sd_file_system.h"

#include <SD.h>
#include <SPI.h>

#include "board_pins.h"

namespace sessionlog {

namespace {

// The radio uses the default SPI (FSPI) bus; the card gets the other one.
SPIClass& sdBus() {
  static SPIClass bus(HSPI);
  return bus;
}

}  // namespace

bool SdFileSystem::mount() {
  if (mounted_) {
    // A card pulled since the last session: mount again.
    if (SD.cardType() != CARD_NONE) return true;
    SD.end();
    mounted_ = false;
  }
  sdBus().begin(board::pins::kSdSck, board::pins::kSdMiso, board::pins::kSdMosi, board::pins::kSdCs);
  mounted_ = SD.begin(board::pins::kSdCs, sdBus(), 10000000) && SD.cardType() != CARD_NONE;
  return mounted_;
}

bool SdFileSystem::exists(const char* path) { return SD.exists(path); }

bool SdFileSystem::makeDirectory(const char* path) { return SD.mkdir(path); }

bool SdFileSystem::open(const char* path) {
  close();
  file_ = SD.open(path, FILE_APPEND);
  return static_cast<bool>(file_);
}

bool SdFileSystem::write(const char* data, size_t size) {
  if (!file_) return false;
  return file_.write(reinterpret_cast<const uint8_t*>(data), size) == size;
}

bool SdFileSystem::flush() {
  if (!file_) return false;
  file_.flush();
  return true;
}

void SdFileSystem::close() {
  if (file_) file_.close();
}

}  // namespace sessionlog

#endif  // ARDUINO
