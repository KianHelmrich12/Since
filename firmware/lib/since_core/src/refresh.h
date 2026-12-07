// SPDX-License-Identifier: GPL-3.0-or-later
// Refresh-Strategie für das E-Paper: Voll-Refresh (FULL) oder Teil-Refresh (PARTIAL) mit
// Schmutz-Rechteck. Reine Logik ohne Hardware; Gerät (src/main.cpp + src/display.cpp),
// Emulator (firmware/emu) und Zeitraffer-Simulation (tools/sim) nutzen sie identisch.
//
// Hintergrund: Der Teil-Refresh des GDEY075T7 (UC8179, GxEPD2 „fast partial update“) treibt
// nur Pixel, die sich gegenüber dem vorherigen Bild ändern. Er ist kürzer, flackert nicht,
// hinterlässt aber mit jeder Wiederholung etwas Geisterbild (Ghosting). Ein Voll-Refresh
// löscht das Panel einmal komplett durch und setzt das Ghosting zurück.
//
// Regeln (in dieser Reihenfolge, die erste zutreffende gewinnt):
//   FULL, wenn
//    1. der Panelinhalt unbekannt ist (Einschalten, Reset, Zustand im RTC-Speicher ungültig),
//    2. das Neuzeichnen erzwungen wird (Einschalten, Taste 2, nach dem Setup),
//    3. der neue oder der bisherige Bildschirm der Setup-Screen, „Bitte laden“ oder ein
//       Bildschirm mit QR-Code ist (großflächig, bleibt lange stehen bzw. muss scharf sein),
//    4. der Akku kritisch ist (das letzte Bild vor langer Pause soll sauber sein),
//    5. sich die Bildschirmart ändert (z. B. Standard → Meilenstein mit Banner, Layoutwechsel),
//    6. die Uhr unplausibel ist (kein Voll-Refresh bekannt oder Zeit ist zurückgesprungen),
//    7. seit dem letzten Voll-Refresh schon kMaxPartials (12) Teil-Refreshes liefen,
//    8. der letzte Voll-Refresh kMaxFullAgeS (24 h) zurückliegt (mit kFullAgeSlackS Toleranz,
//       damit tägliche Zeichnungen zur gleichen Uhrzeit nicht je nach Sekunde springen),
//    9. nächtliche Pflege: erstes Zeichnen nach kNightlyHour (02:00 Lokalzeit), wenn seit dem
//       letzten Voll-Refresh Teil-Refreshes liefen und dieser vor 02:00 heute lag. So fällt der
//       tägliche Voll-Refresh bevorzugt in die Nacht,
//   10. sich laut Feldvergleich nichts geändert hat (kommt nur bei erzwungenem Zeichnen vor;
//       ein Teil-Refresh ohne Fenster wäre sinnlos).
//   Sonst PARTIAL, begrenzt auf die Bounding-Box aller geänderten Textfelder: jeweils altes
//   und neues Rechteck (alter Text muss gelöscht werden), um kPadding erweitert, in x auf das
//   8-Pixel-Raster des Controllers ausgerichtet und auf den Bildschirm begrenzt.
//
// Die Regeln gelten für jedes Zeichnen. Ohne Textänderung wird nicht extra refresht: Ghosting
// entsteht nur durch Teil-Refreshes, ein stehendes Bild wird nicht schlechter. Ein eigener
// „Pflege“-Voll-Refresh ohne Änderung würde bei täglich einmal zeichnenden Configs jeden Tag
// einen zusätzlichen Refresh kosten (Teil-Refresh am Tag + Voll-Refresh nachts) – mehr Strom
// als vorher. So gilt: Kein Teil-Refresh auf einem Panel, dessen letzter Voll-Refresh 23 h
// oder länger zurückliegt, und nie mehr als 12 Teil-Refreshes in Folge.
//
// Die Feld-Rechtecke kommen aus src/render.cpp (render::layout), der einzigen Quelle des
// Layouts. Ohne Layout-Funktion (tools/sim) ist das Fenster der ganze Bildschirm; die
// FULL/PARTIAL-Entscheidung bleibt dieselbe.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "battery.h"
#include "civil.h"
#include "screen.h"

