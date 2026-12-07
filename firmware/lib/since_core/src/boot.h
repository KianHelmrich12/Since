// SPDX-License-Identifier: GPL-3.0-or-later
// Boot-Wächter (hardwarefrei): Bestätigung neuer Firmware, Rollback nach einem fehlerhaften
// Update, Schutz vor Absturzschleifen und die Diagnosefelder für status.diag.
// Vertrag: docs/update-protocol.md, Abschnitt „Rollback“. Die Hardware-Anbindung (NVS,
// RTC-Speicher, OTA-Partitionen) steckt in src/boot_guard.cpp, der Emulator nutzt dieselbe
// Logik in emu/emu_device.cpp.
//
// Ablauf:
//   Update installiert   → onInstalled()        (Bild ist „unbestätigt“)
//   jeder Start          → onBoot()             (Versuche zählen, ggf. Rollback/Pause)
//   Zyklus abgeschlossen → onCycleCompleted()   (bestätigen, Absturzzähler löschen)
//
// „Image“-Kennungen sind undurchsichtige Strings, die ein Firmware-Bild eindeutig benennen.
// Auf dem Gerät: die ersten 8 Byte des ELF-SHA-256 aus dem App-Header (hex), weil sich nur
// diese auch für die *andere* Partition lesen lassen; SINCE_FW_VERSION steht dort nicht.
#pragma once

#include <string>

#include "api.h"

namespace since {

// Grund des letzten Resets, wie ihn status.diag.resetReason meldet
enum class ResetReason { kPowerOn, kDeepSleep, kBrownout, kPanic, kWatchdog, kSoftware, kOther };

// poweron|deepsleep|brownout|panic|watchdog|software|other
const char* resetReasonName(ResetReason r);
// Absturz-artiger Reset: Panic, Watchdog oder Unterspannung
bool isUncleanReset(ResetReason r);

// Starts, die ein unbestätigtes Bild bekommt, bevor zurückgeschaltet wird
constexpr int kMaxBootAttempts = 3;
// Ab so vielen Abstürzen in Folge (ohne abgeschlossenen Zyklus) wird pausiert ...
constexpr int kCrashLoopThreshold = 3;
// ... und zwar so lange (Deep Sleep, Tasten wecken weiterhin)
constexpr long kCrashBackoffS = 3600;

// Dauerhafter Zustand (übersteht Stromverlust; auf dem Gerät im NVS)
struct BootState {
  bool pendingVerify = false;    // installiertes Bild noch nicht bestätigt
  int attempts = 0;              // Starts des unbestätigten Bildes bisher
  std::string pendingSlot;       // Partition, in die das Update geschrieben wurde
  std::string confirmedImage;    // Kennung des zuletzt bestätigten Bildes
  bool rolledBack = false;       // letztes Update wurde zurückgenommen (bis zum nächsten Update)
  int failStreak = 0;            // Abstürze in Folge ohne abgeschlossenen Zyklus
};

bool operator==(const BootState& a, const BootState& b);
inline bool operator!=(const BootState& a, const BootState& b) { return !(a == b); }

// Was über den aktuellen Start bekannt ist
struct BootContext {
  ResetReason reason = ResetReason::kPowerOn;
  std::string runningSlot;      // Partition, aus der gerade gestartet wurde
  std::string runningImage;     // Kennung der laufenden Firmware
  bool previousAvailable = false;  // andere Partition enthält ein startbares Bild
  std::string previousImage;    // Kennung des Bildes in der anderen Partition
  bool volatileValid = false;   // RTC-Speicher gültig (nach Stromverlust nicht)
  int previousBootCount = 0;    // Wert aus dem RTC-Speicher (nur bei volatileValid)
  // Erster Start nach dem Umschalten der Boot-Partition (ESP-IDF-Zustand NEW/PENDING_VERIFY).
  // Fängt Installationen ab, die onInstalled() nicht aufgerufen haben (z. B. Upload im Portal).
  bool newImageBoot = false;
};

enum class BootAction {
  kRun,       // normal weitermachen
  kRollBack,  // auf die vorherige Partition umschalten und neu starten
  kBackoff,   // Absturzschleife: kCrashBackoffS schlafen, ohne den Zyklus zu versuchen
};

struct BootDecision {
  BootAction action = BootAction::kRun;
  BootState next;               // zu speichernder Zustand (vor einem Neustart!)
  bool persist = false;         // next unterscheidet sich vom gelesenen Zustand
  bool attemptCounted = false;  // Start eines unbestätigten Bildes wurde gezählt
  bool rollbackUnavailable = false;  // Rollback fällig, aber keine Vorversion: bleiben
  int bootCount = 0;            // neuer Wert für den RTC-Speicher
  DiagStatus diag;
};

// Entscheidung am Anfang jedes Starts. Bei kRollBack zuerst umschalten, dann next speichern
// und neu starten (fällt der Strom dazwischen aus, erkennt der nächste Start den Rollback an
// der Partition). Scheitert das Umschalten, onBoot mit previousAvailable = false wiederholen.
BootDecision onBoot(const BootState& s, const BootContext& ctx);

struct CycleDecision {
  bool markValid = false;  // unbestätigtes Bild ist jetzt bestätigt
  BootState next;
  bool persist = false;
};

// Ein Weckzyklus ist bis zum Schlafengehen durchgelaufen. displayDrawn: das Bild wurde in
// diesem Zyklus gezeichnet. Bestätigt wird nur mit gezeichnetem Display (Vertrag), den
// Absturzzähler löscht jeder abgeschlossene Zyklus.
CycleDecision onCycleCompleted(const BootState& s, const std::string& runningImage,
                               bool displayDrawn);

// Ein Update wurde in slot geschrieben und die Boot-Partition umgeschaltet.
BootState onInstalled(const BootState& s, const std::string& slot);

// status.diag aus Zustand, Reset-Grund und Startzähler
DiagStatus diagFor(const BootState& s, ResetReason reason, int bootCount);

}  // namespace since
