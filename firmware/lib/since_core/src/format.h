// SPDX-License-Identifier: GPL-3.0-or-later
// Formatierung von Zeitspannen, Zahlen und Datumsangaben in der Sprache eines Locale
// (Standard: Deutsch).
#pragma once

#include <cstdint>
#include <string>

#include "civil.h"
#include "elapsed.h"
#include "i18n.h"

namespace since {

// „Jahr“/„Jahre“/„Jahren“, „year“/„years“ …
const char* unitName(Unit u, int64_t value, GrammarCase gc = GrammarCase::kNominative,
                     const Locale& loc = localeDe());

// „1 Jahr“, „2 Jahre“, „1.234 Tage“ bzw. „1,234 days“
std::string formatQuantity(int64_t value, Unit u, GrammarCase gc = GrammarCase::kNominative,
                           const Locale& loc = localeDe());

// Tausendertrenner: 1234567 → „1.234.567“ (de) bzw. „1,234,567“ (en)
std::string formatThousands(int64_t value, const Locale& loc = localeDe());

// Ordinalzahl: „3.“ (de) bzw. „1st“, „2nd“, „3rd“, „4th“, „11th“, „21st“ (en)
std::string formatOrdinal(int64_t value, const Locale& loc = localeDe());

struct FormatOptions {
  bool years = true;
  bool months = true;
  bool days = true;
  bool hours = false;
  bool minutes = false;
  int maxParts = 3;                 // höchstens so viele Einheiten (größte zuerst)
  const char* separator = " · ";  // Mittelpunkt
  GrammarCase grammarCase = GrammarCase::kNominative;
  const Locale* locale = &localeDe();
};

// „3 Jahre · 2 Monate · 14 Tage“. Nullwerte werden ausgeblendet; sind alle Werte 0,
// wird die kleinste aktivierte Einheit mit 0 angezeigt („0 Tage“).
std::string formatElapsed(const Elapsed& e, const FormatOptions& opt = FormatOptions());

// „12.03.2026“ bzw. „12.03.2026, 08:15“; englisch „12 Mar 2026, 08:15“
std::string formatDate(const Date& d, const Locale& loc = localeDe());
std::string formatDateTime(const DateTime& dt, const Locale& loc = localeDe());

}  // namespace since