namespace since {

constexpr int kRefreshWidth = 800;      // Panel 7,5″ 800×480
constexpr int kRefreshHeight = 480;
constexpr int kRefreshAlignX = 8;       // UC8179: RAM-Fenster in x nur in ganzen Bytes
constexpr int kRefreshPadding = 2;      // Sicherheitsrand um geänderte Felder (px)
constexpr int kMaxPartials = 12;        // höchstens so viele Teil-Refreshes zwischen zwei vollen
constexpr Epoch kMaxFullAgeS = 24 * 3600;
constexpr Epoch kFullAgeSlackS = 3600;  // ab 23 h gilt der Voll-Refresh als fällig
constexpr int kNightlyHour = 2;         // bevorzugte Zeit für den täglichen Voll-Refresh (lokal)

enum class RefreshMode : uint8_t { kFull, kPartial };

enum class RefreshReason : uint8_t {
  kPartial,         // Teil-Refresh
  kUnknownContent,  // 1
  kForced,          // 2
  kSpecialScreen,   // 3
  kBatteryCritical, // 4
  kKindChange,      // 5
  kClock,           // 6
  kPartialLimit,    // 7
  kMaxAge,          // 8
  kNightly,         // 9
  kNoChange,        // 10
  kPartialDisallowed,  // allowPartial = false (z. B. Kälte, temperature.h)
};

const char* refreshReasonName(RefreshReason r);

// Halboffenes Rechteck in Panel-Pixeln; w == 0 oder h == 0 bedeutet leer.
struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  bool empty() const { return w <= 0 || h <= 0; }
  bool operator==(const Rect& o) const {
    return (empty() && o.empty()) || (x == o.x && y == o.y && w == o.w && h == o.h);
  }
};

Rect unite(const Rect& a, const Rect& b);

// Inhaltsfelder des Bildschirm-Modells, für die render::layout Rechtecke liefert.
enum class Field : uint8_t {
  kTitle,
  kSubtitle,
  kHeadline,
  kLine1,
  kLine2,
  kBanner,
  kQr,
  kBattery,  // Symbol + Warnzeichen
  kStatic,   // feste Texte (Setup-Screen)
  kCount
};

struct FieldRects {
  Rect r[static_cast<int>(Field::kCount)];
  Rect& operator[](Field f) { return r[static_cast<int>(f)]; }
  const Rect& operator[](Field f) const { return r[static_cast<int>(f)]; }
};

// Liefert die tatsächlich gezeichneten Pixel-Rechtecke je Feld für ein Modell.
using LayoutFn = void (*)(const ScreenModel& m, FieldRects* out);

// Bitmaske (1 << Field) der Felder, deren Inhalt sich zwischen a und b unterscheidet.
uint32_t changedFields(const ScreenModel& a, const ScreenModel& b);

// Was auf dem Panel steht und wie es dahin kam. Überlebt den Deep Sleep im RTC-Speicher
// (encodeRefreshState/decodeRefreshState), nicht aber Stromverlust oder Reset.
struct RefreshState {
  bool valid = false;            // false: Panelinhalt unbekannt → nächster Refresh FULL
  ScreenModel shown;             // zuletzt gezeichnetes Modell
  uint16_t partialsSinceFull = 0;
  Epoch lastFullUtc = 0;         // 0 = unbekannt
};

struct RefreshInputs {
  RefreshState state;
  ScreenModel next;
  Epoch nowUtc = 0;
  int localSecondOfDay = 0;      // 0..86399, Lokalzeit (POSIX-TZ der Config)
  BatteryLevel battery = BatteryLevel::kOk;
  bool force = false;
  bool allowPartial = true;      // false: immer FULL (z. B. Temperaturgrenzen, Hardwaretest)
  LayoutFn layout = nullptr;     // nullptr: Fenster = ganzer Bildschirm
};

struct RefreshDecision {
  RefreshMode mode = RefreshMode::kFull;
  RefreshReason reason = RefreshReason::kUnknownContent;
  Rect window;                   // nur bei kPartial; x und w Vielfache von 8
  uint32_t fields = 0;           // geänderte Felder (Bitmaske), informativ
};

RefreshDecision decideRefresh(const RefreshInputs& in);

// Zustand nach einem ausgeführten Refresh (mode = tatsächlich ausgeführt).
RefreshState afterRefresh(const RefreshState& before, const ScreenModel& drawn, RefreshMode mode,
                          Epoch nowUtc);

// Rechteck auf das 8-px-Raster in x erweitern und auf den Bildschirm begrenzen.
Rect alignToController(const Rect& r);

// Kompakte Binärform für den RTC-Speicher (Version + Prüfsumme). encode gibt die Länge
// zurück oder 0, wenn cap nicht reicht; decode false bei falscher Version/Prüfsumme/Länge
// (dann bleibt *out ein ungültiger Zustand).
constexpr size_t kRefreshStateMaxBytes = 1024;
size_t encodeRefreshState(const RefreshState& s, uint8_t* buf, size_t cap);
bool decodeRefreshState(const uint8_t* buf, size_t len, RefreshState* out);

}  // namespace since
