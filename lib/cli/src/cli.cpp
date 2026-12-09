#include "cli.h"

#include <errno.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace cli {

namespace {

bool isSpace(char c) { return c == ' ' || c == '\t'; }

void replyHeader(telemetry::JsonLine& reply, const char* cmd) {
  reply.reset();
  reply.field("type", "reply").field("cmd", cmd);
}

}  // namespace

size_t tokenize(char* line, const char** tokens, size_t maxTokens, bool* truncated) {
  size_t count = 0;
  if (truncated != nullptr) *truncated = false;
  char* p = line;
  while (*p != '\0') {
    while (isSpace(*p)) ++p;
    if (*p == '\0') break;
    if (count == maxTokens) {
      if (truncated != nullptr) *truncated = true;
      break;
    }
    if (*p == '"') {
      ++p;
      tokens[count++] = p;
      while (*p != '\0' && *p != '"') ++p;
    } else {
      tokens[count++] = p;
      while (*p != '\0' && !isSpace(*p)) ++p;
    }
    if (*p != '\0') *p++ = '\0';
  }
  return count;
}

bool parseLong(const char* text, long* value) {
  if (text == nullptr || *text == '\0') return false;
  char* end = nullptr;
  errno = 0;
  const long v = strtol(text, &end, 10);
  if (errno != 0 || end == text || *end != '\0') return false;
  *value = v;
  return true;
}

bool parseDouble(const char* text, double* value) {
  if (text == nullptr || *text == '\0') return false;
  char* end = nullptr;
  errno = 0;
  const double v = strtod(text, &end);
  if (errno != 0 || end == text || *end != '\0' || isnan(v) || isinf(v)) return false;
  *value = v;
  return true;
}

Shell::Shell() { line_[0] = '\0'; }

bool Shell::add(const Command& command) {
  if (count_ >= kMaxCommands || command.name == nullptr || command.handler == nullptr) return false;
  if (strcmp(command.name, "help") == 0 || find(command.name) != nullptr) return false;
  commands_[count_++] = command;
  return true;
}

const Command* Shell::find(const char* name) const {
  for (size_t i = 0; i < count_; ++i) {
    if (strcmp(commands_[i].name, name) == 0) return &commands_[i];
  }
  return nullptr;
}

bool Shell::feed(char c, telemetry::Output& out) {
  if (c == '\r') return false;
  if (c != '\n') {
    if (discarding_) return false;
    if (lineLen_ >= kMaxLine) {
      discarding_ = true;
      return false;
    }
    line_[lineLen_++] = c;
    return false;
  }

  // End of line.
  if (discarding_) {
    discarding_ = false;
    lineLen_ = 0;
    replyHeader(reply_, "");
    reply_.field("ok", false).field("err", "line too long");
    out.line(reply_.finish());
    return true;
  }
  line_[lineLen_] = '\0';
  lineLen_ = 0;
  execute(line_, out);
  return true;
}

void Shell::execute(char* line, telemetry::Output& out) {
  const char* tokens[kMaxTokens];
  bool truncated = false;
  const size_t count = tokenize(line, tokens, kMaxTokens, &truncated);
  if (count == 0) return;  // empty line: nothing to do

  const char* name = tokens[0];
  replyHeader(reply_, name);

  if (truncated) {
    reply_.field("ok", false).field("err", "too many arguments");
    out.line(reply_.finish());
    return;
  }

  if (strcmp(name, "help") == 0) {
    runHelp(out, reply_);
    out.line(reply_.finish());
    return;
  }

  const Command* command = find(name);
  if (command == nullptr) {
    reply_.field("ok", false).field("err", "unknown command");
    out.line(reply_.finish());
    return;
  }

  Args args;
  args.count = count;
  args.tokens = tokens;
  Context ctx{reply_, out, command->user};
  const bool ok = command->handler(args, ctx);
  // Handlers may have emitted other lines through ctx.out, which can reuse
  // their own buffers but never reply_, so the reply is still intact here.
  reply_.field("ok", ok);
  out.line(reply_.finish());
}

void Shell::runHelp(telemetry::Output& out, telemetry::JsonLine& reply) {
  telemetry::JsonLineBuf<256> entry;
  entry.field("type", "help").field("cmd", "help").field("usage", "help").field("help", "List commands");
  out.line(entry.finish());
  for (size_t i = 0; i < count_; ++i) {
    entry.reset();
    entry.field("type", "help")
        .field("cmd", commands_[i].name)
        .field("usage", commands_[i].usage != nullptr ? commands_[i].usage : commands_[i].name)
        .field("help", commands_[i].help != nullptr ? commands_[i].help : "");
    out.line(entry.finish());
  }
  reply.field("count", static_cast<unsigned>(count_ + 1)).field("ok", true);
}

}  // namespace cli
