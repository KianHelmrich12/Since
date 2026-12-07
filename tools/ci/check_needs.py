# SPDX-License-Identifier: GPL-3.0-or-later
"""Gate-Job der CI: grün, wenn alle benötigten Jobs erfolgreich oder übersprungen sind.

Liest toJSON(needs) aus der Umgebungsvariable RESULTS. Bewusst kompatibel mit älteren
Python-Versionen des Runners (keine f-Strings mit Escapes).
"""
import json
import os
import sys

OK = ("success", "skipped")


def failed_jobs(needs):
    return {name: info.get("result") for name, info in needs.items() if info.get("result") not in OK}


def main():
    needs = json.loads(os.environ.get("RESULTS") or "{}")
    for name, info in sorted(needs.items()):
        print("%s: %s" % (name, info.get("result")))
    bad = failed_jobs(needs)
    if bad:
        print("Fehlgeschlagen: " + ", ".join("%s=%s" % kv for kv in sorted(bad.items())))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
