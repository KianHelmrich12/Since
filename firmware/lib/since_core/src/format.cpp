// SPDX-License-Identifier: GPL-3.0-or-later
#include "format.h"

#include <cstdio>

namespace since {

const char* unitName(Unit u, int64_t value, GrammarCase gc, const Locale& loc) {
  int idx = static_cast<int>(u);
  if (idx < 0 || idx >= kUnitCount) idx = static_cast<int>(Unit::kMinute);
  const UnitWords& w = loc.units[idx];
  if (value == 1 || value == -1) return w.one;
  return gc == GrammarCase::kDative ? w.otherDative : w.other;
}

std::string formatThousands(int64_t value, const Locale& loc) {
  const bool neg = value < 0;
  uint64_t v = neg ? static_cast<uint64_t>(-(value + 1)) + 1 : static_cast<uint64_t>(value);
  std::string digits = std::to_string(v);
  std::string out;
  const size_t n = digits.size();
  for (size_t i = 0; i < n; ++i) {
    out += digits[i];
    const size_t left = n - i - 1;
    if (left > 0 && left % 3 == 0) out += loc.thousandsSeparator;
  }
  return neg ? "-" + out : out;
}

std::string formatOrdinal(int64_t value, const Locale& loc) {
  const std::string n = std::to_string(value);
  if (loc.language != Language::kEn) return n + ".";
  const uint64_t a = value < 0 ? static_cast<uint64_t>(-(value + 1)) + 1
                               : static_cast<uint64_t>(value);
  const uint64_t lastTwo = a % 100;
  if (lastTwo >= 11 && lastTwo <= 13) return n + "th";
  switch (a % 10) {
    case 1:
      return n + "st";
    case 2:
      return n + "nd";
    case 3:
      return n + "rd";
    default:
      return n + "th";
  }
}

std::string formatQuantity(int64_t value, Unit u, GrammarCase gc, const Locale& loc) {
  return formatThousands(value, loc) + " " + unitName(u, value, gc, loc);
}

std::string formatElapsed(const Elapsed& e, const FormatOptions& opt) {
  const Locale& loc = opt.locale != nullptr ? *opt.locale : localeDe();
  struct Part {
    bool enabled;
    int64_t value;
    Unit unit;
  };
  const Part parts[] = {
      {opt.years, e.years, Unit::kYear},       {opt.months, e.months, Unit::kMonth},
      {opt.days, e.days, Unit::kDay},          {opt.hours, e.hours, Unit::kHour},
      {opt.minutes, e.minutes, Unit::kMinute},
  };
  // Deaktivierte größere Einheiten werden in die nächstkleinere aktive umgerechnet,
  // damit z. B. „nur Monate + Tage“ keine Jahre verliert.
  int64_t carryMonths = 0;
  int64_t values[5] = {e.years, e.months, e.days, e.hours, e.minutes};
  if (!opt.years) {
    carryMonths = e.years * 12;
    values[0] = 0;
  }
  values[1] += carryMonths;
  if (!opt.years && !opt.months) {
    values[1] = 0;
    values[2] = e.totalDays;
  }

  std::string out;
  int count = 0;
  int lastEnabled = -1;
  for (int i = 0; i < 5; ++i) {
    if (!parts[i].enabled) continue;
    lastEnabled = i;
    if (values[i] == 0 || count >= opt.maxParts) continue;
    if (count > 0) out += opt.separator;
    out += formatQuantity(values[i], parts[i].unit, opt.grammarCase, loc);
    ++count;
  }
  if (count == 0 && lastEnabled >= 0) {
    out = formatQuantity(0, parts[lastEnabled].unit, opt.grammarCase, loc);
  }
  return out;
}

std::string formatDate(const Date& d, const Locale& loc) {
  if (loc.dateStyle == DateStyle::kMonthName && loc.monthNames != nullptr && d.month >= 1 &&
      d.month <= 12) {
    char year[16];
    std::snprintf(year, sizeof year, "%04d", d.year);
    return std::to_string(d.day) + " " + loc.monthNames[d.month - 1] + " " + year;
  }
  char buf[16];
  std::snprintf(buf, sizeof buf, "%02d.%02d.%04d", d.day, d.month, d.year);
  return buf;
}

std::string formatDateTime(const DateTime& dt, const Locale& loc) {
  char buf[8];
  std::snprintf(buf, sizeof buf, "%02d:%02d", dt.hour, dt.minute);
  return formatDate(dt.date(), loc) + loc.dateTimeSeparator + buf;
}

}  // namespace since
