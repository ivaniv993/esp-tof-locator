#include "poller.h"

#include <math.h>

#include "json_line.h"
#include "phy.h"

namespace ranging {

double median(int32_t* values, size_t n) {
  for (size_t i = 1; i < n; ++i) {  // insertion sort, n <= kMaxSamples
    const int32_t v = values[i];
    size_t j = i;
    while (j > 0 && values[j - 1] > v) {
      values[j] = values[j - 1];
      --j;
    }
    values[j] = v;
  }
  if (n % 2 == 1) return values[n / 2];
  return (static_cast<double>(values[n / 2 - 1]) + values[n / 2]) / 2.0;
}

void Poller::configure(const PollerConfig& config) {
  master_.abort();
  config_ = config;
  if (config_.count > kMaxTargets) config_.count = kMaxTargets;
  if (config_.samples < 1) config_.samples = 1;
  if (config_.samples > kMaxSamples) config_.samples = kMaxSamples;
  mode_ = Mode::Idle;
  scheduled_ = false;
}

bool Poller::calibrate(long id, uint32_t address, double trueM, uint8_t samples) {
  if (samples < 1 || samples > kMaxSamples || !(trueM >= 0.0)) return false;
  master_.abort();
  mode_ = Mode::Calibrate;
  calibrationTrueM_ = trueM;
  beginJob(id, address, samples, kCalibrationGiveUp);
  return true;
}

void Poller::beginJob(long id, uint32_t address, uint8_t samples, uint8_t giveUpAfter) {
  job_ = Job();
  job_.id = id;
  job_.address = address;
  job_.samples = samples;
  job_.giveUpAfter = giveUpAfter;
}

bool Poller::stepJob(uint32_t nowMs) {
  switch (master_.poll(nowMs)) {
    case Master::Status::Busy:
      return false;
    case Master::Status::Done:
      job_.raws[job_.good++] = master_.result().raw;
      job_.rssiRaw = master_.result().rssiRaw;
      job_.sw = master_.result().sw;
      job_.consecutiveFails = 0;
      ++job_.tried;
      break;
    case Master::Status::Failed:
      ++job_.tried;
      ++job_.consecutiveFails;
      job_.err = master_.error();
      job_.code = master_.errorCode();
      break;
    case Master::Status::Idle:
      break;  // nothing started yet
  }
  for (;;) {
    if (job_.tried >= job_.samples) return true;
    if (job_.good == 0 && job_.consecutiveFails >= job_.giveUpAfter) return true;
    if (master_.start(job_.address, nowMs, config_.timeoutMs)) return false;
    ++job_.tried;
    ++job_.consecutiveFails;
    job_.err = master_.error();
    job_.code = master_.errorCode();
  }
}

void Poller::finishTarget(telemetry::Output& out) {
  BeaconRange& r = current_[index_];
  r = BeaconRange();
  r.id = job_.id;
  r.good = job_.good;
  r.tried = job_.tried;
  telemetry::JsonLineBuf<192> j;
  j.field("type", "range").field("beacon", r.id);
  if (job_.good > 0) {
    const double perRaw = rawToMeters(1, config_.bwKhz);
    const double med = median(job_.raws, job_.good);  // sorted afterwards
    r.ok = true;
    r.raw = static_cast<int32_t>(lround(med));
    r.rawMeters = med * perRaw;
    r.meters = r.rawMeters - config_.targets[index_].offsetM;
    r.spread = (job_.raws[job_.good - 1] - job_.raws[0]) * perRaw;
    r.rssiRaw = job_.rssiRaw;
    r.sw = job_.sw;
    j.field("m", r.meters, 3)
        .field("raw", static_cast<long>(r.raw))
        .field("n", static_cast<unsigned>(r.good))
        .field("of", static_cast<unsigned>(r.tried))
        .field("spread", r.spread, 3);
    if (r.rssiRaw >= 0) j.field("rssi_raw", static_cast<long>(r.rssiRaw));
    if (switchName(r.sw) != nullptr) j.field("sw", switchName(r.sw));
    j.field("ok", true);
  } else {
    r.err = job_.err != nullptr ? job_.err : "timeout";
    r.code = job_.code;
    j.field("n", 0).field("of", static_cast<unsigned>(r.tried)).field("ok", false).field("err", r.err);
    if (r.code != 0) j.field("code", r.code);
  }
  out.line(j.finish());
}

void Poller::scheduleNext(uint32_t nowMs) {
  if (config_.periodMs == 0) {
    scheduled_ = false;
    return;
  }
  const uint32_t next = cycleStartMs_ + config_.periodMs;
  nextMs_ = reached(nowMs, next) ? nowMs : next;
  scheduled_ = true;
}

PollEvent Poller::poll(uint32_t nowMs, telemetry::Output& out) {
  if (mode_ == Mode::Idle) {
    if (config_.periodMs == 0 || config_.count == 0) return PollEvent::None;
    if (scheduled_ && !reached(nowMs, nextMs_)) return PollEvent::None;
    mode_ = Mode::Cycle;
    cycleStartMs_ = nowMs;
    index_ = 0;
    beginJob(config_.targets[0].id, config_.targets[0].address, config_.samples, kSkipAfterFailures);
  }

  if (mode_ == Mode::Calibrate) {
    if (!stepJob(nowMs)) return PollEvent::None;
    calibration_ = Calibration();
    calibration_.id = job_.id;
    calibration_.good = job_.good;
    calibration_.tried = job_.tried;
    calibration_.trueM = calibrationTrueM_;
    if (job_.good > 0) {
      const double perRaw = rawToMeters(1, config_.bwKhz);
      calibration_.ok = true;
      calibration_.measuredM = median(job_.raws, job_.good) * perRaw;
      calibration_.offsetM = calibration_.measuredM - calibrationTrueM_;
      calibration_.spread = (job_.raws[job_.good - 1] - job_.raws[0]) * perRaw;
    } else {
      calibration_.err = job_.err != nullptr ? job_.err : "timeout";
    }
    mode_ = Mode::Idle;
    scheduled_ = false;  // resume cycling right away
    return PollEvent::Calibration;
  }

  // Cycle
  if (!stepJob(nowMs)) return PollEvent::None;
  finishTarget(out);
  ++index_;
  if (index_ < config_.count) {
    beginJob(config_.targets[index_].id, config_.targets[index_].address, config_.samples, kSkipAfterFailures);
    return PollEvent::None;
  }
  for (size_t i = 0; i < config_.count; ++i) ranges_[i] = current_[i];
  rangeCount_ = config_.count;
  ++cycles_;
  mode_ = Mode::Idle;
  scheduleNext(nowMs);
  return PollEvent::Cycle;
}

}  // namespace ranging
