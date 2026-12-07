// SPDX-License-Identifier: GPL-3.0-or-later
#include "boot.h"

namespace since {
namespace {

constexpr int kMaxStreak = 100;           // Zähler begrenzen (NVS: 1 Byte)
constexpr int kMaxBootCount = 1000000000;  // RTC-Zähler läuft nicht über

void clearPending(BootState* s) {
  s->pendingVerify = false;
  s->attempts = 0;
  s->pendingSlot.clear();
}

}  // namespace

const char* resetReasonName(ResetReason r) {
  switch (r) {
    case ResetReason::kPowerOn: return "poweron";
    case ResetReason::kDeepSleep: return "deepsleep";
    case ResetReason::kBrownout: return "brownout";
    case ResetReason::kPanic: return "panic";
    case ResetReason::kWatchdog: return "watchdog";
    case ResetReason::kSoftware: return "software";
    case ResetReason::kOther: return "other";
  }
  return "other";
}

bool isUncleanReset(ResetReason r) {
  return r == ResetReason::kPanic || r == ResetReason::kWatchdog || r == ResetReason::kBrownout;
}

bool operator==(const BootState& a, const BootState& b) {
  return a.pendingVerify == b.pendingVerify && a.attempts == b.attempts &&
         a.pendingSlot == b.pendingSlot && a.confirmedVersion == b.confirmedVersion &&
         a.rolledBack == b.rolledBack && a.failStreak == b.failStreak;
}

DiagStatus diagFor(const BootState& s, ResetReason reason, int bootCount) {
  DiagStatus d;
  d.resetReason = resetReasonName(reason);
  d.bootCount = bootCount;
  d.rolledBack = s.rolledBack;
  d.pendingVerify = s.pendingVerify;
  return d;
}

BootDecision onBoot(const BootState& s, const BootContext& ctx) {
  // Neues Bild ohne onInstalled(): als unbestätigt übernehmen. Kein neues Bild ist eine
  // Vorversion, auf die zurückgeschaltet wurde (sie trägt die bestätigte Version).
  BootState in = s;
  if (ctx.newImageBoot && !s.pendingVerify && ctx.runningVersion != s.confirmedVersion) {
    in = onInstalled(s, ctx.runningSlot);
  }

  BootDecision d;
  d.next = in;
  BootState& n = d.next;

  // Starts seit dem letzten Stromverlust (RTC-Speicher)
  const bool fresh = ctx.reason == ResetReason::kPowerOn || !ctx.volatileValid ||
                     ctx.previousBootCount < 0;
  d.bootCount = fresh ? 1 : (ctx.previousBootCount >= kMaxBootCount ? kMaxBootCount
                                                                     : ctx.previousBootCount + 1);

  // Absturzserie: Panic/Watchdog/Brownout zählen, Einschalten beginnt neu, normale Weck- und
  // Software-Neustarts lassen den Zähler stehen (nur ein abgeschlossener Zyklus löscht ihn).
  if (isUncleanReset(ctx.reason)) {
    if (n.failStreak < kMaxStreak) ++n.failStreak;
  } else if (ctx.reason == ResetReason::kPowerOn) {
    n.failStreak = 0;
  }
  if (n.failStreak < 0) n.failStreak = 0;

  bool countingAttempts = false;
  if (in.pendingVerify) {
    if (!in.pendingSlot.empty() && ctx.runningSlot != in.pendingSlot) {
      // Das neue Bild läuft gar nicht: der Bootloader hat es verworfen (oder es wurde nie
      // gestartet) bzw. per USB wurde etwas anderes geflasht. Als Rollback gilt es nur,
      // wenn wieder die zuletzt bestätigte Version läuft.
      clearPending(&n);
      n.rolledBack = !in.confirmedVersion.empty() && ctx.runningVersion == in.confirmedVersion;
    } else if (in.attempts >= kMaxBootAttempts) {
      if (ctx.previousAvailable) {
        d.action = BootAction::kRollBack;
        clearPending(&n);
        n.rolledBack = true;
        n.failStreak = 0;  // die Vorversion beginnt ohne Absturzserie
        // Die Vorversion gilt als bestätigt; so wird ihr erster Start (ESP-IDF-Zustand NEW)
        // nicht für ein neues Update gehalten.
        if (!ctx.previousVersion.empty()) n.confirmedVersion = ctx.previousVersion;
      } else {
        // Keine Vorversion: weiterlaufen und melden. Bestätigt sich das Bild später doch
        // noch, ist alles gut; bis dahin greift der Schutz vor Absturzschleifen.
        d.rollbackUnavailable = true;
      }
    } else {
      n.attempts = (in.attempts < 0 ? 0 : in.attempts) + 1;
      d.attemptCounted = true;
      countingAttempts = true;
    }
  }

  // Absturzschleife: nach einem Panic/Watchdog-Reset pausieren statt sofort weiterzumachen.
  // Unterspannung zählt mit, pausiert aber nicht selbst: runCycle zeichnet dann ohnehin
  // nicht und schläft im Akku-kritisch-Takt. Ein unbestätigtes Bild bekommt seine
  // kMaxBootAttempts Starts ohne Pause, danach entscheidet der Rollback.
  const bool crashed = ctx.reason == ResetReason::kPanic || ctx.reason == ResetReason::kWatchdog;
  if (d.action == BootAction::kRun && !countingAttempts && crashed &&
      n.failStreak >= kCrashLoopThreshold) {
    d.action = BootAction::kBackoff;
  }

  d.persist = n != s;
  d.diag = diagFor(n, ctx.reason, d.bootCount);
  return d;
}

CycleDecision onCycleCompleted(const BootState& s, const std::string& runningVersion,
                               bool displayDrawn) {
  CycleDecision c;
  c.next = s;
  c.next.failStreak = 0;
  if (displayDrawn) {
    if (s.pendingVerify) {
      c.markValid = true;
      clearPending(&c.next);
      c.next.rolledBack = false;
    }
    c.next.confirmedVersion = runningVersion;
  }
  c.persist = c.next != s;
  return c;
}

BootState onInstalled(const BootState& s, const std::string& slot) {
  BootState n = s;
  n.pendingVerify = true;
  n.attempts = 0;
  n.pendingSlot = slot;
  n.rolledBack = false;
  n.failStreak = 0;
  return n;
}

}  // namespace since
