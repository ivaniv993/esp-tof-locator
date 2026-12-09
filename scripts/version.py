# PlatformIO pre-build script: injects the firmware version as FW_VERSION.
#
# Version source, in order:
#   1. FW_VERSION environment variable (set by CI if needed)
#   2. `git describe --tags --always --dirty`
#   3. "0.0.0-dev"
#
# The value is also stored in env["FW_VERSION_STR"] for post-build scripts.

import os
import subprocess

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)


def _git_describe(project_dir):
    try:
        out = subprocess.check_output(
            ["git", "describe", "--tags", "--always", "--dirty"],
            cwd=project_dir,
            stderr=subprocess.DEVNULL,
        )
        return out.decode().strip() or None
    except Exception:
        return None


version = (
    os.environ.get("FW_VERSION")
    or _git_describe(env.subst("$PROJECT_DIR"))  # noqa: F821
    or "0.0.0-dev"
)

env["FW_VERSION_STR"] = version  # noqa: F821
env.Append(CPPDEFINES=[("FW_VERSION", '\\"%s\\"' % version)])  # noqa: F821
print("Firmware version: %s" % version)
