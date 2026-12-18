#include "core_commands.h"

#include <Arduino.h>
#include <Esp.h>
#include <string.h>

#include "app.h"
#include "board.h"
#include "display.h"

namespace app {

namespace {

bool cmdVersion(const cli::Args&, cli::Context& ctx) {
  ctx.reply.field("role", roleName(role())).field("version", version());
  return true;
}

bool cmdInfo(const cli::Args&, cli::Context& ctx) {
  ctx.reply.field("role", roleName(role()))
      .field("version", version())
      .field("mac", board::macString())
      .field("chip", ESP.getChipModel())
      .field("chip_rev", static_cast<unsigned>(ESP.getChipRevision()))
      .field("flash", static_cast<unsigned long>(ESP.getFlashChipSize()))
      .field("heap_free", static_cast<unsigned long>(ESP.getFreeHeap()))
      .field("psram", static_cast<unsigned long>(ESP.getPsramSize()))
      .field("uptime_ms", static_cast<unsigned long>(millis()))
      .field("oled", display::present())
      .field("reset", board::resetReason())
      .field("boot_ms", static_cast<unsigned long>(bootTimes().total))
      .field("boot_setup_ms", static_cast<unsigned long>(bootTimes().beforeSetup))
      .field("boot_display_ms", static_cast<unsigned long>(bootTimes().display))
      .field("boot_settings_ms", static_cast<unsigned long>(bootTimes().settings))
      .field("boot_radio_ms", static_cast<unsigned long>(bootTimes().radio))
      .field("oled_state", display::stateName(display::diagnostics().state));
  return true;
}

void oledFields(telemetry::JsonLine& j) {
  const display::Diagnostics& d = display::diagnostics();
  j.field("state", display::stateName(d.state))
      .field("clock", d.busClockHz)
      .field("probe_err", d.probe.err)
      .field("probe_us", d.probe.us)
      .field("cmd_err", d.command.err)
      .field("cmd_us", d.command.us)
      .field("data_err", d.data.err)
      .field("data_us", d.data.us)
      .field("init_ms", d.initMs)
      .field("last_ms", d.lastRedrawMs)
      .field("max_ms", d.maxRedrawMs)
      .field("redraws", d.redraws);
}

// oled               state of the display and of its I2C test transfers
// oled test          run the test again at the current clock
// oled clock <hz>    restart the I2C bus at <hz> and test (until reset)
// `ok` says whether the command ran; `state` says whether the display works.
bool cmdOled(const cli::Args& args, cli::Context& ctx) {
  const char* sub = args.arg(0);
  if (sub != nullptr && strcmp(sub, "test") == 0 && args.argc() == 1) {
    display::retest();
  } else if (sub != nullptr && strcmp(sub, "clock") == 0) {
    long hz = 0;
    if (args.argc() != 2 || !cli::parseLong(args.arg(1), &hz) || hz < 10000 || hz > 1000000) {
      ctx.reply.field("err", "usage: oled clock <10000..1000000>");
      return false;
    }
    display::restartBus(static_cast<unsigned long>(hz));
  } else if (sub != nullptr) {
    ctx.reply.field("err", "usage: oled [test | clock <hz>]");
    return false;
  }
  oledFields(ctx.reply);
  return true;
}

bool cmdReboot(const cli::Args&, cli::Context& ctx) {
  // The reply is sent after the handler returns, so restart a bit later.
  static bool scheduled = false;
  if (!scheduled) {
    scheduled = true;
    xTaskCreate(
        [](void*) {
          vTaskDelay(pdMS_TO_TICKS(200));
          ESP.restart();
        },
        "reboot", 2048, nullptr, 1, nullptr);
  }
  ctx.reply.field("in_ms", 200);
  return true;
}

}  // namespace

void registerCoreCommands(cli::Shell& shell) {
  shell.add({"version", "version", "Firmware role and version", cmdVersion, nullptr});
  shell.add({"info", "info", "Board, chip and runtime information", cmdInfo, nullptr});
  shell.add({"reboot", "reboot", "Restart the device", cmdReboot, nullptr});
  shell.add({"oled", "oled [test | clock <hz>]", "OLED state and I2C test; retry or change the bus clock",
             cmdOled, nullptr});
}

}  // namespace app
