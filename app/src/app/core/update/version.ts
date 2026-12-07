// SPDX-License-Identifier: GPL-3.0-or-later
// Versionsnummern nach docs/update-protocol.md: SemVer MAJOR.MINOR.PATCH mit optionalem
// "-pre"-Suffix, lokale Builds heißen "X.Y.Z-dev+<commit>".

export interface SemVer {
  major: number;
  minor: number;
  patch: number;
  /** Pre-Release-Teil ohne "-", leer = Release */
  pre: string;
}

const SEMVER = /^v?(\d+)\.(\d+)\.(\d+)(?:-([0-9A-Za-z.-]+))?(?:\+[0-9A-Za-z.-]+)?$/;

export function parseSemver(text: string): SemVer | null {
  const m = SEMVER.exec(text.trim());
  if (!m) return null;
  return { major: +m[1], minor: +m[2], patch: +m[3], pre: m[4] ?? '' };
}

/** < 0, wenn a älter ist als b. Pre-Release ist kleiner als dieselbe Version ohne Suffix. */
export function compareSemver(a: string, b: string): number {
  const x = parseSemver(a);
  const y = parseSemver(b);
  if (!x || !y) return 0;
  const d = x.major - y.major || x.minor - y.minor || x.patch - y.patch;
  if (d !== 0) return d;
  if (x.pre === y.pre) return 0;
  if (x.pre === '') return 1;
  if (y.pre === '') return -1;
  return x.pre < y.pre ? -1 : 1;
}

/** versionCode = MAJOR·10000 + MINOR·100 + PATCH (wie die APK); null bei ungültiger Version. */
export function versionCode(text: string): number | null {
  const v = parseSemver(text);
  if (!v || v.minor > 99 || v.patch > 99) return null;
  return v.major * 10000 + v.minor * 100 + v.patch;
}
