# SPDX-License-Identifier: GPL-3.0-or-later
"""Ermittelt, welche Bereiche eine Änderung berührt (für die CI-Jobauswahl).

Umgebung: EVENT (github.event_name), BASE_SHA (PR-Basis bzw. github.event.before).
Schreibt firmware=true|false und app=true|false nach $GITHUB_OUTPUT (oder stdout).
Im Zweifel (manueller Lauf, unbekannte Basis, git-Fehler) laufen alle Bereiche.
"""
import fnmatch
import os
import subprocess
import sys

AREAS = {
    "firmware": ["firmware/*", "shared/*", "tools/ci/*", ".github/workflows/ci.yml"],
    "app": ["app/*", "shared/*", ".github/workflows/ci.yml"],
}


def areas_for(files):
    return {name: any(fnmatch.fnmatch(f, p) for f in files for p in pats) for name, pats in AREAS.items()}


def changed_files(base):
    if not base or set(base) == {"0"}:
        return None
    try:
        out = subprocess.run(["git", "diff", "--name-only", base + "...HEAD"], check=True,
                             capture_output=True, text=True).stdout
    except (subprocess.CalledProcessError, FileNotFoundError):
        return None
    return [line for line in out.splitlines() if line]


def main():
    event = os.environ.get("EVENT", "")
    files = changed_files(os.environ.get("BASE_SHA", "")) if event in ("pull_request", "push") else None
    result = areas_for(files) if files is not None else {name: True for name in AREAS}
    lines = ["%s=%s" % (k, "true" if v else "false") for k, v in result.items()]
    target = os.environ.get("GITHUB_OUTPUT")
    if target:
        with open(target, "a", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
    print("\n".join(lines))
    if files is not None:
        print("%d geänderte Dateien" % len(files), file=sys.stderr)


if __name__ == "__main__":
    main()
