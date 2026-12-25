// SPDX-License-Identifier: GPL-3.0-or-later
#include "wake.h"

namespace since {

WakeKeys selectWakeKeys(const WakeKeysInputs& in) {
  WakeKeys r;
  // Erst während des Zyklus gedrückte Tasten bleiben scharf: das ist ein echter Tastendruck.
  r.stuck = in.keys & in.low & (in.heldAtStart | in.stuckBefore);
  r.wake = in.keys & ~r.stuck;
  return r;
}

}  // namespace since
