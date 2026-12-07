# SPDX-License-Identifier: GPL-3.0-or-later
# PlatformIO pre-Skript: setzt die Firmware-Version für den Code in src/.
#   1. Umgebungsvariable SINCE_VERSION (CI, aus dem Git-Tag), muss SemVer sein
#   2. git describe --tags --match 'v*'  → "X.Y.Z" (genau auf dem Tag) oder "X.Y.Z-dev+<sha>"
#   3. ohne Tag                          → "0.0.0-dev+<sha>" (ohne Git: "0.0.0-dev")
# Ungespeicherte Änderungen hängen ".dirty" an die Build-Metadaten an.
# Ergebnis: -DSINCE_FW_VERSION="…" und SINCE_FW_VERSION_MAJOR/_MINOR/_PATCH.
# Läuft auch eigenständig und gibt dann nur die Version aus: python3 tools/version.py
import os
import re
import subprocess
import sys

# SemVer 2.0.0 (semver.org), ohne führende Nullen
SEMVER = re.compile(
    r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)"
    r"(?:-((?:0|[1-9]\d*|\d*[a-zA-Z-][0-9a-zA-Z-]*)(?:\.(?:0|[1-9]\d*|\d*[a-zA-Z-][0-9a-zA-Z-]*))*))?"
    r"(?:\+([0-9a-zA-Z-]+(?:\.[0-9a-zA-Z-]+)*))?$"
)


def _git(project_dir, *args):
    try:
        out = subprocess.run(["git", *args], cwd=project_dir, capture_output=True, text=True, check=True)
    except (OSError, subprocess.CalledProcessError):
        return None
    return out.stdout.strip()


def from_git(project_dir):
    sha = _git(project_dir, "rev-parse", "--short=7", "HEAD")
    if not sha:
        return "0.0.0-dev"
    dirty = ".dirty" if _git(project_dir, "status", "--porcelain", "--untracked-files=no") else ""
    desc = _git(project_dir, "describe", "--tags", "--match", "v*", "--long")
    if desc and desc.count("-") >= 2:
        # v<semver>-<Commits seit Tag>-g<sha>
        tag, ahead, _ = desc.rsplit("-", 2)
        m = SEMVER.match(tag[1:])
        if m and ahead.isdigit():
            if int(ahead) == 0 and not dirty:
                return tag[1:]
            return "%s.%s.%s-dev+%s%s" % (m.group(1), m.group(2), m.group(3), sha, dirty)
    return "0.0.0-dev+%s%s" % (sha, dirty)


def resolve(project_dir):
    version = os.environ.get("SINCE_VERSION", "").strip()
    if version:
        if version.startswith("v"):
            version = version[1:]
        if not SEMVER.match(version):
            sys.exit("version.py: SINCE_VERSION=%r ist keine SemVer-Version (X.Y.Z[-pre][+build])" % version)
        return version
    return from_git(project_dir)


def _apply(env):
    version = resolve(env.subst("$PROJECT_DIR"))
    major, minor, patch = (int(x) for x in SEMVER.match(version).groups()[:3])
    print("since: Firmware-Version %s" % version)
    cppdefines = [
        ("SINCE_FW_VERSION", env.StringifyMacro(version)),
        ("SINCE_FW_VERSION_MAJOR", major),
        ("SINCE_FW_VERSION_MINOR", minor),
        ("SINCE_FW_VERSION_PATCH", patch),
    ]
    src_dir = os.path.normcase(os.path.abspath(env.subst("$PROJECT_SRC_DIR"))) + os.sep

    # Nur Objekte aus src/ bekommen die Version. So baut ein neuer Commit nicht jedes Mal
    # Framework und Bibliotheken neu.
    def middleware(env, node):
        path = os.path.normcase(os.path.abspath(node.srcnode().get_abspath()))
        if not path.startswith(src_dir):
            return node
        return env.Object(node, CPPDEFINES=list(env.get("CPPDEFINES", [])) + cppdefines)

    env.AddBuildMiddleware(middleware)


if __name__ == "__main__":
    print(resolve(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
else:
    try:
        Import("env")  # noqa: F821 – von PlatformIO/SCons bereitgestellt
    except NameError:
        pass  # als normales Modul importiert (tools/release/test_release.py)
    else:
        _apply(env)  # noqa: F821
