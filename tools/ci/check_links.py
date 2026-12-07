#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check relative links in Markdown files (no network).

Checks every inline link/image `[text](target)` and reference definition
`[label]: target` whose target is a relative path: the file or directory must
exist. External links (http, https, mailto, ...) and pure anchors (#...) are
skipped; anchors after a path are ignored. Code blocks and inline code are
not scanned.

Usage: python3 tools/ci/check_links.py [FILE_OR_DIR ...]   (default: repo root)
Exit code 1 if a link is broken.
"""
from __future__ import annotations

import os
import re
import subprocess
import sys
from pathlib import Path
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parents[2]
SKIP_DIRS = {".git", "node_modules", ".pio", ".angular", "build", "dist", ".claude", "__pycache__"}

FENCE = re.compile(r"^\s{0,3}(`{3,}|~{3,})")
INLINE_CODE = re.compile(r"(`+)(?:(?!\1).)+?\1")
# [text](target "title") and ![alt](target); target may be wrapped in <...>
INLINE_LINK = re.compile(r"!?\[(?:[^\[\]]|\[[^\]]*\])*\]\(\s*(<[^>]*>|[^)\s]+)(?:\s+[\"'(][^)]*)?\)")
REF_DEF = re.compile(r"^\s{0,3}\[[^\]]+\]:\s*(<[^>]*>|\S+)")
SCHEME = re.compile(r"^[a-zA-Z][a-zA-Z0-9+.-]*:")


def markdown_files(args: list[str]) -> list[Path]:
    if args:
        out: list[Path] = []
        for a in args:
            p = Path(a)
            out.extend(sorted(p.rglob("*.md")) if p.is_dir() else [p])
        return out
    try:
        res = subprocess.run(
            ["git", "ls-files", "--cached", "--others", "--exclude-standard", "*.md"],
            cwd=ROOT, capture_output=True, text=True, check=True,
        )
        return [ROOT / line for line in res.stdout.splitlines() if line]
    except (OSError, subprocess.CalledProcessError):
        files = []
        for dirpath, dirnames, filenames in os.walk(ROOT):
            dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
            files.extend(Path(dirpath) / f for f in filenames if f.endswith(".md"))
        return sorted(files)


def links(text: str):
    fence = None
    for lineno, line in enumerate(text.splitlines(), 1):
        m = FENCE.match(line)
        if m:
            marker = m.group(1)
            if fence is None:
                fence = marker[0]
            elif marker[0] == fence:
                fence = None
            continue
        if fence is not None:
            continue
        line = INLINE_CODE.sub("", line)
        for m in INLINE_LINK.finditer(line):
            yield lineno, m.group(1)
        m = REF_DEF.match(line)
        if m:
            yield lineno, m.group(1)


def check(path: Path) -> list[str]:
    errors = []
    text = path.read_text(encoding="utf-8")
    for lineno, target in links(text):
        target = target.strip("<>")
        if not target or target.startswith("#") or SCHEME.match(target) or target.startswith("//"):
            continue
        rel = unquote(target.split("#", 1)[0].split("?", 1)[0])
        if not rel:
            continue
        base = ROOT if rel.startswith("/") else path.parent
        if not (base / rel.lstrip("/")).exists():
            try:
                shown = path.relative_to(ROOT)
            except ValueError:
                shown = path
            errors.append(f"{shown}:{lineno}: broken link -> {target}")
    return errors


def main(argv: list[str]) -> int:
    files = markdown_files(argv)
    errors = [e for f in files if f.exists() for e in check(f)]
    for e in errors:
        print(e)
    print(f"{len(files)} Markdown files checked, {len(errors)} broken relative links.")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
