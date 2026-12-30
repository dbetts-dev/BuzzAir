#!/usr/bin/env python3
"""Build manifest.json for a stable release.

  make_manifest.py <dir of built images> <out dir> [--release TAG] [--notes TEXT]

<dir>/<env>/firmware.bin for each env below. Copies each image to
<out>/<env>/firmware.bin and writes <out>/manifest.json: per image the
firmware version (read from the source it was built from), size and
SHA-256. URLs are relative to the manifest, so it works from any host.

Keys are "<role>/<board>"; for the Bridge they match the board name
inside the image (src/hive_bridge/ota.cpp), which is what stops a wrong
image from being installed.
"""
import argparse, datetime, hashlib, json, pathlib, re, shutil, subprocess, sys

ROOT = pathlib.Path(__file__).resolve().parent.parent

# lib/common/config.h holds two versions: the LED strip builds' ("1.9.20L",
# first, under BUZZAIR_LED_STRIP) and everything else's.
FW = r'BUZZAIR_FW_VERSION\s*=\s*"([0-9.]+)"'
FW_LED = r'BUZZAIR_FW_VERSION\s*=\s*"([0-9.]+L)"'

# key -> (PlatformIO env, file holding the version, regex for it)
IMAGES = {
    "hive_bridge/s3-supermini": ("hive_bridge_s3sm", "src/hive_bridge/main.cpp",
                                 r'HIVE_BRIDGE_FW_VERSION\[\]\s*=\s*"([^"]+)"'),
    "hive_bridge/s3-feather": ("hive_bridge", "src/hive_bridge/main.cpp",
                               r'HIVE_BRIDGE_FW_VERSION\[\]\s*=\s*"([^"]+)"'),
    "hive_bridge/xiao-c3": ("hive_bridge_c3", "src/hive_bridge/main.cpp",
                            r'HIVE_BRIDGE_FW_VERSION\[\]\s*=\s*"([^"]+)"'),
    "hive/xiao-c3": ("buzzair_hive", "lib/common/config.h", FW),
    "hive/s3-supermini": ("buzzair_hive_s3sm", "lib/common/config.h", FW),
    "controller/s3": ("controller_s3", "lib/common/config.h", FW),
    # XIAO controllers (fw 1.6.0): same receiver, own image tags
    # ("BuzzAirImage:controller/c3" / "controller/c5"), so radio
    # updates work once the Hive is given the matching image.
    "controller/c3": ("controller", "lib/common/config.h", FW),
    "controller/c5": ("controller_c5", "lib/common/config.h", FW),
    # Controllers with their own lights. Not offered by the console yet; the
    # key names the build, the image tag inside is the plain board's.
    "controller/s3-leds": ("controller_s3_leds", "lib/common/config.h", FW_LED),
    "controller/s3-leds14": ("controller_s3_leds14", "lib/common/config.h", FW_LED),
    "controller/c3-bff": ("controller_c3_bff", "lib/common/config.h", FW_LED),
    "buzzlight/esp32": ("buzzlight", "lib/common/config.h", FW),
    "buzztouch/firebeetle-c5": ("buzztouch_c5", "platformio.ini",
                                r'BUZZTOUCH_FW=\\"([^"\\]+)\\"'),
}


def version(path, rx):
    m = re.search(rx, (ROOT / path).read_text(encoding="utf-8"))
    if not m:
        sys.exit("no version in %s" % path)
    return m.group(1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("built")
    ap.add_argument("out")
    ap.add_argument("--release", default="")
    ap.add_argument("--notes", default="")
    a = ap.parse_args()
    built, out = pathlib.Path(a.built), pathlib.Path(a.out)
    images = {}
    for key, (env, src, rx) in IMAGES.items():
        bin_ = built / env / "firmware.bin"
        if not bin_.exists():
            sys.exit("missing %s" % bin_)
        data = bin_.read_bytes()
        if data[:1] != b"\xe9":
            sys.exit("%s is not an ESP32 app image" % bin_)
        (out / env).mkdir(parents=True, exist_ok=True)
        shutil.copyfile(bin_, out / env / "firmware.bin")
        images[key] = {"fw": version(src, rx), "size": len(data),
                       "sha256": hashlib.sha256(data).hexdigest(),
                       "url": "%s/firmware.bin" % env}
    try:
        commit = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    except Exception:
        commit = ""
    manifest = {"schema": 1, "channel": "stable", "release": a.release,
                "built": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
                "commit": commit, "notes": a.notes, "images": images}
    (out / "manifest.json").write_text(json.dumps(manifest, indent=1) + "\n", encoding="utf-8")
    print(json.dumps(manifest, indent=1))


if __name__ == "__main__":
    main()
