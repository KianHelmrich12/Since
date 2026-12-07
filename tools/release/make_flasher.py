#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Baut den Web-Flasher für GitHub Pages aus docs/flasher/ (esp-web-tools).

  python3 tools/release/make_flasher.py --version 1.2.3 --site site \\
      --factory firmware.factory.bin --littlefs littlefs.bin --partitions partitions.bin \\
      --release-url https://github.com/OWNER/REPO/releases/tag/v1.2.3

Ergebnis (Pfade relativ zu --site):
  index.html                          Flasher-Seite (Platzhalter ersetzt)
  manifest.json                       esp-web-tools-Manifest
  flasher/firmware.factory-<v>.bin    Bootloader + Partitionstabelle + App, Offset 0
  update/littlefs-<v>.bin             Web-Oberfläche; dieselbe Datei nutzt auch das OTA-Update

Den LittleFS-Offset liest das Skript aus der gebauten Partitionstabelle (partitions.bin),
damit Flasher und Partitionierung nie auseinanderlaufen.
"""
import argparse
import json
import os
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import release_lib as rl  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TEMPLATE_DIR = os.path.join(ROOT, "docs", "flasher")

PART_MAGIC = 0x50AA
TYPE_DATA = 0x01
SUBTYPES_FS = (0x82, 0x83)  # spiffs, littlefs (Arduino-ESP32 nutzt für LittleFS „spiffs“)


def parse_partitions(data):
    """ESP-IDF-Partitionstabelle (32-Byte-Einträge) → Liste von dicts."""
    parts = []
    for i in range(0, len(data) - 31, 32):
        magic, ptype, subtype, offset, size = struct.unpack_from("<HBBII", data, i)
        if magic != PART_MAGIC:
            break
        label = data[i + 12:i + 28].split(b"\0", 1)[0].decode("ascii", "replace")
        parts.append({"type": ptype, "subtype": subtype, "offset": offset, "size": size, "label": label})
    return parts


def filesystem_partition(parts):
    fs = [p for p in parts if p["type"] == TYPE_DATA and p["subtype"] in SUBTYPES_FS]
    if len(fs) != 1:
        raise ValueError("erwarte genau eine LittleFS/SPIFFS-Partition, gefunden: %d" % len(fs))
    return fs[0]


def build(version, site, factory, littlefs, partitions, release_url="", template_dir=TEMPLATE_DIR):
    if not rl.is_release_version(version):
        raise ValueError("keine Release-Version: %r" % version)
    with open(partitions, "rb") as f:
        fs = filesystem_partition(parse_partitions(f.read()))
    fs_size = os.path.getsize(littlefs)
    if fs_size > fs["size"]:
        raise ValueError("littlefs.bin (%d Byte) ist größer als die Partition %s (%d Byte)"
                         % (fs_size, fs["label"], fs["size"]))

    factory_rel = "flasher/firmware.factory-%s.bin" % version
    littlefs_rel = "update/littlefs-%s.bin" % version
    for src, rel in ((factory, factory_rel), (littlefs, littlefs_rel)):
        dst = os.path.join(site, rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copyfile(src, dst)

    with open(os.path.join(template_dir, "manifest.json"), encoding="utf-8") as f:
        manifest = json.load(f)
    manifest["version"] = version
    build_ = manifest["builds"][0]
    build_["parts"] = [
        {"path": factory_rel, "offset": 0},
        {"path": littlefs_rel, "offset": fs["offset"]},
    ]
    with open(os.path.join(site, "manifest.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(rl.dump_json(manifest))

    with open(os.path.join(template_dir, "index.html"), encoding="utf-8") as f:
        html = f.read()
    html = (html.replace("__VERSION__", version)
                .replace("__LITTLEFS_OFFSET__", "0x%X" % fs["offset"])
                .replace("__RELEASE_URL__", release_url or "#"))
    with open(os.path.join(site, "index.html"), "w", encoding="utf-8", newline="\n") as f:
        f.write(html)
    return manifest


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--version", required=True)
    p.add_argument("--site", required=True, help="Zielverzeichnis der Pages-Seite")
    p.add_argument("--factory", required=True, help="firmware.factory.bin")
    p.add_argument("--littlefs", required=True, help="littlefs.bin")
    p.add_argument("--partitions", required=True, help="partitions.bin aus dem Build")
    p.add_argument("--release-url", default="")
    a = p.parse_args(argv)
    try:
        m = build(a.version, a.site, a.factory, a.littlefs, a.partitions, a.release_url)
    except (ValueError, OSError, KeyError) as e:
        print("make_flasher: %s" % e, file=sys.stderr)
        return 1
    print("Flasher %s: %s" % (a.version, ", ".join("%s@0x%X" % (x["path"], x["offset"])
                                                     for x in m["builds"][0]["parts"])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
