#include "core_commands.h"

#include <Arduino.h>
#include <Esp.h>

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
      .field("oled_last_ms", display::lastRedrawMs())
      .field("oled_max_ms", display::maxRedrawMs());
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
}

}  // namespace app
