// SPDX-License-Identifier: GPL-3.0-or-later
#include "screen.h"

#include <cctype>

#include "elapsed.h"
#include "format.h"
#include "milestones.h"
#include "setup.h"
#include "tz.h"

namespace since {
namespace {

bool containsBirth(const std::string& s, const Locale& loc) {
  std::string lower;
  for (char c : s) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  for (const char* const* k = loc.birthKeywords; k != nullptr && *k != nullptr; ++k) {
    if (lower.find(*k) != std::string::npos) return true;
  }
  return false;
}

std::string milestoneBanner(const Milestone& m, const Config& cfg, const Locale& loc) {
  switch (m.kind) {
    case MilestoneKind::kAnniversary:
      if (containsBirth(cfg.occasion, loc) || cfg.occasion.empty()) {
        return std::string(loc.birthdayPrefix) + formatOrdinal(m.value, loc) + loc.birthdaySuffix;
      }
      return loc.todayPrefix + formatQuantity(m.value, Unit::kYear, GrammarCase::kNominative, loc) +
             loc.todaySuffix;
    case MilestoneKind::kDayCount:
      return loc.dayCountPrefix + formatThousands(m.value, loc) + loc.dayCountSuffix;
    case MilestoneKind::kMonthDay:
      return loc.todayPrefix +
             formatQuantity(m.value, Unit::kMonth, GrammarCase::kNominative, loc) +
             loc.todaySuffix;
    case MilestoneKind::kNone:
    default:
      return "";
  }
}

}  // namespace

ScreenModel buildScreen(const ScreenInputs& in) {
  ScreenModel m;
  const Config& cfg = in.config;
  const Locale& loc = localeFor(cfg.language);
  const bool hasBattery = in.batteryMv >= kBatteryAbsentMv;
  if (hasBattery) {
    m.batteryPercent = batteryPercent(in.batteryMv);
    m.batteryWarning = in.battery != BatteryLevel::kOk;
  }

  if (in.setupMode) {
    m.kind = ScreenKind::kSetup;
    m.title = loc.setupTitle;
    m.subtitle = loc.setupWifi + in.setup.ssid;
    m.headline =
        in.setup.password.empty() ? loc.setupNoPassword : loc.setupPassword + in.setup.password;
    m.line1 = loc.setupBrowser + in.setup.url;
    m.line2 = in.setup.passkey.empty() ? "" : loc.setupCode + in.setup.passkey;
    m.hint = loc.setupScan;
    m.footer = loc.setupFooter;
    m.qr = wifiQrPayload(in.setup.ssid, in.setup.password);
    return m;
  }
  if (in.battery == BatteryLevel::kCritical) {
    m.kind = ScreenKind::kBatteryEmpty;
    m.title = loc.batteryTitle;
    m.subtitle = loc.batterySubtitle;
    m.line1 = loc.batteryLine;
    return m;
  }
  if (in.rtcLostPower) {
    m.kind = ScreenKind::kSetTime;
    m.title = loc.setTimeTitle;
    m.subtitle = loc.setTimeSubtitle;
    m.line1 = loc.setTimeLine1;
    m.line2 = loc.setTimeLine2;
    return m;
  }
  if (!cfg.hasEvent) {
    m.kind = ScreenKind::kWelcome;
    m.title = "since";
    m.subtitle = loc.welcomeSubtitle;
    m.line1 = loc.welcomeLine;
    return m;
  }

  TimeZone tz;
  if (!TimeZone::parse(cfg.tz, &tz)) tz = TimeZone::utc();
  const Elapsed e = elapsedSince(cfg.event, in.nowUtc, tz);

  FormatOptions opt;
  opt.hours = cfg.showTime;
  opt.maxParts = cfg.showTime ? 4 : 3;
  opt.locale = &loc;
  const std::string span = formatElapsed(e, opt);

  m.title = cfg.name;
  m.subtitle = cfg.occasion;
  const GrammarCase nom = GrammarCase::kNominative;
  m.headline = e.future ? loc.countdownPrefix + span : span;
  m.line1 = std::string(e.future ? loc.untilPrefix : loc.sincePrefix) +
            formatDateTime(cfg.event, loc);
  if (!e.future) {
    m.line2 = formatQuantity(e.totalDays, Unit::kDay, nom, loc) + opt.separator +
              formatQuantity(e.totalWeeks, Unit::kWeek, nom, loc);
  } else {
    m.line2 = loc.remainingPrefix + formatQuantity(e.totalDays, Unit::kDay, nom, loc) +
              loc.remainingSuffix;
  }

  if (cfg.layout == Layout::kMinimal) {
    m.kind = ScreenKind::kMinimal;
    m.subtitle.clear();
    m.line2.clear();
  } else {
    m.kind = ScreenKind::kStandard;
  }

  if (!e.future) {
    const Date today = tz.toLocal(in.nowUtc).date();
    Milestone ms = milestoneOn(cfg.event.date(), today);
    // Monatstage nur in den ersten zwei Jahren (Babyzeit), sonst zu häufig
    if (ms.kind == MilestoneKind::kMonthDay && ms.value >= 24) ms = Milestone();
    if (ms.kind != MilestoneKind::kNone) {
      // Das Banner gibt es in beiden Layouts; das Minimal-Layout bleibt erhalten.
      if (m.kind == ScreenKind::kStandard) m.kind = ScreenKind::kMilestone;
      m.banner = milestoneBanner(ms, cfg, loc);
    }
  }
  return m;
}

uint32_t screenFingerprint(const ScreenModel& m) {
  uint32_t h = 2166136261u;
  auto mix = [&h](const std::string& s) {
    for (unsigned char c : s) {
      h ^= c;
      h *= 16777619u;
    }
    h ^= 0xFF;  // Trenner
    h *= 16777619u;
  };
  mix(std::to_string(static_cast<int>(m.kind)));
  mix(m.title);
  mix(m.subtitle);
  mix(m.headline);
  mix(m.line1);
  mix(m.line2);
  mix(m.banner);
  mix(m.qr);
  // Nur auf dem Setup-Bildschirm belegt; leer bleibt der Fingerprint wie zuvor.
  if (!m.hint.empty() || !m.footer.empty()) {
    mix(m.hint);
    mix(m.footer);
  }
  mix(std::to_string(m.batteryPercent < 0 ? -1 : (m.batteryPercent + 10) / 20));
  mix(m.batteryWarning ? "w" : "");
  return h;
}

}  // namespace since
