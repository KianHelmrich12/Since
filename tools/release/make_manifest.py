#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Erzeugt das signierte Update-Manifest (docs/update-protocol.md).

Beispiel:
  UPDATE_SIGNING_KEY=... python3 tools/release/make_manifest.py --version 1.2.3 \\
      --base-url https://kianhelmrich12.github.io/Since/update \\
      --firmware dist/firmware.bin --littlefs dist/littlefs.bin \\
      --min-version 0.9.0 --notes-file notes.txt --out site/update/stable.json

Der Schlüssel kommt aus UPDATE_SIGNING_KEY (Base64 des 32-Byte-Seeds), --key-file oder --seed-hex.
"""
import argparse
import datetime
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import release_lib as rl  # noqa: E402


def default_released():
    epoch = os.environ.get("SOURCE_DATE_EPOCH")
    now = (datetime.datetime.fromtimestamp(int(epoch), datetime.timezone.utc) if epoch
           else datetime.datetime.now(datetime.timezone.utc))
    return now.strftime("%Y-%m-%dT%H:%M:%SZ")


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--version", required=True, help="X.Y.Z oder X.Y.Z-pre (ohne führendes v)")
    p.add_argument("--channel", default="stable", choices=rl.CHANNELS)
    p.add_argument("--product", default=rl.PRODUCT)
    p.add_argument("--min-version", default="", help="ältere Firmware bekommt kein OTA (too_old)")
    notes = p.add_mutually_exclusive_group()
    notes.add_argument("--notes", default="")
    notes.add_argument("--notes-file", help="UTF-8-Datei mit dem Kurztext")
    p.add_argument("--released", default=None, help="ISO-8601 UTC, Standard: jetzt bzw. SOURCE_DATE_EPOCH")
    p.add_argument("--base-url", required=True, help="URL des update/-Verzeichnisses")
    p.add_argument("--firmware", required=True, help="Pfad zu firmware.bin")
    p.add_argument("--littlefs", help="Pfad zu littlefs.bin (optional)")
    p.add_argument("--key-file", help="Datei mit Base64-Seed oder test_key.json")
    p.add_argument("--seed-hex", help="Seed als Hex (nur für Tests)")
    p.add_argument("--pubkey-hex", default=os.environ.get("SINCE_UPDATE_PUBKEY_HEX", ""),
                   help="erwarteter öffentlicher Schlüssel (Standard: SINCE_UPDATE_PUBKEY_HEX)")
    p.add_argument("--out", help="Ausgabedatei (Standard: stdout)")
    a = p.parse_args(argv)

    try:
        if not rl.is_release_version(a.version):
            raise ValueError("--version %r ist keine SemVer-Version X.Y.Z[-pre]" % a.version)
        if a.min_version:
            if not rl.is_release_version(a.min_version):
                raise ValueError("--min-version %r ist keine SemVer-Version" % a.min_version)
            if rl.compare_versions(a.min_version, a.version) > 0:
                raise ValueError("--min-version ist größer als --version")
        seed = rl.load_seed(a.seed_hex, a.key_file)
        if a.pubkey_hex and rl.public_key_hex(seed) != a.pubkey_hex.strip().lower():
            raise ValueError("Signierschlüssel passt nicht zum öffentlichen Schlüssel %s" % a.pubkey_hex)
        text = a.notes
        if a.notes_file:
            with open(a.notes_file, "r", encoding="utf-8") as f:
                text = f.read().strip()
        base = a.base_url.rstrip("/")
        firmware = rl.file_entry("%s/firmware-%s.bin" % (base, a.version), a.firmware)
        littlefs = rl.file_entry("%s/littlefs-%s.bin" % (base, a.version), a.littlefs) if a.littlefs else None
    except (ValueError, KeyError, OSError) as e:
        sys.exit("make_manifest: %s" % e)

    manifest = rl.build_manifest(a.version, a.channel, a.released or default_released(), firmware,
                                 littlefs, a.min_version, text, a.product)
    signed = rl.sign_manifest(manifest, seed)
    # Gegenprobe mit dem abgeleiteten öffentlichen Schlüssel
    rl.verify_manifest(signed, rl.load_public_key(rl.public_key_hex(seed)), a.product)

    out = rl.dump_json(signed)
    if a.out:
        os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write(out)
        print("Manifest %s -> %s (Schlüssel %s...)" % (a.version, a.out, rl.public_key_hex(seed)[:16]),
              file=sys.stderr)
    else:
        sys.stdout.write(out)


if __name__ == "__main__":
    main()
