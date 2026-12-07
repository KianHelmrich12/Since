# SPDX-License-Identifier: GPL-3.0-or-later
"""Fasst Host-Tests und Firmware-Größe für die CI zusammen und prüft ein Größenbudget.

Liest die Ausgaben von `pio test -e native` und `pio run -e ee04`, schreibt eine
Markdown-Tabelle (Job-Zusammenfassung) und meldet Überschreitungen als GitHub-Annotation.
Exit-Code 1, wenn ein Fail-Limit überschritten ist oder Werte fehlen.
"""
import argparse
import re
import sys

USAGE = re.compile(r"^(RAM|Flash):\s*\[.*?\]\s*([\d.]+)%\s*\(used (\d+) bytes from (\d+) bytes\)", re.M)
TESTS = re.compile(r"(\d+) test cases: (?:(\d+) failed, )?(\d+) succeeded")


def parse(test_log, build_log):
    usage = {m.group(1): (float(m.group(2)), int(m.group(3)), int(m.group(4))) for m in USAGE.finditer(build_log)}
    t = TESTS.search(test_log)
    tests = None if t is None else (int(t.group(1)), int(t.group(2) or 0), int(t.group(3)))
    return usage, tests


def evaluate(usage, tests, flash_warn, flash_fail, ram_fail):
    """Gibt (Markdown, Warnungen, Fehler) zurück."""
    warnings, errors = [], []
    md = ["### Firmware", "", "| Kennzahl | Wert |", "|---|---|"]
    if tests is None:
        errors.append("Testergebnis nicht gefunden")
    else:
        total, failed, ok = tests
        md.append("| Host-Tests | %d/%d bestanden |" % (ok, total))
        if failed:
            errors.append("%d Host-Tests fehlgeschlagen" % failed)
    for name, fail in (("Flash", flash_fail), ("RAM", ram_fail)):
        if name not in usage:
            errors.append("%s-Nutzung nicht gefunden" % name)
            continue
        pct, used, total = usage[name]
        md.append("| %s | %.1f %% (%s von %s Bytes) |" % (name, pct, format(used, ","), format(total, ",")))
        if pct > fail:
            errors.append("%s %.1f %% über dem Limit von %d %%" % (name, pct, fail))
        elif name == "Flash" and pct > flash_warn:
            warnings.append("Flash %.1f %% über der Warnschwelle von %d %%" % (pct, flash_warn))
    md.append("")
    return "\n".join(md), warnings, errors


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--tests", required=True)
    ap.add_argument("--build", required=True)
    ap.add_argument("--flash-warn", type=int, default=70)
    ap.add_argument("--flash-fail", type=int, default=90)
    ap.add_argument("--ram-fail", type=int, default=80)
    ap.add_argument("--summary-file")
    a = ap.parse_args(argv)
    with open(a.tests, encoding="utf-8", errors="replace") as f:
        test_log = f.read()
    with open(a.build, encoding="utf-8", errors="replace") as f:
        build_log = f.read()
    md, warnings, errors = evaluate(*parse(test_log, build_log), a.flash_warn, a.flash_fail, a.ram_fail)
    if a.summary_file:
        with open(a.summary_file, "a", encoding="utf-8") as f:
            f.write(md + "\n")
    print(md)
    for w in warnings:
        print("::warning title=Größenbudget::" + w)
    for e in errors:
        print("::error title=Größenbudget::" + e)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
