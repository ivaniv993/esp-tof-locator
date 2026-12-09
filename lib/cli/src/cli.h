#pragma once

#include <stddef.h>

#include "json_line.h"
#include "output.h"

// Line-based command shell used over the USB serial port, by people in a
// terminal and by the web configuration page alike.
//
// Request:  one text line, e.g.  `set id 3`  or  `name "north mast"`
// Response: one JSON line        {"type":"reply","cmd":"set","ok":true,...}
//           optionally preceded by other JSON lines (e.g. `help` entries).
//
// Hardware-independent: bytes come in through feed(), lines go out through
// telemetry::Output.

namespace cli {

struct Args {
  size_t count = 0;              // number of tokens, including the command
  const char* const* tokens = nullptr;

  // Token i (0 = command name) or nullptr when absent.
  const char* at(size_t i) const { return i < count ? tokens[i] : nullptr; }
  // Number of arguments after the command name.
  size_t argc() const { return count > 0 ? count - 1 : 0; }
  // Argument i (0 = first argument after the command name) or nullptr.
  const char* arg(size_t i) const { return at(i + 1); }
};

// What a command handler gets to work with.
struct Context {
  telemetry::JsonLine& reply;  // add result fields; on failure add "err"
  telemetry::Output& out;      // for extra lines emitted before the reply
  void* user;                  // Command::user
};

// Returns true on success. On failure, put a reason into ctx.reply "err".
using Handler = bool (*)(const Args& args, Context& ctx);

struct Command {
  const char* name;
  const char* usage;  // e.g. "set <key> <value>"
  const char* help;   // one-line description
  Handler handler;
  void* user;
};

// Splits `line` in place into tokens separated by spaces/tabs. Double quotes
// group a token that contains spaces ("a b"). Returns the number of tokens
// stored (at most maxTokens); *truncated is set when there were more.
size_t tokenize(char* line, const char** tokens, size_t maxTokens, bool* truncated);

// Strict number parsing: the whole string must be a number.
bool parseLong(const char* text, long* value);
bool parseDouble(const char* text, double* value);

class Shell {
 public:
  static constexpr size_t kMaxLine = 160;
  static constexpr size_t kMaxTokens = 12;
  static constexpr size_t kMaxCommands = 32;
  static constexpr size_t kReplySize = 512;

  Shell();

  // Registers a command; false if the table is full or the name is taken.
  // `help` is built in.
  bool add(const Command& command);

  // Feeds one received byte. A command runs when '\n' arrives ('\r' is
  // ignored). Returns true if a line was processed.
  bool feed(char c, telemetry::Output& out);

  // Runs one complete line (modified in place).
  void execute(char* line, telemetry::Output& out);

  size_t commandCount() const { return count_; }
  const Command& command(size_t i) const { return commands_[i]; }

 private:
  const Command* find(const char* name) const;
  void runHelp(telemetry::Output& out, telemetry::JsonLine& reply);

  Command commands_[kMaxCommands];
  size_t count_ = 0;
  char line_[kMaxLine + 1];
  size_t lineLen_ = 0;
  bool discarding_ = false;  // current line exceeded kMaxLine
  telemetry::JsonLineBuf<kReplySize> reply_;
};

}  // namespace cli
