// SPDX-License-Identifier: GPL-3.0-or-later
// Boot-Wächter: Hardware-Anbindung der Logik aus since_core/boot.h.
//
// - Neue Firmware gilt nach dem Update als unbestätigt (status.diag.pendingVerify) und
//   bestätigt sich nach dem ersten vollständigen Weckzyklus (Display gezeichnet, gleich danach
//   Alarm + Deep Sleep). Nach 3 unbestätigten Starts schaltet der Wächter auf die vorherige
//   OTA-Partition zurück (status.diag.rolledBack). Vertrag: docs/update-protocol.md.
// - Absturzschleifen (Panic/Watchdog) einer bestätigten Firmware: ab dem 3. Absturz in Folge
//   1 h Deep Sleep vor jedem neuen Versuch (docs/power.md, „Fehlerfälle“).
// - Zwei Ebenen: Stürzt ein neues Bild schon vor setup() ab, schaltet der ESP-IDF-Bootloader
//   selbst zurück (CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE ist in den Arduino-Libs gesetzt).
//   Erreicht es setup(), markiert bootGuardOnStart() es für ESP-IDF als gültig, und ab da
//   zählt der Software-Wächter die 3 Starts.
//
// NVS (Namespace "since"), nur bei Zustandswechseln geschrieben, nie im Normalbetrieb:
//   bgPend   u8   1 = installiertes Bild noch nicht bestätigt
//   bgTries  u8   Starts des unbestätigten Bildes
//   bgSlot   str  Partition des unbestätigten Bildes ("app0"/"app1")
//   bgOkVer  str  Version des zuletzt bestätigten Bildes
//   bgRolled u8   1 = letztes Update wurde zurückgenommen (bis zum nächsten Update)
//   bgFails  u8   Abstürze (Panic/Watchdog/Brownout) in Folge ohne abgeschlossenen Zyklus
// RTC-Speicher (RTC_NOINIT, übersteht Resets und Deep Sleep, nicht Stromverlust):
//   Startzähler für status.diag.bootCount.
#pragma once

#include "api.h"

// Ganz am Anfang von setup() aufrufen, vor allem, was abstürzen kann. Kehrt nicht zurück,
// wenn zurückgeschaltet wird (Neustart) oder eine Absturzschleife pausiert (Deep Sleep).
void bootGuardOnStart();

// Nach einem vollständigen Weckzyklus aufrufen: nach dem Zeichnen, direkt vor dem Deep Sleep.
// displayDrawn: in diesem Zyklus wurde gezeichnet (nur dann bestätigt sich neue Firmware).
void bootGuardCycleCompleted(bool displayDrawn);

// Für den OTA-Code (src/ota_update.cpp): nach erfolgreichem Schreiben und Umschalten der
// Boot-Partition (Update.end(true) bzw. esp_ota_set_boot_partition), direkt vor dem Neustart.
// Markiert das Bild in der neuen Boot-Partition als unbestätigt. Rückgabe false, wenn die
// Boot-Partition nicht umgeschaltet ist oder der NVS nicht schreibbar war. Wird es vergessen,
// erkennt bootGuardOnStart() das neue Bild trotzdem am ESP-IDF-Zustand (Sicherheitsnetz).
bool bootGuardMarkPendingAfterInstall();

// Diagnose für status().diag
since::DiagStatus bootGuardDiag();
