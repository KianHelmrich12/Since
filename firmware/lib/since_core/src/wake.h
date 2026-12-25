// SPDX-License-Identifier: GPL-3.0-or-later
// Welche Taster dürfen beim Einschlafen als Weckquelle scharf sein?
#pragma once

#include <cstdint>

#include "civil.h"

namespace since {

// Eine Taste, die seit dem Aufwachen durchgehend gedrückt ist, klemmt (Gehäuse, Kurzschluss).
// ext1 weckt bei LOW-Pegel, sie würde das Gerät also sofort wieder wecken, bis der Akku leer ist.
struct WakeKeysInputs {
  uint64_t keys = 0;           // alle Taster (Bitmaske der GPIOs)
  uint64_t low = 0;            // jetzt gedrückt
  uint64_t heldAtStart = 0;    // beim Aufwachen gedrückt bzw. Weckquelle
  uint64_t stuckBefore = 0;    // schon im vorigen Zyklus als klemmend ausgenommen
};

struct WakeKeys {
  uint64_t wake = 0;   // als Weckquelle scharf schalten
  uint64_t stuck = 0;  // ausgenommen; für den nächsten Zyklus merken
};

WakeKeys selectWakeKeys(const WakeKeysInputs& in);

// Solange eine Taste klemmt, stündlich nachsehen, ob sie wieder frei ist.
constexpr Epoch kStuckKeyRetryS = 3600;

}  // namespace since
