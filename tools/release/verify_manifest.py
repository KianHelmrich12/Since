#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Prüft ein Update-Manifest so, wie es das Gerät tut (docs/update-protocol.md).

  python3 tools/release/verify_manifest.py stable.json --pubkey-hex <64 hex> \\
      [--firmware firmware.bin] [--littlefs littlefs.bin] [--dir DIR] [--expect-version 1.2.3]

Das Manifest darf eine Datei oder eine https-URL sein. --dir sucht die Binaries über den
Dateinamen aus der URL (z. B. firmware-1.2.3.bin); --download lädt sie über die URLs.
Exit-Code 0 = gültig, sonst 1 und der Fehlercode (bad_signature, wrong_product, ...) auf stderr.
"""
import argparse
import json
import os
import sys
import tempfile
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import release_lib as rl  # noqa: E402


def _read(source):
    if source.startswith("https://") or source.startswith("http://"):
        with urllib.request.urlopen(source, timeout=60) as r:
            return r.read()
    with open(source, "rb") as f:
        return f.read()


def check(manifest_bytes, pubkey_hex, product=rl.PRODUCT, files=None, expect_version=None):
    """Gibt das Manifest zurück oder wirft ReleaseError."""
    try:
        manifest = json.loads(manifest_bytes.decode("utf-8"))
    except (UnicodeDecodeError, ValueError) as e:
        raise rl.ReleaseError("bad_manifest", "kein gültiges JSON (%s)" % e)
    rl.verify_manifest(manifest, rl.load_public_key(pubkey_hex), product)
    if expect_version and manifest["version"] != expect_version:
        raise rl.ReleaseError("bad_manifest", "Version %s statt %s" % (manifest["version"], expect_version))
    for name, path in (files or {}).items():
        if path is None:
            continue
        if name not in manifest:
            raise rl.ReleaseError("bad_manifest", "%s nicht im Manifest" % name)
        rl.verify_file(name, manifest[name], path)
    return manifest


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("manifest", help="Datei oder URL")
    p.add_argument("--pubkey-hex", default=os.environ.get("SINCE_UPDATE_PUBKEY_HEX", ""),
                   help="öffentlicher Schlüssel (Standard: SINCE_UPDATE_PUBKEY_HEX)")
    p.add_argument("--product", default=rl.PRODUCT)
    p.add_argument("--firmware")
    p.add_argument("--littlefs")
    p.add_argument("--dir", help="Verzeichnis mit den Binaries (Dateiname wie in der URL)")
    p.add_argument("--download", action="store_true", help="Binaries über die URLs laden und prüfen")
    p.add_argument("--expect-version")
    a = p.parse_args(argv)
    if not a.pubkey_hex:
        print("verify_manifest: --pubkey-hex oder SINCE_UPDATE_PUBKEY_HEX fehlt", file=sys.stderr)
        return 2

    files = {"firmware": a.firmware, "littlefs": a.littlefs}
    try:
        raw = _read(a.manifest)
        manifest = check(raw, a.pubkey_hex, a.product, expect_version=a.expect_version)
        with tempfile.TemporaryDirectory() as tmp:
            for name in ("firmware", "littlefs"):
                if files[name] or name not in manifest:
                    continue
                base = os.path.basename(manifest[name]["url"])
                if a.dir:
                    files[name] = os.path.join(a.dir, base)
                elif a.download:
                    files[name] = os.path.join(tmp, base)
                    with open(files[name], "wb") as f:
                        f.write(_read(manifest[name]["url"]))
            check(raw, a.pubkey_hex, a.product, files, a.expect_version)
    except rl.ReleaseError as e:
        print("UNGÜLTIG %s" % e, file=sys.stderr)
        return 1
    except (ValueError, OSError) as e:
        print("FEHLER %s" % e, file=sys.stderr)
        return 1

    checked = [n for n, v in files.items() if v]
    print("OK %s %s %s%s" % (manifest["product"], manifest["channel"], manifest["version"],
                             " (Dateien geprüft: %s)" % ", ".join(checked) if checked else " (nur Signatur)"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
