#pragma once

#include <stdint.h>

#include "output.h"

// SS-TWR ranging logic for both roles, on top of an abstract radio.
//
// Master (tag): every period starts one exchange with the target beacon,
// waits for the result or a timeout and reports a `range` event.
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

struct MasterConfig {
  long beacon = 1;          // number reported in events
  uint32_t address = 0;     // its ranging address
  double bwKhz = 1625.0;    // for raw -> metres
  double offsetM = 0.0;     // calibration, subtracted
  uint32_t periodMs = 200;  // 0 = paused
  uint32_t timeoutMs = 20;  // software timeout per exchange
};

class Master {
 public:
  explicit Master(Radio& radio) : radio_(radio) {}

  // Applies a new configuration and restarts the cycle (aborts an exchange).
  void configure(const MasterConfig& config);
  void poll(uint32_t nowMs, telemetry::Output& out);

  const MasterConfig& config() const { return config_; }
  bool busy() const { return busy_; }
  bool hasResult() const { return hasResult_; }
  bool lastOk() const { return lastOk_; }
  double lastMeters() const { return lastMeters_; }
  uint32_t okCount() const { return ok_; }
  uint32_t failCount() const { return failed_; }

 private:
  void finish(uint32_t nowMs);
  void report(telemetry::Output& out, Event event, const Result& result);

  Radio& radio_;
  MasterConfig config_;
  bool busy_ = false;
  bool scheduled_ = false;
  uint32_t startedMs_ = 0;
  uint32_t nextMs_ = 0;
  bool hasResult_ = false;
  bool lastOk_ = false;
  double lastMeters_ = 0.0;
  uint32_t ok_ = 0;
  uint32_t failed_ = 0;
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

}  // namespace ranging
