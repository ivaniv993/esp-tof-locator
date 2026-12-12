#pragma once

#include <stddef.h>
#include <stdint.h>

#include "output.h"
#include "ranging.h"

// Tag-side polling of all beacons.
//
// One cycle visits every target in order. Per target it runs `samples`
// exchanges and keeps the median (robust against single multipath
// outliers), then reports a `range` event. A beacon that fails twice in a
// row before any success is skipped for the rest of the cycle, so a missing
// beacon costs about two timeouts. Cycles start every `periodMs` (start to
// start, or right away if a cycle took longer).
//
// A calibration job measures one beacon at a known distance; it interrupts
// the current cycle, and cycles resume afterwards.
//
// Hardware-independent.

namespace ranging {

constexpr size_t kMaxTargets = 8;
constexpr uint8_t kMaxSamples = 32;

struct Target {
  long id = 0;
  uint32_t address = 0;
  double offsetM = 0.0;  // subtracted from the distance
};

struct PollerConfig {
  Target targets[kMaxTargets];
  size_t count = 0;
  uint8_t samples = 5;
  double bwKhz = 1625.0;
  uint32_t periodMs = 500;  // 0 = paused (calibration still runs)
  uint32_t timeoutMs = 20;  // per exchange
};

struct BeaconRange {
  long id = 0;
  bool ok = false;
  uint8_t good = 0;         // successful exchanges
  uint8_t tried = 0;
  double meters = 0.0;      // median distance with the offset applied
  double rawMeters = 0.0;   // median distance before the offset
  int32_t raw = 0;          // median raw value (rounded)
  double spread = 0.0;      // max - min of the good samples, m
  int32_t rssiRaw = -1;     // of the last good exchange
  Switch sw = Switch::None; // of the last good exchange
  const char* err = nullptr;
  int code = 0;
};

struct Calibration {
  long id = 0;
  bool ok = false;
  uint8_t good = 0;
  uint8_t tried = 0;
  double trueM = 0.0;
  double measuredM = 0.0;  // median distance before any offset
  double offsetM = 0.0;    // measured - true
  double spread = 0.0;
  const char* err = nullptr;
};

enum class PollEvent : uint8_t { None, Cycle, Calibration };

// Median of n values (n >= 1); sorts `values` in place.
double median(int32_t* values, size_t n);

class Poller {
 public:
  static constexpr uint8_t kSkipAfterFailures = 2;
  static constexpr uint8_t kCalibrationGiveUp = 5;

  explicit Poller(Radio& radio) : master_(radio) {}

  // Applies a new configuration and restarts cycling (aborts any job).
  void configure(const PollerConfig& config);
  // Starts a calibration job; false if the arguments are invalid.
  bool calibrate(long id, uint32_t address, double trueM, uint8_t samples);

  PollEvent poll(uint32_t nowMs, telemetry::Output& out);

  // Results of the last finished cycle / calibration.
  const BeaconRange* ranges() const { return ranges_; }
  size_t rangeCount() const { return rangeCount_; }
  uint32_t cycles() const { return cycles_; }
  const Calibration& calibration() const { return calibration_; }
  bool calibrating() const { return mode_ == Mode::Calibrate; }
  const PollerConfig& config() const { return config_; }

 private:
  enum class Mode : uint8_t { Idle, Cycle, Calibrate };

  struct Job {
    long id = 0;
    uint32_t address = 0;
    uint8_t samples = 0;
    uint8_t giveUpAfter = 0;
    uint8_t tried = 0;
    uint8_t good = 0;
    uint8_t consecutiveFails = 0;
    int32_t raws[kMaxSamples];
    int32_t rssiRaw = -1;
    Switch sw = Switch::None;
    const char* err = nullptr;
    int code = 0;
  };

  void beginJob(long id, uint32_t address, uint8_t samples, uint8_t giveUpAfter);
  // Advances the current job; true when it is finished.
  bool stepJob(uint32_t nowMs);
  void finishTarget(telemetry::Output& out);
  void scheduleNext(uint32_t nowMs);

  Master master_;
  PollerConfig config_;
  Mode mode_ = Mode::Idle;
  bool scheduled_ = false;
  uint32_t nextMs_ = 0;
  uint32_t cycleStartMs_ = 0;
  size_t index_ = 0;
  Job job_;
  double calibrationTrueM_ = 0.0;
  BeaconRange current_[kMaxTargets];
  BeaconRange ranges_[kMaxTargets];
  size_t rangeCount_ = 0;
  uint32_t cycles_ = 0;
  Calibration calibration_;
};

}  // namespace ranging
