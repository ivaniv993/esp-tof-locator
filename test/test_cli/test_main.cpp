#include <math.h>
#include <string.h>
#include <unity.h>

#include <string>
#include <vector>

#include "cli.h"

namespace {

struct CaptureOutput : telemetry::Output {
  std::vector<std::string> lines;
  void line(const char* text) override { lines.emplace_back(text); }
};

bool echoHandler(const cli::Args& args, cli::Context& ctx) {
  ctx.reply.field("argc", static_cast<unsigned>(args.argc()));
  if (args.argc() > 0) ctx.reply.field("first", args.arg(0));
  return true;
}

bool failHandler(const cli::Args&, cli::Context& ctx) {
  ctx.reply.field("err", "nope");
  return false;
}

bool extraLineHandler(const cli::Args&, cli::Context& ctx) {
  ctx.out.line("{\"type\":\"event\"}");
  return true;
}

int userCounter = 0;
bool userHandler(const cli::Args&, cli::Context& ctx) {
  ++*static_cast<int*>(ctx.user);
  return true;
}

void feedString(cli::Shell& shell, const char* text, telemetry::Output& out) {
  for (const char* p = text; *p != '\0'; ++p) shell.feed(*p, out);
}

}  // namespace

void setUp() {}
void tearDown() {}

static void test_tokenize_plain_and_quoted() {
  char line[] = "  set  name \"north mast\"   7 ";
  const char* tokens[8];
  bool truncated = true;
  const size_t n = cli::tokenize(line, tokens, 8, &truncated);
  TEST_ASSERT_EQUAL_UINT(4, n);
  TEST_ASSERT_FALSE(truncated);
  TEST_ASSERT_EQUAL_STRING("set", tokens[0]);
  TEST_ASSERT_EQUAL_STRING("name", tokens[1]);
  TEST_ASSERT_EQUAL_STRING("north mast", tokens[2]);
  TEST_ASSERT_EQUAL_STRING("7", tokens[3]);
}

static void test_tokenize_truncates() {
  char line[] = "a b c d";
  const char* tokens[2];
  bool truncated = false;
  TEST_ASSERT_EQUAL_UINT(2, cli::tokenize(line, tokens, 2, &truncated));
  TEST_ASSERT_TRUE(truncated);
}

static void test_tokenize_empty() {
  char line[] = "   \t ";
  const char* tokens[4];
  TEST_ASSERT_EQUAL_UINT(0, cli::tokenize(line, tokens, 4, nullptr));
}

static void test_parse_numbers() {
  long l = 0;
  double d = 0;
  TEST_ASSERT_TRUE(cli::parseLong("-42", &l));
  TEST_ASSERT_EQUAL_INT32(-42, l);
  TEST_ASSERT_FALSE(cli::parseLong("42x", &l));
  TEST_ASSERT_FALSE(cli::parseLong("", &l));
  TEST_ASSERT_TRUE(cli::parseDouble("49.8397", &d));
  TEST_ASSERT_TRUE(fabs(d - 49.8397) < 1e-12);  // Unity double asserts are off by default
  TEST_ASSERT_FALSE(cli::parseDouble("1.2.3", &d));
  TEST_ASSERT_FALSE(cli::parseDouble("nan", &d));
}

static void test_dispatch_known_command() {
  cli::Shell shell;
  TEST_ASSERT_TRUE(shell.add({"echo", "echo [x]", "Echo", echoHandler, nullptr}));
  CaptureOutput out;
  feedString(shell, "echo hello world\r\n", out);
  TEST_ASSERT_EQUAL_UINT(1, out.lines.size());
  TEST_ASSERT_EQUAL_STRING(
      "{\"type\":\"reply\",\"cmd\":\"echo\",\"argc\":2,\"first\":\"hello\",\"ok\":true}",
      out.lines[0].c_str());
}

static void test_unknown_command() {
  cli::Shell shell;
  CaptureOutput out;
  feedString(shell, "bogus\n", out);
  TEST_ASSERT_EQUAL_UINT(1, out.lines.size());
  TEST_ASSERT_EQUAL_STRING(
      "{\"type\":\"reply\",\"cmd\":\"bogus\",\"ok\":false,\"err\":\"unknown command\"}",
      out.lines[0].c_str());
}

