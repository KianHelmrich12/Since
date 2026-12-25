// SPDX-License-Identifier: GPL-3.0-or-later
// Firmware-Update über WLAN (docs/update-protocol.md): Manifest laden und prüfen (since_core),
// Firmware und ggf. LittleFS streamen, SHA-256 und Größe prüfen, Boot-Partition umschalten.
// Läuft als eigener FreeRTOS-Task; den Zustand liest man über status().
#pragma once

#include <string>

#include "api.h"
#include "config.h"

namespace ota {

// Asynchron starten. Rückgabe: "" = gestartet, sonst Fehlercode (busy, no_wifi, low_battery,
// temperature).
// Im Setup-Modus (Soft-AP aktiv) läuft das WLAN als AP+STA, damit das Portal erreichbar bleibt.
std::string startCheck(const since::Config& cfg);
std::string startInstall(const since::Config& cfg, int batteryMv);

// Blockierend für den automatischen Lauf beim wöchentlichen NTP-Sync (kein Setup-Modus):
// prüfen und, falls eine neuere Version da ist, installieren. true = Neustart nötig.
bool runAutomatic(const since::Config& cfg, int batteryMv);

since::UpdateStatus status();
bool busy();
// Vor jedem Überschreiben von LittleFS aufrufen: Der gemerkte Hash gilt dann nicht mehr, das
// nächste Update lädt das Image neu (auch nach Abbruch oder manuellem Upload).
void forgetFsImage();
bool restartRequested();  // Update fertig installiert (state "done")

}  // namespace ota
