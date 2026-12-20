#pragma once

#include <stddef.h>
#include <stdint.h>

#include "cli.h"
#include "output.h"

// Test-session log: while a session runs, every line the device reports
// (events, replies, `ref` points from the phone) is appended to its own file,
// e.g. /tof/s0007.jsonl on the tag's microSD card, with "t" (ms since boot)
// put in front of the other fields:
//
//   {"t":81234,"type":"position","x":3.120,"y":-1.050,...}
//
// The first line of a file is {"t":..,"type":"session","state":"start",
// "file":..,"epoch_ms":..}: with epoch_ms (the phone's clock at `log start`)
// every "t" converts to a real time.
//
// Commands:
//   log                       state: card, file, lines, bytes, err
//   log start [epoch_ms]      new file, numbered after the existing ones
//   log stop                  close the file
//
// Data is flushed to the card every kFlushMs, so a power cut loses at most
// that much. A failed write stops the session (`log` shows err).
//
// Hardware-independent: the card is behind sessionlog::FileSystem.

namespace sessionlog {

constexpr uint32_t kFlushMs = 1000;
constexpr const char* kDirectory = "/tof";
constexpr unsigned kMaxFiles = 9999;

class FileSystem {
 public:
  virtual ~FileSystem() = default;
  // Mounts the card (again, if it was mounted). False without a card.
  virtual bool mount() = 0;
  virtual bool exists(const char* path) = 0;
  virtual bool makeDirectory(const char* path) = 0;
  // Creates `path` (or appends to it) and keeps it open for write().
  virtual bool open(const char* path) = 0;
  virtual bool write(const char* data, size_t size) = 0;
  virtual bool flush() = 0;
  virtual void close() = 0;
};

using Clock = uint32_t (*)();

class SessionLog : public telemetry::Output {
 public:
  SessionLog(FileSystem& fs, Clock clock) : fs_(fs), clock_(clock) {}

  void registerCommands(cli::Shell& shell);

  // telemetry::Output: written to the file while a session runs.
  void line(const char* text) override;

  // Periodic flush; call from loop().
  void poll(uint32_t nowMs);

  // Opens the next free file. On failure *err says why.
  bool start(unsigned long long epochMs, const char** err);
  void stop();

  bool active() const { return active_; }
  const char* fileName() const { return file_; }  // "" before the first session
  uint32_t lines() const { return lines_; }
  uint32_t bytes() const { return bytes_; }
  const char* error() const { return err_; }  // last failure, nullptr if none

 private:
  bool put(const char* data, size_t size);

  FileSystem& fs_;
  Clock clock_;
  bool active_ = false;
  bool dirty_ = false;
  char file_[24] = "";
  uint32_t lines_ = 0;
  uint32_t bytes_ = 0;
  uint32_t lastFlushMs_ = 0;
  const char* err_ = nullptr;
};

}  // namespace sessionlog
