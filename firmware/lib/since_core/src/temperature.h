// SPDX-License-Identifier: GPL-3.0-or-later
// Temperatur-Regeln (hardwarefrei). Quelle ist der Temperatursensor der DS3231 (0,25 °C
// Auflösung, intern alle 64 s neu gewandelt), gelesen einmal pro Aufwachen.
//
// Unbekannte Temperatur (RTC fehlt oder antwortet nicht) sperrt nichts: Ohne Messwert verhält
// sich das Gerät wie vor der Temperaturprüfung (Zeichnen, Akku-Schwellen und Updates normal).
#pragma once

#include "civil.h"

namespace since {

// Messwert der DS3231. known = false: keine RTC bzw. Lesefehler.
struct Temperature {
  bool known = false;
  float celsius = 0.0f;
};

// --- Display-Schutz
// Typischer Betriebsbereich von 7,5″-E-Paper-Panels: 0…50 °C. Außerhalb davon sind die
// Wellenformen nicht spezifiziert (Geisterbilder, unvollständige Bilder, im Frost bleibende
// Schäden möglich). Das Gerät zeichnet dann nicht, das alte Bild bleibt stehen, und es versucht
// es stündlich erneut. Hysterese: gezeichnet wird erst wieder, wenn die Temperatur mindestens
// 2 °C innerhalb des Bereichs liegt (2…48 °C), damit es an der Grenze nicht flattert.
constexpr float kDisplayMinC = 0.0f;
constexpr float kDisplayMaxC = 50.0f;
constexpr float kDisplayHysteresisC = 2.0f;
constexpr Epoch kDisplayTempRetryS = 3600;

// true = nicht zeichnen. wasBlocked: Ergebnis des vorigen Zyklus (RTC-Slow-Memory).
bool displayTemperatureBlocked(const Temperature& t, bool wasBlocked);

// Teil-Refresh nur ab 10 °C: Die schnelle Teil-Wellenform des Panels kommt aus dem OTP mit fest
// vorgegebener Temperatur (GxEPD2_750_GDEY075T7) und kompensiert keine Kälte; ein Voll-Refresh
// nutzt dagegen die temperaturabhängige Wellenform. Konservative Annahme, am Gerät zu prüfen
// (docs/abnahme.md, Teil-Refresh, Kältetest). Ohne Messwert bleibt der Teil-Refresh erlaubt.
constexpr float kPartialRefreshMinC = 10.0f;
bool partialRefreshAllowed(const Temperature& t);

// --- Akku-Korrektur bei Kälte
// Eine LiPo-Zelle liefert in der Kälte eine niedrigere Klemmenspannung: der Innenwiderstand
// steigt (bei 0 °C etwa auf das Doppelte bis Dreifache), und gemessen wird mit laufendem
// ESP32 (einige 10 mA Last). Ohne Korrektur meldet das Gerät im Winter am Fenster zu früh
// „Bitte laden“. Unter 10 °C wird die Messung deshalb um 2 mV je °C angehoben, höchstens um
// 40 mV (erreicht bei −10 °C). Das ist bewusst weniger als der typische Spannungseinbruch, damit
// ein wirklich leerer Akku nicht übersehen wird: Die kritische Schwelle (3500 mV) sinkt dadurch
// effektiv auf höchstens 3460 mV und bleibt deutlich über der Abschaltung der Schutzschaltung
// (≈ 2,75–3,0 V). Die Korrektur gilt für Akkustufe/kritisch und die Akkuanzeige auf dem Display;
// der Status (`batteryMv`, `batteryPercent`) meldet weiter den Messwert.
constexpr float kBatteryTempCompBelowC = 10.0f;
constexpr int kBatteryTempCompMvPerC = 2;
constexpr int kBatteryTempCompMaxMv = 40;

// Korrigierte Spannung. Unverändert ohne Temperatur, ab 10 °C und ohne Akku (USB, Spannung unter
// kBatteryAbsentMv), damit die Erkennung „kein Akku“ nicht kippt.
int batteryCompensatedMv(int millivolts, const Temperature& t);

}  // namespace since
