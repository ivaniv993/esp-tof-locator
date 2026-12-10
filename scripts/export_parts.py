# PlatformIO post-build script: exports the flash images of one environment
# into dist/<env>/ together with parts.json (offset of every image).
#
# The images are kept SEPARATE on purpose (no merged .bin): a merged image is
# padded with 0xFF between partitions and would wipe the NVS partition
# (0x9000), i.e. the beacon/tag configuration, on every web flash. Writing
# bootloader, partition table, boot_app0 and the app one by one leaves NVS
# untouched.

import json
import os
import shutil

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)


def _offset(value):
    return int(env.subst(value), 0)  # noqa: F821


def export_parts(source, target, env):
    pioenv = env.subst("$PIOENV")
    out_dir = os.path.join(env.subst("$PROJECT_DIR"), "dist", pioenv)
    if os.path.isdir(out_dir):
        shutil.rmtree(out_dir)
    os.makedirs(out_dir)

    parts = []
    for offset, path in env.get("FLASH_EXTRA_IMAGES", []):
        path = env.subst(path)
        name = os.path.basename(path)
        shutil.copyfile(path, os.path.join(out_dir, name))
        parts.append({"path": name, "offset": _offset(offset)})

    app_bin = env.subst("$BUILD_DIR/${PROGNAME}.bin")
    shutil.copyfile(app_bin, os.path.join(out_dir, "firmware.bin"))
    parts.append(
        {"path": "firmware.bin", "offset": _offset(env.get("ESP32_APP_OFFSET", "0x10000"))}
    )
    parts.sort(key=lambda p: p["offset"])

    info = {
        "env": pioenv,
        "chip": env.BoardConfig().get("build.mcu", "esp32s3"),
        "version": env.get("FW_VERSION_STR", "0.0.0-dev"),
        "parts": parts,
    }
    with open(os.path.join(out_dir, "parts.json"), "w") as f:
        json.dump(info, f, indent=2)
    print("Exported %d flash images to %s" % (len(parts), out_dir))


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", export_parts)  # noqa: F821
