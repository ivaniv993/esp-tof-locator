#pragma once

#include <stdint.h>

#include "output.h"

// SS-TWR ranging on top of an abstract radio.
//
// Master (tag): runs one exchange with a given beacon address and reports
// the raw result or why it failed (Poller in poller.h schedules them).
// Slave (beacon): stays armed with its own address and re-arms after every
// response or discarded request (RadioLib leaves ranging after each one).
//
// Hardware-independent; lib/radio implements Radio for the SX1280.

namespace ranging {

enum class Event : uint8_t {
  None,           // still in progress
  MasterDone,     // result valid
  MasterTimeout,  // no response from the slave
  SlaveDone,      // response sent
  SlaveDiscard,   // request for another address
  Error,          // radio error, see Radio::lastError()
};

// What moved the master's external PA/LNA switch from TX to RX (diagnostics
// for boards with a host-driven RF switch).
enum class Switch : uint8_t { None, Irq, Timer };

struct Result {
  int32_t raw = 0;       // raw ranging result (signed, 24 bit)
  int32_t rssiRaw = -1;  // ranging RSSI register, unconverted (-1: unknown)
  Switch sw = Switch::None;
};

class Radio {
 public:
  virtual ~Radio() = default;
  // Start one exchange. False on a radio error.
  virtual bool startMaster(uint32_t address) = 0;
  virtual bool startSlave(uint32_t address) = 0;
  // Non-blocking. On MasterDone fills *result. After any event other than
  // None the radio is idle again.
  virtual Event poll(Result* result) = 0;
  // Stops the current exchange and idles the radio.
  virtual void abort() = 0;
  // Last RadioLib status code (0 = none).
  virtual int lastError() const = 0;
};

const char* switchName(Switch sw);  // "irq" / "timer" / nullptr

class Master {
 public:
  enum class Status : uint8_t { Idle, Busy, Done, Failed };

  explicit Master(Radio& radio) : radio_(radio) {}

  // Starts one exchange. False if the radio refused (then error() is set).
  bool start(uint32_t address, uint32_t nowMs, uint32_t timeoutMs);
  // Busy while waiting; Done or Failed exactly once, then Idle.
  Status poll(uint32_t nowMs);
  void abort();

  bool busy() const { return busy_; }
  const Result& result() const { return result_; }
  const char* error() const { return error_; }  // "timeout" / "radio error"
  int errorCode() const { return errorCode_; }

 private:
  Status fail(const char* error, int code);

  Radio& radio_;
  bool busy_ = false;
  uint32_t startedMs_ = 0;
  uint32_t timeoutMs_ = 0;
  Result result_;
  const char* error_ = nullptr;
  int errorCode_ = 0;
};

class Slave {
 public:
  static constexpr uint32_t kRetryMs = 1000;

  explicit Slave(Radio& radio) : radio_(radio) {}

  // Applies a new beacon number/address and re-arms.
  void configure(long beacon, uint32_t address);
  void poll(uint32_t nowMs, telemetry::Output& out);

  bool armed() const { return armed_; }
  uint32_t responses() const { return responses_; }
  uint32_t discards() const { return discards_; }

 private:
  Radio& radio_;
  long beacon_ = 1;
  uint32_t address_ = 0;
  bool configured_ = false;
  bool armed_ = false;
  uint32_t retryAtMs_ = 0;
  bool errorReported_ = false;
  uint32_t responses_ = 0;
  uint32_t discards_ = 0;
};

// Wrap-safe "now is at or after when" for millisecond counters.
inline bool reached(uint32_t now, uint32_t when) { return static_cast<int32_t>(now - when) >= 0; }

}  // namespace ranging
