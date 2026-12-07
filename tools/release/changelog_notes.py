#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Liest den Abschnitt einer Version aus CHANGELOG.md (Keep a Changelog).

  python3 tools/release/changelog_notes.py 1.2.3                 # Markdown für den GitHub-Release
  python3 tools/release/changelog_notes.py 1.2.3 --format short  # Kurztext für Manifest und App

Fehlt der Abschnitt, endet das Skript mit Exit-Code 1 – außer mit --fallback-unreleased, dann
wird „[Unreleased]“ verwendet (für Probeläufe auf Pull-Requests).
"""
import argparse
import os
import re
import sys

HEADING = re.compile(r"^##\s+\[?([^\]\s]+)\]?")
LINK_DEF = re.compile(r"^\[[^\]]+\]:\s*\S+")


def extract(text, version):
    """Inhalt unter „## [version] …“ bis zur nächsten ##-Überschrift, ohne Rand-Leerzeilen.
    Gibt None zurück, wenn es den Abschnitt nicht gibt."""
    lines = text.splitlines()
    start = None
    for i, line in enumerate(lines):
        m = HEADING.match(line)
        if m and m.group(1).lstrip("v").lower() == version.lower():
            start = i + 1
            break
    if start is None:
        return None
    body = []
    for line in lines[start:]:
        if line.startswith("## ") or LINK_DEF.match(line):
            break
        body.append(line.rstrip())
    return "\n".join(body).strip("\n")


def _plain(text):
    text = re.sub(r"\[([^\]]+)\]\([^)]*\)", r"\1", text)  # Links → Text
    text = re.sub(r"[*`]", "", text)
    return re.sub(r"\s+", " ", text).strip()


def short(markdown, max_length=280):
    """Einzeiliger Kurztext: Stichpunkte der obersten Ebene, mit „; “ verbunden."""
    items = []
    intro = []
    current = None
    for line in markdown.splitlines():
        if re.match(r"^[-*]\s+", line):
            current = [re.sub(r"^[-*]\s+", "", line)]
            items.append(current)
        elif re.match(r"^\s+[-*]\s+", line) or line.startswith("#"):
            current = None  # Unterpunkte und Zwischenüberschriften weglassen
        elif line.strip() and current is not None and line.startswith(" "):
            current.append(line.strip())
        elif line.strip() and not items:
            intro.append(line.strip())
        else:
            current = None
    parts = [_plain(" ".join(i)).rstrip(".:") for i in items] or [_plain(" ".join(intro))]
    text = "; ".join(p for p in parts if p)
    if len(text) > max_length:
        cut = text[: max_length - 1]
        if " " in cut:
            cut = cut[: cut.rfind(" ")]
        text = cut.rstrip(" ;,") + "…"
    return text


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("version", help="X.Y.Z (ein führendes v wird ignoriert)")
    p.add_argument("--changelog", default=os.path.join(
        os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "CHANGELOG.md"))
    p.add_argument("--format", choices=("markdown", "short"), default="markdown")
    p.add_argument("--max-length", type=int, default=280)
    p.add_argument("--fallback-unreleased", action="store_true")
    p.add_argument("--out")
    a = p.parse_args(argv)

    with open(a.changelog, "r", encoding="utf-8") as f:
        text = f.read()
    version = a.version.lstrip("v")
    section = extract(text, version)
    if section is None and a.fallback_unreleased:
        section = extract(text, "Unreleased")
    if not section:
        print("changelog_notes: kein Abschnitt \"## [%s]\" in %s" % (version, a.changelog), file=sys.stderr)
        return 1

    out = short(section, a.max_length) if a.format == "short" else section
    if a.out:
        with open(a.out, "w", encoding="utf-8", newline="\n") as f:
            f.write(out + "\n")
    else:
        print(out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
