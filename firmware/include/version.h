// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Firmware-Version. Einzige Quelle ist das Git-Tag vX.Y.Z (siehe docs/release.md).
// Beim PlatformIO-Build setzt tools/version.py alle vier Makros für den Code in src/:
//   SINCE_VERSION=1.2.3 (CI) → "1.2.3"; sonst git describe → "1.2.3" oder "1.2.3-dev+<sha>".
// Die Werte unten sind nur der Fallback für Builds ohne das Skript (native Tests, Emulator).
#ifndef SINCE_FW_VERSION
#define SINCE_FW_VERSION "0.0.0-dev"
#define SINCE_FW_VERSION_MAJOR 0
#define SINCE_FW_VERSION_MINOR 0
#define SINCE_FW_VERSION_PATCH 0
#elif !defined(SINCE_FW_VERSION_MAJOR) || !defined(SINCE_FW_VERSION_MINOR) || \
    !defined(SINCE_FW_VERSION_PATCH)
#error "SINCE_FW_VERSION gesetzt, aber nicht SINCE_FW_VERSION_MAJOR/_MINOR/_PATCH (tools/version.py)"
#endif
