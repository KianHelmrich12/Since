#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Erzeugt den Ed25519-Signierschlüssel für Update-Manifeste.

  python3 tools/release/keygen.py
      Gibt den geheimen Seed (Base64, für das Secret UPDATE_SIGNING_KEY) und den öffentlichen
      Schlüssel (Hex, für die Variable SINCE_UPDATE_PUBKEY_HEX) aus. Nichts wird gespeichert.
  UPDATE_SIGNING_KEY=... python3 tools/release/keygen.py --public
      Leitet nur den öffentlichen Schlüssel aus dem Secret ab (für die CI-Prüfung).

Den Seed nie ins Repo schreiben; direkt in GitHub einfügen und zusätzlich offline
(Passwortmanager) sichern.
"""
import argparse
import base64
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import release_lib as rl  # noqa: E402


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--public", action="store_true",
                   help="nur den öffentlichen Schlüssel aus UPDATE_SIGNING_KEY (oder --key-file) ausgeben")
    p.add_argument("--key-file", help="mit --public: Datei mit Base64-Seed oder test_key.json")
    a = p.parse_args(argv)

    if a.public:
        try:
            seed = rl.load_seed(args_key_file=a.key_file)
        except (ValueError, KeyError, OSError) as e:
            print("keygen: %s" % e, file=sys.stderr)
            return 1
        print(rl.public_key_hex(seed))
        return 0

    seed = os.urandom(32)
    print("Geheimer Seed - als GitHub-Secret UPDATE_SIGNING_KEY speichern, NICHT ins Repo:")
    print("  " + base64.b64encode(seed).decode("ascii"))
    print()
    print("Öffentlicher Schlüssel - als GitHub-Variable SINCE_UPDATE_PUBKEY_HEX speichern:")
    print("  " + rl.public_key_hex(seed))
    return 0


if __name__ == "__main__":
    sys.exit(main())
