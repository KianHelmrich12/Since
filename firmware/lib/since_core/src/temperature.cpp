// SPDX-License-Identifier: GPL-3.0-or-later
#include "temperature.h"

#include "battery.h"

namespace since {

bool displayTemperatureBlocked(const Temperature& t, bool wasBlocked) {
  if (!t.known) return false;
  if (wasBlocked) {
    return t.celsius < kDisplayMinC + kDisplayHysteresisC ||
           t.celsius > kDisplayMaxC - kDisplayHysteresisC;
  }
  return t.celsius < kDisplayMinC || t.celsius > kDisplayMaxC;
}

bool partialRefreshAllowed(const Temperature& t) {
  return !t.known || t.celsius >= kPartialRefreshMinC;
}

int batteryCompensatedMv(int millivolts, const Temperature& t) {
  if (!t.known || millivolts < kBatteryAbsentMv || t.celsius >= kBatteryTempCompBelowC) {
    return millivolts;
  }
  const float below = kBatteryTempCompBelowC - t.celsius;
  const float add = below * static_cast<float>(kBatteryTempCompMvPerC);
  const int addMv = add >= static_cast<float>(kBatteryTempCompMaxMv) ? kBatteryTempCompMaxMv
                                                                      : static_cast<int>(add);
  return millivolts + addMv;
}

}  // namespace since
