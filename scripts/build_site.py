#!/usr/bin/env python3
"""Assembles the GitHub Pages site.

Copies web/ into the output directory, copies every firmware exported by
scripts/export_parts.py (dist/<env>/) to firmware/<env>/ and writes one
ESP Web Tools manifest per firmware: manifest-<env>.json.

Usage: python scripts/build_site.py [--dist dist] [--web web] [--out site]
"""

import argparse
import json
import os
import shutil
import sys

# PlatformIO MCU name -> ESP Web Tools chipFamily
CHIP_FAMILIES = {
    "esp32": "ESP32",
    "esp32s2": "ESP32-S2",
    "esp32s3": "ESP32-S3",
    "esp32c3": "ESP32-C3",
}

# Each role's firmware.bin must carry its own role marker (lib/ota/src/
# role_marker.cpp) and not the other's, or the Wi-Fi update mode of the boards
# refuses it. Checked here so that such an image is never published.
OTHER_ROLE = {"beacon": "tag", "tag": "beacon"}


def check_role_marker(env_name, firmware_path):
    if env_name not in OTHER_ROLE:
        return
    with open(firmware_path, "rb") as f:
        data = f.read()
    own = b"TOF-ROLE=" + env_name.encode() + b"\0"
    other = b"TOF-ROLE=" + OTHER_ROLE[env_name].encode() + b"\0"
    if own not in data:
        raise SystemExit("%s: firmware.bin has no %r marker; Wi-Fi updates would refuse it" % (env_name, own))
    if other in data:
        raise SystemExit("%s: firmware.bin carries the other role's marker %r" % (env_name, other))


TITLES = {
    "beacon": "ESP ToF Locator: маяк",
    "tag": "ESP ToF Locator: тег",
}


def build_manifest(info, env_name):
    chip = info.get("chip", "esp32s3")
    if chip not in CHIP_FAMILIES:
        raise ValueError("unknown chip %r in %s" % (chip, env_name))
    return {
        "name": TITLES.get(env_name, env_name),
        "version": info.get("version", "0.0.0-dev"),
        # Never offer a full erase: it would wipe the device configuration
        # stored in NVS. The parts below are written one by one and do not
        # touch NVS.
        "new_install_prompt_erase": False,
        "new_install_improv_wait_time": 0,
        "builds": [
            {
                "chipFamily": CHIP_FAMILIES[chip],
                "parts": [
                    {"path": "firmware/%s/%s" % (env_name, p["path"]), "offset": p["offset"]}
                    for p in info["parts"]
                ],
            }
        ],
    }


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dist", default="dist")
    parser.add_argument("--web", default="web")
    parser.add_argument("--out", default="site")
    args = parser.parse_args(argv)

    if os.path.isdir(args.out):
        shutil.rmtree(args.out)
    shutil.copytree(args.web, args.out)

    firmwares = []
    envs = sorted(os.listdir(args.dist)) if os.path.isdir(args.dist) else []
    for env_name in envs:
        parts_file = os.path.join(args.dist, env_name, "parts.json")
        if not os.path.isfile(parts_file):
            continue
        with open(parts_file) as f:
            info = json.load(f)
        for p in info["parts"]:
            if not os.path.isfile(os.path.join(args.dist, env_name, p["path"])):
                raise FileNotFoundError("%s: missing %s" % (env_name, p["path"]))
        check_role_marker(env_name, os.path.join(args.dist, env_name, "firmware.bin"))

        shutil.copytree(
            os.path.join(args.dist, env_name), os.path.join(args.out, "firmware", env_name)
        )
        manifest = build_manifest(info, env_name)
        with open(os.path.join(args.out, "manifest-%s.json" % env_name), "w") as f:
            json.dump(manifest, f, indent=2, ensure_ascii=False)
        firmwares.append({"env": env_name, "version": manifest["version"]})
        print("site: %s %s (%d parts)" % (env_name, manifest["version"], len(info["parts"])))

    if not firmwares:
        print("site: no firmware found in %s" % args.dist, file=sys.stderr)
        return 1

    with open(os.path.join(args.out, "firmware.json"), "w") as f:
        json.dump({"firmwares": firmwares}, f, indent=2)
    return 0


if __name__ == "__main__":
    sys.exit(main())
