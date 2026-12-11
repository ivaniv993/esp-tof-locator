#include "ranging.h"

#include "json_line.h"
#include "phy.h"

namespace ranging {

namespace {

// Wrap-safe "a is at or after b" for millisecond counters.
bool reached(uint32_t now, uint32_t when) { return static_cast<int32_t>(now - when) >= 0; }

void reportError(telemetry::Output& out, const char* err, int code) {
  telemetry::JsonLineBuf<96> j;
  j.field("type", "error").field("err", err).field("code", code);
  out.line(j.finish());
}

}  // namespace

// ------------------------------------------------------------- Master ----

void Master::configure(const MasterConfig& config) {
  if (busy_) radio_.abort();
  busy_ = false;
  config_ = config;
  scheduled_ = false;  // start the next exchange right away
}

void Master::finish(uint32_t nowMs) {
  busy_ = false;
  if (config_.periodMs == 0) {
    scheduled_ = false;
    return;
  }
  // Keep the period measured from start to start; if the exchange took
  // longer than the period, start the next one immediately.
  const uint32_t next = startedMs_ + config_.periodMs;
  nextMs_ = reached(nowMs, next) ? nowMs : next;
  scheduled_ = true;
}

void Master::report(telemetry::Output& out, Event event, const Result& result) {
  telemetry::JsonLineBuf<160> j;
  j.field("type", "range").field("beacon", config_.beacon);
  if (event == Event::MasterDone) {
    lastMeters_ = rawToMeters(result.raw, config_.bwKhz) - config_.offsetM;
    lastOk_ = true;
    ++ok_;
    j.field("raw", static_cast<long>(result.raw)).field("m", lastMeters_, 3);
    if (result.rssiRaw >= 0) j.field("rssi_raw", static_cast<long>(result.rssiRaw));
    if (result.sw != Switch::None) j.field("sw", result.sw == Switch::Irq ? "irq" : "timer");
    j.field("ok", true);
  } else {
    lastOk_ = false;
    ++failed_;
    j.field("ok", false).field("err", event == Event::MasterTimeout ? "timeout" : "radio error");
    if (event == Event::Error) j.field("code", radio_.lastError());
  }
  hasResult_ = true;
  out.line(j.finish());
}

void Master::poll(uint32_t nowMs, telemetry::Output& out) {
  if (!busy_) {
    if (config_.periodMs == 0) return;
    if (scheduled_ && !reached(nowMs, nextMs_)) return;
    startedMs_ = nowMs;
    if (!radio_.startMaster(config_.address)) {
      report(out, Event::Error, Result());
      finish(nowMs);
      return;
    }
    busy_ = true;
    return;
  }

  Result result;
  const Event event = radio_.poll(&result);
  if (event == Event::None) {
    if (static_cast<uint32_t>(nowMs - startedMs_) < config_.timeoutMs) return;
    radio_.abort();
    report(out, Event::MasterTimeout, result);
  } else if (event == Event::MasterDone || event == Event::MasterTimeout || event == Event::Error) {
    report(out, event, result);
  } else {
    // A slave event on a master is a radio state problem.
    radio_.abort();
    report(out, Event::Error, result);
  }
  finish(nowMs);
}

// -------------------------------------------------------------- Slave ----

void Slave::configure(long beacon, uint32_t address) {
  if (armed_) radio_.abort();
  armed_ = false;
  beacon_ = beacon;
  address_ = address;
  configured_ = true;
  retryAtMs_ = 0;
  errorReported_ = false;
}

void Slave::poll(uint32_t nowMs, telemetry::Output& out) {
  if (!configured_) return;
  if (!armed_) {
    if (retryAtMs_ != 0 && !reached(nowMs, retryAtMs_)) return;
    if (radio_.startSlave(address_)) {
      armed_ = true;
      retryAtMs_ = 0;
      errorReported_ = false;
    } else {
      retryAtMs_ = nowMs + kRetryMs;
      if (retryAtMs_ == 0) retryAtMs_ = 1;
      if (!errorReported_) {
        reportError(out, "ranging slave start failed", radio_.lastError());
        errorReported_ = true;
      }
    }
    return;
  }

  Result result;
  const Event event = radio_.poll(&result);
  if (event == Event::None) return;
  armed_ = false;  // re-armed on the next poll
  telemetry::JsonLineBuf<96> j;
  switch (event) {
    case Event::SlaveDone:
      ++responses_;
      j.field("type", "response").field("beacon", beacon_).field("count", static_cast<unsigned long>(responses_));
      out.line(j.finish());
      break;
    case Event::SlaveDiscard:
      ++discards_;
      j.field("type", "discard").field("beacon", beacon_).field("count", static_cast<unsigned long>(discards_));
      out.line(j.finish());
      break;
    default:
      reportError(out, "ranging slave error", radio_.lastError());
      break;
  }
}

}  // namespace ranging
