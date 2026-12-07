#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Erzeugt app/latest.json für den Update-Hinweis der App (docs/update-protocol.md).

  python3 tools/release/make_app_latest.py --version 1.2.3 --apk dist/since-1.2.3.apk \\
      --repo KianHelmrich12/Since --notes-file notes.txt --out site/app/latest.json
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import release_lib as rl  # noqa: E402


def build(version, apk_path, apk_url, notes=""):
    return {
        "versionName": version,
        "versionCode": rl.version_code(version),
        "apkUrl": apk_url,
        "sha256": rl.sha256_file(apk_path),
        "notes": notes or "",
    }


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--version", required=True)
    p.add_argument("--apk", required=True, help="Pfad zur APK")
    url = p.add_mutually_exclusive_group(required=True)
    url.add_argument("--apk-url", help="vollständige Download-URL")
    url.add_argument("--repo", help="owner/name; URL wird zum Release-Asset since-<ver>.apk")
    notes = p.add_mutually_exclusive_group()
    notes.add_argument("--notes", default="")
    notes.add_argument("--notes-file")
    p.add_argument("--out", help="Ausgabedatei (Standard: stdout)")
    a = p.parse_args(argv)

    try:
        if not rl.is_release_version(a.version):
            raise ValueError("--version %r ist keine SemVer-Version X.Y.Z[-pre]" % a.version)
        apk_url = a.apk_url or "https://github.com/%s/releases/download/v%s/since-%s.apk" % (
            a.repo, a.version, a.version)
        text = a.notes
        if a.notes_file:
            with open(a.notes_file, "r", encoding="utf-8") as f:
                text = f.read().strip()
        data = build(a.version, a.apk, apk_url, text)
    except (ValueError, OSError) as e:
        print("make_app_latest: %s" % e, file=sys.stderr)
        return 1

    out = rl.dump_json(data)
    if a.out:
        os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write(out)
    else:
        sys.stdout.write(out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
