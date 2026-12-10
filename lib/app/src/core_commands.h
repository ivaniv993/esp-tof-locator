#pragma once

#include "cli.h"

namespace app {

// Commands every device has: version, info, reboot.
void registerCoreCommands(cli::Shell& shell);

}  // namespace app
