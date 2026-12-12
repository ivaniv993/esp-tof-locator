#include "ranging.h"

#include "json_line.h"

namespace ranging {

namespace {

void reportError(telemetry::Output& out, const char* err, int code) {
  telemetry::JsonLineBuf<96> j;
  j.field("type", "error").field("err", err).field("code", code);
  out.line(j.finish());
}

}  // namespace

const char* switchName(Switch sw) {
  switch (sw) {
    case Switch::Irq: return "irq";
    case Switch::Timer: return "timer";
    default: return nullptr;
  }
}

// ------------------------------------------------------------- Master ----

bool Master::start(uint32_t address, uint32_t nowMs, uint32_t timeoutMs) {
  if (busy_) abort();
  result_ = Result();
  error_ = nullptr;
  errorCode_ = 0;
  if (!radio_.startMaster(address)) {
    fail("radio error", radio_.lastError());
    return false;
  }
  busy_ = true;
  startedMs_ = nowMs;
  timeoutMs_ = timeoutMs;
  return true;
}

Master::Status Master::fail(const char* error, int code) {
  busy_ = false;
  error_ = error;
  errorCode_ = code;
  return Status::Failed;
}

Master::Status Master::poll(uint32_t nowMs) {
  if (!busy_) return Status::Idle;
  Result r;
  switch (radio_.poll(&r)) {
    case Event::None:
      if (static_cast<uint32_t>(nowMs - startedMs_) < timeoutMs_) return Status::Busy;
      radio_.abort();
      return fail("timeout", 0);
    case Event::MasterDone:
      busy_ = false;
      result_ = r;
      return Status::Done;
    case Event::MasterTimeout:
      return fail("timeout", 0);
    case Event::Error:
      return fail("radio error", radio_.lastError());
    default:
      // A slave event on a master is a radio state problem.
      radio_.abort();
      return fail("radio error", radio_.lastError());
  }
}

void Master::abort() {
  if (busy_) radio_.abort();
  busy_ = false;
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
