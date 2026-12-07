// SPDX-License-Identifier: GPL-3.0-or-later
// Sprachtabellen für die Display-Texte (Deutsch, Englisch). Alle Texte bestehen nur aus
// druckbarem Latin-1 (UTF-8-kodiert), damit die Display-Fonts sie darstellen können.
#pragma once

#include "config.h"

namespace since {

enum class Unit { kYear, kMonth, kWeek, kDay, kHour, kMinute };
constexpr int kUnitCount = 6;

// Nominativ: „3 Jahre“ (Standalone-Anzeige). Dativ: „seit 3 Jahren“. Im Englischen gleich.
enum class GrammarCase { kNominative, kDative };

enum class DateStyle {
  kNumeric,    // „12.03.2026“
  kMonthName,  // „12 Mar 2026“
};

struct UnitWords {
  const char* one;          // „Jahr“ / „year“
  const char* other;        // „Jahre“ / „years“
  const char* otherDative;  // „Jahren“ / „years“
};

struct Locale {
  Language language;
  char thousandsSeparator;  // '.' bzw. ','
  UnitWords units[kUnitCount];  // Reihenfolge wie Unit
  DateStyle dateStyle;
  const char* const* monthNames;  // 12 Kurznamen bei kMonthName, sonst nullptr
  const char* dateTimeSeparator;  // zwischen Datum und Uhrzeit: „, “

  // Zeitspannen
  const char* sincePrefix;      // „seit “
  const char* untilPrefix;      // „bis “
  const char* countdownPrefix;  // Kopfzeile in der Zukunft: „noch “ / „in “
  const char* remainingPrefix;  // Gesamttage in der Zukunft: „noch 345 Tage“
  const char* remainingSuffix;  // … bzw. „345 days to go“

  // Meilensteine
  const char* const* birthKeywords;  // Anlass enthält eines davon → Geburtstag (nullptr-terminiert)
  const char* birthdayPrefix;        // „Alles Gute zum “ + Ordinalzahl + …
  const char* birthdaySuffix;        // „ Geburtstag!“
  const char* todayPrefix;           // „Heute: “ + „3 Jahre“ + …
  const char* todaySuffix;           // „!“
  const char* dayCountPrefix;        // „Heute ist Tag “ + „1.000“ + …
  const char* dayCountSuffix;        // „!“

  // Sonder-Bildschirme
  const char* setupTitle;
  const char* setupScan;       // Schritt 1 über der WLAN-Zeile
  const char* setupWifi;       // „WLAN: “ + SSID
  const char* setupNoPassword;
  const char* setupPassword;   // „Passwort: “ + Passwort
  const char* setupBrowser;    // „Dann im Browser: “ + URL
  const char* setupCode;       // „Code (App, Update): “ + Passkey
  const char* setupFooter;     // Hinweis auf das Zeitlimit
  const char* batteryTitle;
  const char* batterySubtitle;
  const char* batteryLine;
  const char* setTimeTitle;
  const char* setTimeSubtitle;
  const char* setTimeLine1;
  const char* setTimeLine2;
  const char* welcomeSubtitle;
  const char* welcomeLine;
};

const Locale& localeDe();
const Locale& localeEn();
const Locale& localeFor(Language l);

}  // namespace since
