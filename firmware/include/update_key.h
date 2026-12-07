// SPDX-License-Identifier: GPL-3.0-or-later
// Öffentlicher Schlüssel und Quelle für Firmware-Updates (docs/update-protocol.md).
//
// Schlüssel, in dieser Reihenfolge:
//   1. -DSINCE_UPDATE_PUBKEY_HEX=\"<64 hex>\"           (z. B. über PLATFORMIO_BUILD_FLAGS)
//   2. Umgebungsvariable SINCE_UPDATE_PUBKEY_HEX beim Bauen (platformio.ini reicht sie als
//      SINCE_UPDATE_PUBKEY_HEX_SYSENV durch; leer = nicht gesetzt)
//   3. sonst der TEST-Schlüssel unten.
//
// !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
// !!  Der Default ist der TEST-Schlüssel aus shared/fixtures/update/test_key.json. Sein Seed   !!
// !!  ist öffentlich: JEDER kann damit Manifeste signieren. Release-Builds MÜSSEN den echten   !!
// !!  öffentlichen Schlüssel (passend zum GitHub-Secret UPDATE_SIGNING_KEY) setzen.           !!
// !!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
#pragma once

#include <cstddef>
#include <cstdint>

#define SINCE_UPDATE_TEST_PUBKEY_HEX "724fdf402932ba1fa755fff221f7cdc54eaa099416287edd49cbd11df0feeaf8"

#ifndef SINCE_UPDATE_BASE_URL
#define SINCE_UPDATE_BASE_URL "https://kianhelmrich12.github.io/Since/update"
#endif

#ifndef SINCE_UPDATE_CHANNEL
#define SINCE_UPDATE_CHANNEL "stable"
#endif

namespace update_key {

struct Key {
  uint8_t bytes[32];
};

constexpr int nibble(char c) {
  return (c >= '0' && c <= '9')   ? c - '0'
         : (c >= 'a' && c <= 'f') ? c - 'a' + 10
         : (c >= 'A' && c <= 'F') ? c - 'A' + 10
                                  : -1;
}

constexpr size_t length(const char* s) { return *s == '\0' ? 0 : 1 + length(s + 1); }

constexpr bool validHex(const char* s) {
  if (length(s) != 64) return false;
  for (size_t i = 0; i < 64; ++i)
    if (nibble(s[i]) < 0) return false;
  return true;
}

constexpr bool sameHex(const char* a, const char* b) {
  for (size_t i = 0; i < 64; ++i)
    if (nibble(a[i]) != nibble(b[i])) return false;
  return true;
}

constexpr Key parse(const char* s) {
  Key k{};
  for (size_t i = 0; i < 32; ++i)
    k.bytes[i] = static_cast<uint8_t>((nibble(s[2 * i]) << 4) | nibble(s[2 * i + 1]));
  return k;
}

#if defined(SINCE_UPDATE_PUBKEY_HEX)
constexpr const char* kHex = SINCE_UPDATE_PUBKEY_HEX;
#elif defined(SINCE_UPDATE_PUBKEY_HEX_SYSENV)
constexpr const char* kHex = length(SINCE_UPDATE_PUBKEY_HEX_SYSENV) > 0 ? SINCE_UPDATE_PUBKEY_HEX_SYSENV
                                                                       : SINCE_UPDATE_TEST_PUBKEY_HEX;
#else
constexpr const char* kHex = SINCE_UPDATE_TEST_PUBKEY_HEX;
#endif

static_assert(validHex(kHex), "Update-Schlüssel: genau 64 Hex-Zeichen erwartet");

constexpr Key kPublicKey = parse(kHex);
// true, solange der öffentlich bekannte TEST-Schlüssel eingebaut ist
constexpr bool kIsTestKey = sameHex(kHex, SINCE_UPDATE_TEST_PUBKEY_HEX);

}  // namespace update_key
