#include "session_log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "json_line.h"

namespace sessionlog {

namespace {

SessionLog* self(cli::Context& ctx) { return static_cast<SessionLog*>(ctx.user); }

void writeState(telemetry::JsonLine& j, const SessionLog& log) {
  j.field("active", log.active()).field("file", log.fileName());
  j.field("lines", static_cast<unsigned long>(log.lines())).field("bytes", static_cast<unsigned long>(log.bytes()));
  if (log.error() != nullptr) j.field("log_err", log.error());
}

bool cmdLog(const cli::Args& args, cli::Context& ctx) {
  SessionLog& log = *self(ctx);
  const char* action = args.arg(0);
  if (action == nullptr) {
    writeState(ctx.reply, log);
    return true;
  }
  if (strcmp(action, "start") == 0 && args.argc() <= 2) {
    long long epoch = 0;
    if (args.argc() == 2) {
      char* end = nullptr;
      epoch = strtoll(args.arg(1), &end, 10);
      if (end == args.arg(1) || *end != '\0' || epoch < 0) {
        ctx.reply.field("err", "usage: log start [epoch_ms]");
        return false;
      }
    }
    const char* err = nullptr;
    if (!log.start(static_cast<unsigned long long>(epoch), &err)) {
      ctx.reply.field("err", err);
      return false;
    }
    writeState(ctx.reply, log);
    return true;
  }
  if (strcmp(action, "stop") == 0 && args.argc() == 1) {
    log.stop();
    writeState(ctx.reply, log);
    return true;
  }
  ctx.reply.field("err", "usage: log [start [epoch_ms]|stop]");
  return false;
}

}  // namespace

void SessionLog::registerCommands(cli::Shell& shell) {
  shell.add({"log", "log [start [epoch_ms]|stop]", "Test-session log on the microSD card", cmdLog, this});
}

bool SessionLog::put(const char* data, size_t size) {
  if (!fs_.write(data, size)) {
    err_ = "write failed";
    active_ = false;
    fs_.close();
    return false;
  }
  bytes_ += static_cast<uint32_t>(size);
  dirty_ = true;
  return true;
}

void SessionLog::line(const char* text) {
  if (!active_ || text == nullptr) return;
  char prefix[24];
  const size_t len = strlen(text);
  if (len >= 2 && text[0] == '{') {
    // {"t":123,  + the rest after '{' ("}" alone becomes {"t":123})
    const bool empty = text[1] == '}';
    const int n = snprintf(prefix, sizeof(prefix), "{\"t\":%lu%s", static_cast<unsigned long>(clock_()),
                           empty ? "" : ",");
    if (!put(prefix, static_cast<size_t>(n)) || !put(text + 1, len - 1)) return;
  } else if (!put(text, len)) {
    return;
  }
  if (!put("\n", 1)) return;
  ++lines_;
}

void SessionLog::poll(uint32_t nowMs) {
  if (!active_ || !dirty_ || nowMs - lastFlushMs_ < kFlushMs) return;
  lastFlushMs_ = nowMs;
  dirty_ = false;
  if (!fs_.flush()) {
    err_ = "write failed";
    active_ = false;
    fs_.close();
  }
}

bool SessionLog::start(unsigned long long epochMs, const char** err) {
  if (active_) stop();
  if (!fs_.mount()) {
    *err = "no card";
    err_ = *err;
    return false;
  }
  if (!fs_.exists(kDirectory) && !fs_.makeDirectory(kDirectory)) {
    *err = "cannot create /tof";
    err_ = *err;
    return false;
  }
  char path[sizeof(file_)];
  unsigned n = 1;
  for (; n <= kMaxFiles; ++n) {
    snprintf(path, sizeof(path), "%s/s%04u.jsonl", kDirectory, n);
    if (!fs_.exists(path)) break;
  }
  if (n > kMaxFiles) {
    *err = "too many files";
    err_ = *err;
    return false;
  }
  if (!fs_.open(path)) {
    *err = "cannot open file";
    err_ = *err;
    return false;
  }
  strcpy(file_, path);
  lines_ = 0;
  bytes_ = 0;
  err_ = nullptr;
  active_ = true;
  lastFlushMs_ = clock_();

  telemetry::JsonLineBuf<128> j;
  j.field("type", "session").field("state", "start").field("file", file_).field("epoch_ms", epochMs);
  line(j.finish());
  if (active_) fs_.flush();
  return active_;
}

void SessionLog::stop() {
  if (!active_) return;
  telemetry::JsonLineBuf<96> j;
  j.field("type", "session").field("state", "stop").field("lines", static_cast<unsigned long>(lines_ + 1));
  line(j.finish());
  if (active_) fs_.flush();
  fs_.close();
  active_ = false;
}

}  // namespace sessionlog
