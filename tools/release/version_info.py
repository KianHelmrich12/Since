#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Prüft eine Release-Version (Tag vX.Y.Z oder X.Y.Z[-pre]) und leitet die Kennzahlen ab.

  python3 tools/release/version_info.py v1.2.3
      version=1.2.3
      version_code=10203
      prerelease=false

Mit --github-output werden die Zeilen zusätzlich an $GITHUB_OUTPUT angehängt.
Build-Metadaten (+…) sind in Release-Tags nicht erlaubt, MINOR und PATCH müssen < 100 sein.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import release_lib as rl  # noqa: E402


def info(tag):
    version = tag[1:] if tag.startswith("v") else tag
    if not rl.is_release_version(version):
        raise ValueError("%r ist keine Release-Version vX.Y.Z[-pre] (SemVer, ohne +Build)" % tag)
    _, _, _, pre = rl.parse_version(version)
    return {
        "version": version,
        "version_code": str(rl.version_code(version)),
        "prerelease": "true" if pre else "false",
    }


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("tag")
    p.add_argument("--github-output", action="store_true")
    a = p.parse_args(argv)
    try:
        values = info(a.tag)
    except ValueError as e:
        print("version_info: %s" % e, file=sys.stderr)
        return 1
    lines = "".join("%s=%s\n" % kv for kv in values.items())
    sys.stdout.write(lines)
    if a.github_output and os.environ.get("GITHUB_OUTPUT"):
        with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as f:
            f.write(lines)
    return 0


if __name__ == "__main__":
    sys.exit(main())