static void test_failing_handler() {
  cli::Shell shell;
  shell.add({"fail", "fail", "Always fails", failHandler, nullptr});
  CaptureOutput out;
  feedString(shell, "fail\n", out);
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"reply\",\"cmd\":\"fail\",\"err\":\"nope\",\"ok\":false}",
                           out.lines[0].c_str());
}

static void test_extra_lines_come_before_reply() {
  cli::Shell shell;
  shell.add({"x", "x", "Extra", extraLineHandler, nullptr});
  CaptureOutput out;
  feedString(shell, "x\n", out);
  TEST_ASSERT_EQUAL_UINT(2, out.lines.size());
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"event\"}", out.lines[0].c_str());
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"reply\",\"cmd\":\"x\",\"ok\":true}", out.lines[1].c_str());
}

static void test_user_pointer_is_passed() {
  cli::Shell shell;
  userCounter = 0;
  shell.add({"inc", "inc", "Increment", userHandler, &userCounter});
  CaptureOutput out;
  feedString(shell, "inc\ninc\n", out);
  TEST_ASSERT_EQUAL_INT(2, userCounter);
}

static void test_empty_lines_are_ignored() {
  cli::Shell shell;
  CaptureOutput out;
  feedString(shell, "\n\r\n   \n", out);
  TEST_ASSERT_EQUAL_UINT(0, out.lines.size());
}

static void test_line_too_long() {
  cli::Shell shell;
  shell.add({"echo", "echo", "Echo", echoHandler, nullptr});
  CaptureOutput out;
  std::string longLine(cli::Shell::kMaxLine + 10, 'a');
  longLine += "\necho ok\n";
  feedString(shell, longLine.c_str(), out);
  TEST_ASSERT_EQUAL_UINT(2, out.lines.size());
  TEST_ASSERT_EQUAL_STRING(
      "{\"type\":\"reply\",\"cmd\":\"\",\"ok\":false,\"err\":\"line too long\"}",
      out.lines[0].c_str());
  // The shell recovers and handles the next line normally.
  TEST_ASSERT_NOT_NULL(strstr(out.lines[1].c_str(), "\"first\":\"ok\""));
}

static void test_too_many_arguments() {
  cli::Shell shell;
  shell.add({"echo", "echo", "Echo", echoHandler, nullptr});
  CaptureOutput out;
  feedString(shell, "echo 1 2 3 4 5 6 7 8 9 10 11 12 13\n", out);
  TEST_ASSERT_NOT_NULL(strstr(out.lines[0].c_str(), "\"err\":\"too many arguments\""));
}

static void test_duplicate_and_reserved_names() {
  cli::Shell shell;
  TEST_ASSERT_TRUE(shell.add({"a", "a", "", echoHandler, nullptr}));
  TEST_ASSERT_FALSE(shell.add({"a", "a", "", echoHandler, nullptr}));
  TEST_ASSERT_FALSE(shell.add({"help", "help", "", echoHandler, nullptr}));
  TEST_ASSERT_FALSE(shell.add({"b", "b", "", nullptr, nullptr}));
}

static void test_help_lists_commands() {
  cli::Shell shell;
  shell.add({"version", "version", "Firmware version", echoHandler, nullptr});
  CaptureOutput out;
  feedString(shell, "help\n", out);
  TEST_ASSERT_EQUAL_UINT(3, out.lines.size());  // help, version, reply
  TEST_ASSERT_NOT_NULL(strstr(out.lines[1].c_str(), "\"cmd\":\"version\""));
  TEST_ASSERT_EQUAL_STRING("{\"type\":\"reply\",\"cmd\":\"help\",\"count\":2,\"ok\":true}",
                           out.lines[2].c_str());
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_tokenize_plain_and_quoted);
  RUN_TEST(test_tokenize_truncates);
  RUN_TEST(test_tokenize_empty);
  RUN_TEST(test_parse_numbers);
  RUN_TEST(test_dispatch_known_command);
  RUN_TEST(test_unknown_command);
  RUN_TEST(test_failing_handler);
  RUN_TEST(test_extra_lines_come_before_reply);
  RUN_TEST(test_user_pointer_is_passed);
  RUN_TEST(test_empty_lines_are_ignored);
  RUN_TEST(test_line_too_long);
  RUN_TEST(test_too_many_arguments);
  RUN_TEST(test_duplicate_and_reserved_names);
  RUN_TEST(test_help_lists_commands);
  return UNITY_END();
}
