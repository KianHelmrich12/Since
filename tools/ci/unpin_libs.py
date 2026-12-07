# SPDX-License-Identifier: GPL-3.0-or-later
"""Entfernt die exakten Versions-Pins aus den lib_deps einer platformio.ini.

Für den wöchentlichen Upstream-Canary: baut mit den jeweils neuesten Bibliotheksversionen,
um Brüche (wie Adafruit GFX 2.0.0) zu erkennen, bevor ein Upgrade-PR nötig wird.
Die Plattform (pioarduino) bleibt gepinnt. Nutzung: unpin_libs.py <platformio.ini>
"""
import re
import sys

LIB_LINE = re.compile(r"^(\s+)([A-Za-z0-9_.\-]+/[A-Za-z0-9_. \-]+?)@[^\s;]+(\s*(;.*)?)$")


def unpin(text):
    out, changed = [], []
    for line in text.splitlines(keepends=True):
        body = line.rstrip("\n")
        m = LIB_LINE.match(body)
        if m:
            changed.append(m.group(2))
            body = m.group(1) + m.group(2) + m.group(3)
        out.append(body + ("\n" if line.endswith("\n") else ""))
    return "".join(out), changed


def main(argv):
    path = argv[1]
    with open(path, encoding="utf-8") as f:
        text, changed = unpin(f.read())
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)
    print("Entpinnt: " + ", ".join(changed))
    return 0 if changed else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
