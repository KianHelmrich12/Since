// SPDX-License-Identifier: GPL-3.0-or-later
// Entscheidungslogik eines Weck-Zyklus (ohne Hardware). Wird von der Firmware (src/main.cpp)
// und vom Geräte-Emulator (tools/sim) identisch verwendet.
#pragma once

#include <cstdint>

#include "battery.h"
#include "civil.h"
#include "config.h"
#include "refresh.h"
#include "screen.h"
#include "temperature.h"

namespace since {

struct CycleInputs {
  Config config;
  Epoch nowUtc = 0;             // 0 = RTC nicht lesbar
  bool rtcLostPower = false;
  int batteryMv = 0;
  BatteryLevel previousLevel = BatteryLevel::kOk;
  bool brownout = false;        // Reset-Grund Unterspannung
  bool forceRedraw = false;     // Einschalten, Taste 2, nach Setup
  uint32_t lastFingerprint = 0;
  // --- Temperatur (temperature.h)
  Temperature temperature;          // DS3231, einmal pro Aufwachen gelesen
  bool temperatureBlocked = false;  // Ergebnis des vorigen Zyklus (für die Hysterese)
  // --- Teil-Refresh (refresh.h) --------------------------------------------------------
  RefreshState refresh;         // Panelzustand nach dem letzten Zeichnen (RTC-Speicher)
  LayoutFn layout = nullptr;    // render::layout; nullptr = Fenster ist der ganze Bildschirm
  // --- Ende Teil-Refresh
};

struct CycleResult {
  BatteryLevel level = BatteryLevel::kOk;
  bool draw = false;
  ScreenModel model;
  uint32_t fingerprint = 0;  // nach dem Zyklus zu merken (unverändert, wenn nicht gezeichnet)
  Epoch nextWakeUtc = 0;
  // --- Temperatur: true = Display außerhalb des Betriebsbereichs, nicht gezeichnet (altes
  // Bild bleibt), nächster Versuch spätestens in kDisplayTempRetryS. Zu merken für den nächsten
  // Zyklus (CycleInputs::temperatureBlocked).
  bool temperatureBlocked = false;
  // --- Teil-Refresh (refresh.h): nur gültig, wenn draw ----------------------------------
  RefreshDecision refresh;      // FULL oder PARTIAL + Fenster
  RefreshState refreshState;    // nach dem Zyklus zu merken (unverändert, wenn nicht gezeichnet)
  // --- Ende Teil-Refresh
};

CycleResult runCycle(const CycleInputs& in);

}  // namespace since
