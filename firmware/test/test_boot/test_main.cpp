// SPDX-License-Identifier: GPL-3.0-or-later
// Boot-Wächter: Bestätigung, Rollback, Absturzschleifen, Diagnose (docs/update-protocol.md)
#include <unity.h>

#include <string>
#include <vector>

#include "boot.h"

using namespace since;

void setUp() {}
void tearDown() {}

namespace {

// Minimales Gerät mit zwei OTA-Partitionen, das die Entscheidungen so ausführt wie
// src/boot_guard.cpp: Zustand speichern, Partition umschalten, Neustart.
struct Sim {
  BootState nvs;
  std::string running = "app0";
  std::string bootSlot = "app0";
  std::string versionIn[2] = {"1.0.0", ""};  // app0, app1
  bool rtcValid = false;
  int rtcBootCount = 0;
  int rollbacks = 0;
  int backoffs = 0;
  bool lastAttemptCounted = false;
  bool lastRollbackUnavailable = false;
  bool idfNew = false;  // ESP-IDF-Zustand NEW/PENDING_VERIFY der laufenden Partition
  DiagStatus diag;

  static int idx(const std::string& slot) { return slot == "app1" ? 1 : 0; }
  static std::string other(const std::string& slot) { return slot == "app1" ? "app0" : "app1"; }
  std::string version() const { return versionIn[idx(running)]; }

  // OTA-Agent: neues Bild in die andere Partition, Boot-Partition umschalten.
  // notify=false: Installation ohne onInstalled() (Upload im Portal)
  void install(const std::string& version, bool notify = true) {
    const std::string target = other(running);
    versionIn[idx(target)] = version;
    if (notify) nvs = onInstalled(nvs, target);
    bootSlot = target;
    idfNew = true;
  }

  // Ein Start; Rückgabe: Aktion (bei Rollback ist der Folgestart schon mit drin)
  BootAction boot(ResetReason reason) {
    const bool switched = running != bootSlot;
    running = bootSlot;
    if (reason == ResetReason::kPowerOn) rtcValid = false;
    BootContext ctx;
    ctx.reason = reason;
    ctx.runningSlot = running;
    ctx.runningVersion = version();
    ctx.previousAvailable = !versionIn[idx(other(running))].empty();
    ctx.previousVersion = versionIn[idx(other(running))];
    ctx.volatileValid = rtcValid;
    ctx.previousBootCount = rtcBootCount;
    ctx.newImageBoot = switched && idfNew;
    idfNew = false;  // boot_guard markiert das Bild für ESP-IDF sofort als gültig
    const BootDecision d = onBoot(nvs, ctx);
    if (d.persist) nvs = d.next;
    TEST_ASSERT_TRUE(nvs == d.next);
    rtcValid = true;
    rtcBootCount = d.bootCount;
    diag = d.diag;
    lastAttemptCounted = d.attemptCounted;
    lastRollbackUnavailable = d.rollbackUnavailable;
    if (d.action == BootAction::kRollBack) {
      ++rollbacks;
      bootSlot = other(running);
      idfNew = true;  // esp_ota_set_boot_partition setzt die Vorversion auf NEW
      boot(ResetReason::kSoftware);  // esp_restart()
    } else if (d.action == BootAction::kBackoff) {
      ++backoffs;
    }
    return d.action;
  }

  // Zyklus bis zum Schlaf durchgelaufen
  bool complete(bool drawn = true) {
    const CycleDecision c = onCycleCompleted(nvs, version(), drawn);
    if (c.persist) nvs = c.next;
    diag = diagFor(nvs, ResetReason::kOther, rtcBootCount);
    return c.markValid;
  }
};

}  // namespace

// --- Reset-Gründe

void test_reset_reason_names() {
  TEST_ASSERT_EQUAL_STRING("poweron", resetReasonName(ResetReason::kPowerOn));
  TEST_ASSERT_EQUAL_STRING("deepsleep", resetReasonName(ResetReason::kDeepSleep));
  TEST_ASSERT_EQUAL_STRING("brownout", resetReasonName(ResetReason::kBrownout));
  TEST_ASSERT_EQUAL_STRING("panic", resetReasonName(ResetReason::kPanic));
  TEST_ASSERT_EQUAL_STRING("watchdog", resetReasonName(ResetReason::kWatchdog));
  TEST_ASSERT_EQUAL_STRING("software", resetReasonName(ResetReason::kSoftware));
  TEST_ASSERT_EQUAL_STRING("other", resetReasonName(ResetReason::kOther));
  TEST_ASSERT_EQUAL_STRING("other", resetReasonName(static_cast<ResetReason>(99)));
}

void test_unclean_resets() {
  TEST_ASSERT_TRUE(isUncleanReset(ResetReason::kPanic));
  TEST_ASSERT_TRUE(isUncleanReset(ResetReason::kWatchdog));
  TEST_ASSERT_TRUE(isUncleanReset(ResetReason::kBrownout));
  TEST_ASSERT_FALSE(isUncleanReset(ResetReason::kPowerOn));
  TEST_ASSERT_FALSE(isUncleanReset(ResetReason::kDeepSleep));
  TEST_ASSERT_FALSE(isUncleanReset(ResetReason::kSoftware));
  TEST_ASSERT_FALSE(isUncleanReset(ResetReason::kOther));
}

// --- Startzähler (RTC-Speicher)

void test_boot_count() {
  BootContext ctx;
  ctx.reason = ResetReason::kPowerOn;
  ctx.volatileValid = true;
  ctx.previousBootCount = 41;
  TEST_ASSERT_EQUAL(1, onBoot(BootState(), ctx).bootCount);  // Einschalten beginnt neu
  ctx.reason = ResetReason::kDeepSleep;
  TEST_ASSERT_EQUAL(42, onBoot(BootState(), ctx).bootCount);
  ctx.reason = ResetReason::kPanic;
  TEST_ASSERT_EQUAL(42, onBoot(BootState(), ctx).bootCount);
  ctx.volatileValid = false;  // RTC-Speicher verloren (z. B. nach Brownout)
  TEST_ASSERT_EQUAL(1, onBoot(BootState(), ctx).bootCount);
  ctx.volatileValid = true;
  ctx.previousBootCount = -5;  // Müll im RTC-Speicher
  TEST_ASSERT_EQUAL(1, onBoot(BootState(), ctx).bootCount);
  ctx.previousBootCount = 1000000000;  // kein Überlauf
  TEST_ASSERT_EQUAL(1000000000, onBoot(BootState(), ctx).bootCount);
}

void test_diag_fields() {
  BootState s;
  s.pendingVerify = true;
  s.rolledBack = true;
  const DiagStatus d = diagFor(s, ResetReason::kWatchdog, 7);
  TEST_ASSERT_EQUAL_STRING("watchdog", d.resetReason.c_str());
  TEST_ASSERT_EQUAL(7, d.bootCount);
  TEST_ASSERT_TRUE(d.rolledBack);
  TEST_ASSERT_TRUE(d.pendingVerify);
}

// --- Normalbetrieb

void test_valid_image_deep_sleep_no_writes() {
  BootState s;
  s.confirmedVersion = "1.0.0";
  BootContext ctx;
  ctx.reason = ResetReason::kDeepSleep;
  ctx.runningSlot = "app0";
  ctx.runningVersion = "1.0.0";
  ctx.previousAvailable = true;
  const BootDecision d = onBoot(s, ctx);
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRun), static_cast<int>(d.action));
  TEST_ASSERT_FALSE(d.persist);  // kein NVS-Schreiben pro Aufwachen
  TEST_ASSERT_FALSE(d.attemptCounted);
  TEST_ASSERT_EQUAL_STRING("deepsleep", d.diag.resetReason.c_str());
  TEST_ASSERT_FALSE(d.diag.pendingVerify);
  const CycleDecision c = onCycleCompleted(s, "1.0.0", true);
  TEST_ASSERT_FALSE(c.persist);
  TEST_ASSERT_FALSE(c.markValid);
}

void test_many_deep_sleep_wakes_never_roll_back() {
  Sim sim;
  sim.boot(ResetReason::kPowerOn);
  sim.complete();
  for (int i = 0; i < 50; ++i) {
    TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRun),
                      static_cast<int>(sim.boot(ResetReason::kDeepSleep)));
    sim.complete(i % 3 == 0);  // meist unverändert, kein Neuzeichnen
  }
  TEST_ASSERT_EQUAL(0, sim.rollbacks);
  TEST_ASSERT_EQUAL(51, sim.rtcBootCount);
  TEST_ASSERT_EQUAL_STRING("1.0.0", sim.nvs.confirmedVersion.c_str());
}

void test_first_cycle_records_confirmed_version() {
  Sim sim;
  sim.boot(ResetReason::kPowerOn);
  TEST_ASSERT_EQUAL_STRING("", sim.nvs.confirmedVersion.c_str());
  TEST_ASSERT_FALSE(sim.complete(false));  // ohne Zeichnen keine Bestätigung
  TEST_ASSERT_EQUAL_STRING("", sim.nvs.confirmedVersion.c_str());
  TEST_ASSERT_FALSE(sim.complete(true));  // war nicht unbestätigt → kein markValid
  TEST_ASSERT_EQUAL_STRING("1.0.0", sim.nvs.confirmedVersion.c_str());
}

// --- Update bestätigt sich

void test_install_marks_pending() {
  BootState s;
  s.rolledBack = true;
  s.failStreak = 2;
  s.confirmedVersion = "1.0.0";
  const BootState n = onInstalled(s, "app1");
  TEST_ASSERT_TRUE(n.pendingVerify);
  TEST_ASSERT_EQUAL(0, n.attempts);
  TEST_ASSERT_EQUAL_STRING("app1", n.pendingSlot.c_str());
  TEST_ASSERT_FALSE(n.rolledBack);
  TEST_ASSERT_EQUAL(0, n.failStreak);
  TEST_ASSERT_EQUAL_STRING("1.0.0", n.confirmedVersion.c_str());
}

void test_update_confirms_after_first_cycle() {
  Sim sim;
  sim.boot(ResetReason::kPowerOn);
  sim.complete();
  sim.install("1.1.0");
  sim.boot(ResetReason::kSoftware);
  TEST_ASSERT_EQUAL_STRING("app1", sim.running.c_str());
  TEST_ASSERT_TRUE(sim.lastAttemptCounted);
  TEST_ASSERT_TRUE(sim.diag.pendingVerify);
  TEST_ASSERT_EQUAL_STRING("software", sim.diag.resetReason.c_str());
  TEST_ASSERT_EQUAL(1, sim.nvs.attempts);
  TEST_ASSERT_TRUE(sim.complete());
  TEST_ASSERT_FALSE(sim.nvs.pendingVerify);
  TEST_ASSERT_EQUAL(0, sim.nvs.attempts);
  TEST_ASSERT_EQUAL_STRING("", sim.nvs.pendingSlot.c_str());
  TEST_ASSERT_EQUAL_STRING("1.1.0", sim.nvs.confirmedVersion.c_str());
  TEST_ASSERT_FALSE(sim.diag.pendingVerify);
  TEST_ASSERT_FALSE(sim.diag.rolledBack);
  // danach normale Weckzyklen ohne Zählen
  for (int i = 0; i < 10; ++i) {
    sim.boot(ResetReason::kDeepSleep);
    TEST_ASSERT_FALSE(sim.lastAttemptCounted);
    sim.complete(false);
  }
  TEST_ASSERT_EQUAL(0, sim.rollbacks);
  TEST_ASSERT_EQUAL_STRING("app1", sim.running.c_str());
}

void test_cycle_without_drawing_does_not_confirm() {
  Sim sim;
  sim.install("1.1.0");
  sim.boot(ResetReason::kSoftware);
  TEST_ASSERT_FALSE(sim.complete(false));  // z. B. Brownout-Zyklus ohne Zeichnen
  TEST_ASSERT_TRUE(sim.nvs.pendingVerify);
  TEST_ASSERT_EQUAL(1, sim.nvs.attempts);
  sim.boot(ResetReason::kDeepSleep);
  TEST_ASSERT_TRUE(sim.lastAttemptCounted);  // jeder Start eines unbestätigten Bildes zählt
  TEST_ASSERT_TRUE(sim.complete(true));
  TEST_ASSERT_EQUAL(0, sim.rollbacks);
}

void test_confirms_on_third_attempt() {
  Sim sim;
  sim.install("1.1.0");
  sim.boot(ResetReason::kSoftware);
  sim.boot(ResetReason::kPanic);
  sim.boot(ResetReason::kWatchdog);
  TEST_ASSERT_EQUAL(3, sim.nvs.attempts);
  TEST_ASSERT_TRUE(sim.complete());
  TEST_ASSERT_EQUAL(0, sim.rollbacks);
  TEST_ASSERT_EQUAL_STRING("app1", sim.running.c_str());
  TEST_ASSERT_EQUAL(0, sim.nvs.failStreak);
}

// --- Rollback

void test_rollback_after_three_panics() {
  Sim sim;
  sim.boot(ResetReason::kPowerOn);
  sim.complete();
  sim.install("1.1.0");
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRun), static_cast<int>(sim.boot(ResetReason::kSoftware)));
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRun), static_cast<int>(sim.boot(ResetReason::kPanic)));
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRun), static_cast<int>(sim.boot(ResetReason::kPanic)));
  TEST_ASSERT_EQUAL(0, sim.rollbacks);
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRollBack), static_cast<int>(sim.boot(ResetReason::kPanic)));
  TEST_ASSERT_EQUAL(1, sim.rollbacks);
  TEST_ASSERT_EQUAL_STRING("app0", sim.running.c_str());
  TEST_ASSERT_EQUAL_STRING("1.0.0", sim.version().c_str());
  TEST_ASSERT_FALSE(sim.nvs.pendingVerify);
  TEST_ASSERT_TRUE(sim.nvs.rolledBack);
  TEST_ASSERT_EQUAL(0, sim.nvs.failStreak);
  TEST_ASSERT_TRUE(sim.diag.rolledBack);
  TEST_ASSERT_FALSE(sim.diag.pendingVerify);
  TEST_ASSERT_EQUAL_STRING("software", sim.diag.resetReason.c_str());
  // Vorversion läuft normal weiter, rolledBack bleibt sichtbar
  sim.complete();
  sim.boot(ResetReason::kDeepSleep);
  TEST_ASSERT_TRUE(sim.diag.rolledBack);
  TEST_ASSERT_EQUAL(1, sim.rollbacks);
  TEST_ASSERT_EQUAL_STRING("1.0.0", sim.nvs.confirmedVersion.c_str());
}

void test_rollback_counts_watchdog_and_mixed_resets() {
  Sim sim;
  sim.install("1.1.0");
  sim.boot(ResetReason::kSoftware);
  sim.boot(ResetReason::kWatchdog);
  sim.boot(ResetReason::kBrownout);
  sim.boot(ResetReason::kOther);
  TEST_ASSERT_EQUAL(1, sim.rollbacks);
  TEST_ASSERT_EQUAL_STRING("app0", sim.running.c_str());
}

void test_power_loss_mid_verify() {
  // Akku raus, bevor sich das neue Bild bestätigt: der Versuchszähler steht im NVS
  Sim sim;
  sim.install("1.1.0");
  sim.boot(ResetReason::kSoftware);
  sim.boot(ResetReason::kPowerOn);  // Stromverlust, RTC-Speicher weg
  TEST_ASSERT_EQUAL(2, sim.nvs.attempts);
  TEST_ASSERT_EQUAL(1, sim.diag.bootCount);
  TEST_ASSERT_TRUE(sim.diag.pendingVerify);
  TEST_ASSERT_TRUE(sim.complete());  // dritter Start klappt → bestätigt
  TEST_ASSERT_EQUAL(0, sim.rollbacks);
}

void test_power_loss_three_times_rolls_back() {
  Sim sim;
  sim.install("1.1.0");
  sim.boot(ResetReason::kPowerOn);
  sim.boot(ResetReason::kPowerOn);
  sim.boot(ResetReason::kPowerOn);
  TEST_ASSERT_EQUAL(0, sim.rollbacks);
  sim.boot(ResetReason::kPowerOn);
  TEST_ASSERT_EQUAL(1, sim.rollbacks);
}

void test_brownout_loop_on_pending_image_rolls_back() {
  Sim sim;
  sim.install("1.1.0");
  sim.boot(ResetReason::kSoftware);
  sim.complete(false);  // Brownout-Zyklus: nicht gezeichnet
  sim.boot(ResetReason::kBrownout);
  sim.complete(false);
  sim.boot(ResetReason::kBrownout);
  sim.complete(false);
  TEST_ASSERT_EQUAL(0, sim.rollbacks);
  TEST_ASSERT_EQUAL(0, sim.backoffs);  // unbestätigtes Bild: keine Pause
  sim.boot(ResetReason::kBrownout);
  TEST_ASSERT_EQUAL(1, sim.rollbacks);
  TEST_ASSERT_TRUE(sim.diag.rolledBack);
  TEST_ASSERT_FALSE(sim.diag.pendingVerify);  // Vorversion ist kein neues Update
  TEST_ASSERT_EQUAL_STRING("1.0.0", sim.nvs.confirmedVersion.c_str());
}

void test_rollback_without_previous_image_stays() {
  // Das unbestätigte Bild liegt in app0, app1 enthält kein startbares Bild
  // (z. B. Flash gelöscht, danach per USB in app1 und per OTA nach app0).
  Sim sim;
  sim.versionIn[0] = "1.1.0";
  sim.versionIn[1] = "";
  sim.nvs = onInstalled(BootState(), "app0");
  sim.bootSlot = "app0";
  sim.boot(ResetReason::kSoftware);
  sim.boot(ResetReason::kPanic);
  sim.boot(ResetReason::kPanic);
  const BootAction a = sim.boot(ResetReason::kPanic);
  TEST_ASSERT_EQUAL(0, sim.rollbacks);
  TEST_ASSERT_TRUE(sim.lastRollbackUnavailable);
  TEST_ASSERT_TRUE(sim.diag.pendingVerify);  // wird gemeldet
  TEST_ASSERT_FALSE(sim.diag.rolledBack);
  TEST_ASSERT_EQUAL(3, sim.nvs.attempts);  // zählt nicht weiter
  // Absturzschleife ohne Ausweg → Pause schützt den Akku
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kBackoff), static_cast<int>(a));
  // Klappt ein Zyklus doch noch, bestätigt sich das Bild
  sim.boot(ResetReason::kDeepSleep);
  TEST_ASSERT_TRUE(sim.lastRollbackUnavailable);
  TEST_ASSERT_TRUE(sim.complete());
  TEST_ASSERT_FALSE(sim.nvs.pendingVerify);
  TEST_ASSERT_EQUAL_STRING("1.1.0", sim.nvs.confirmedVersion.c_str());
}

void test_rollback_switch_failed_retry_without_previous() {
  // boot_guard ruft onBoot erneut mit previousAvailable=false, wenn das Umschalten scheitert
  BootState s = onInstalled(BootState(), "app1");
  s.attempts = 3;
  BootContext ctx;
  ctx.reason = ResetReason::kPanic;
  ctx.runningSlot = "app1";
  ctx.previousAvailable = true;
  BootDecision d = onBoot(s, ctx);
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRollBack), static_cast<int>(d.action));
  TEST_ASSERT_TRUE(d.persist);
  TEST_ASSERT_TRUE(d.next.rolledBack);
  ctx.previousAvailable = false;
  d = onBoot(s, ctx);
  TEST_ASSERT_TRUE(d.rollbackUnavailable);
  TEST_ASSERT_TRUE(d.next.pendingVerify);
  TEST_ASSERT_FALSE(d.next.rolledBack);
}

void test_bootloader_already_rolled_back() {
  // Das neue Bild stürzte vor setup() ab, der ESP-IDF-Bootloader hat zurückgeschaltet:
  // es läuft wieder die alte Partition mit der bestätigten Version.
  Sim sim;
  sim.boot(ResetReason::kPowerOn);
  sim.complete();
  sim.install("1.1.0");
  sim.bootSlot = "app0";  // Bootloader-Rollback
  sim.boot(ResetReason::kPanic);
  TEST_ASSERT_FALSE(sim.nvs.pendingVerify);
  TEST_ASSERT_TRUE(sim.nvs.rolledBack);
  TEST_ASSERT_TRUE(sim.diag.rolledBack);
  TEST_ASSERT_FALSE(sim.lastAttemptCounted);
  TEST_ASSERT_EQUAL(0, sim.rollbacks);
}

void test_usb_flash_while_pending_is_not_a_rollback() {
  Sim sim;
  sim.boot(ResetReason::kPowerOn);
  sim.complete();
  sim.install("1.1.0");
  // statt zu booten wird per USB 2.0.0 nach app0 geflasht
  sim.versionIn[0] = "2.0.0";
  sim.bootSlot = "app0";
  sim.boot(ResetReason::kPowerOn);
  TEST_ASSERT_FALSE(sim.nvs.pendingVerify);
  TEST_ASSERT_FALSE(sim.nvs.rolledBack);
  sim.complete();
  TEST_ASSERT_EQUAL_STRING("2.0.0", sim.nvs.confirmedVersion.c_str());
}

void test_pending_without_slot_counts_attempts() {
  // Ältere Installationen ohne Slot-Angabe: Zählen funktioniert trotzdem
  BootState s;
  s.pendingVerify = true;
  BootContext ctx;
  ctx.reason = ResetReason::kSoftware;
  ctx.runningSlot = "app1";
  const BootDecision d = onBoot(s, ctx);
  TEST_ASSERT_TRUE(d.attemptCounted);
  TEST_ASSERT_EQUAL(1, d.next.attempts);
}

void test_negative_attempts_are_repaired() {
  BootState s = onInstalled(BootState(), "app1");
  s.attempts = -3;
  BootContext ctx;
  ctx.reason = ResetReason::kSoftware;
  ctx.runningSlot = "app1";
  TEST_ASSERT_EQUAL(1, onBoot(s, ctx).next.attempts);
}

void test_second_update_after_rollback() {
  Sim sim;
  sim.boot(ResetReason::kPowerOn);
  sim.complete();
  sim.install("1.1.0");
  for (int i = 0; i < 4; ++i) sim.boot(i == 0 ? ResetReason::kSoftware : ResetReason::kPanic);
  TEST_ASSERT_EQUAL(1, sim.rollbacks);
  sim.complete();
  sim.install("1.1.1");  // behobene Version in dieselbe Partition
  TEST_ASSERT_FALSE(sim.nvs.rolledBack);
  sim.boot(ResetReason::kSoftware);
  TEST_ASSERT_EQUAL_STRING("app1", sim.running.c_str());
  TEST_ASSERT_TRUE(sim.complete());
  TEST_ASSERT_EQUAL_STRING("1.1.1", sim.nvs.confirmedVersion.c_str());
  TEST_ASSERT_FALSE(sim.diag.rolledBack);
}

void test_install_without_notify_is_detected() {
  Sim sim;
  sim.boot(ResetReason::kPowerOn);
  sim.complete();
  sim.install("1.1.0", /*notify=*/false);
  sim.boot(ResetReason::kSoftware);
  TEST_ASSERT_TRUE(sim.nvs.pendingVerify);
  TEST_ASSERT_EQUAL_STRING("app1", sim.nvs.pendingSlot.c_str());
  TEST_ASSERT_TRUE(sim.lastAttemptCounted);
  TEST_ASSERT_EQUAL(1, sim.nvs.attempts);
  TEST_ASSERT_TRUE(sim.diag.pendingVerify);
  sim.boot(ResetReason::kPanic);
  sim.boot(ResetReason::kPanic);
  sim.boot(ResetReason::kPanic);
  TEST_ASSERT_EQUAL(1, sim.rollbacks);
  // die Vorversion kommt ebenfalls im Zustand NEW hoch, gilt aber nicht als neues Bild
  TEST_ASSERT_FALSE(sim.nvs.pendingVerify);
  TEST_ASSERT_TRUE(sim.diag.rolledBack);
  TEST_ASSERT_EQUAL_STRING("app0", sim.running.c_str());
}

void test_install_without_notify_confirms() {
  Sim sim;
  sim.boot(ResetReason::kPowerOn);
  sim.complete();
  sim.install("1.1.0", false);
  sim.boot(ResetReason::kSoftware);
  TEST_ASSERT_TRUE(sim.complete());
  TEST_ASSERT_EQUAL_STRING("1.1.0", sim.nvs.confirmedVersion.c_str());
}

void test_new_image_with_same_version_is_not_pending() {
  BootState s;
  s.confirmedVersion = "1.0.0";
  BootContext ctx;
  ctx.reason = ResetReason::kSoftware;
  ctx.runningSlot = "app1";
  ctx.runningVersion = "1.0.0";
  ctx.newImageBoot = true;
  const BootDecision d = onBoot(s, ctx);
  TEST_ASSERT_FALSE(d.next.pendingVerify);
  TEST_ASSERT_FALSE(d.persist);
  ctx.runningVersion = "1.0.1";
  ctx.reason = ResetReason::kPanic;  // erster Start stürzt ab: Serie beginnt bei 1
  const BootDecision e = onBoot(s, ctx);
  TEST_ASSERT_TRUE(e.next.pendingVerify);
  TEST_ASSERT_EQUAL(1, e.next.failStreak);
  TEST_ASSERT_EQUAL(1, e.next.attempts);
}

// --- Absturzschleifen

void test_crash_loop_backoff_on_valid_image() {
  Sim sim;
  sim.boot(ResetReason::kPowerOn);
  sim.complete();
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRun), static_cast<int>(sim.boot(ResetReason::kPanic)));
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRun), static_cast<int>(sim.boot(ResetReason::kPanic)));
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kBackoff), static_cast<int>(sim.boot(ResetReason::kWatchdog)));
  TEST_ASSERT_EQUAL(3, sim.nvs.failStreak);
  // nach der Pause (Timer → Deep-Sleep-Reset) ein neuer Versuch
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRun), static_cast<int>(sim.boot(ResetReason::kDeepSleep)));
  TEST_ASSERT_EQUAL(3, sim.nvs.failStreak);  // Weckreset löscht die Serie nicht
  // stürzt wieder ab → sofort wieder Pause
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kBackoff), static_cast<int>(sim.boot(ResetReason::kPanic)));
  TEST_ASSERT_EQUAL(4, sim.nvs.failStreak);
  TEST_ASSERT_EQUAL(0, sim.rollbacks);  // bestätigtes Bild wird nie zurückgenommen
  // Zyklus klappt → Serie gelöscht
  sim.boot(ResetReason::kDeepSleep);
  sim.complete(false);
  TEST_ASSERT_EQUAL(0, sim.nvs.failStreak);
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRun), static_cast<int>(sim.boot(ResetReason::kPanic)));
}

void test_brownout_counts_but_does_not_back_off() {
  Sim sim;
  sim.boot(ResetReason::kPowerOn);
  sim.complete();
  for (int i = 0; i < 5; ++i) {
    TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRun), static_cast<int>(sim.boot(ResetReason::kBrownout)));
  }
  TEST_ASSERT_EQUAL(5, sim.nvs.failStreak);
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kBackoff), static_cast<int>(sim.boot(ResetReason::kPanic)));
}

void test_power_on_resets_crash_streak() {
  Sim sim;
  sim.boot(ResetReason::kPowerOn);
  sim.boot(ResetReason::kPanic);
  sim.boot(ResetReason::kPanic);
  sim.boot(ResetReason::kPanic);
  TEST_ASSERT_EQUAL(1, sim.backoffs);
  sim.boot(ResetReason::kPowerOn);  // Nutzer trennt den Akku
  TEST_ASSERT_EQUAL(0, sim.nvs.failStreak);
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRun), static_cast<int>(sim.boot(ResetReason::kPanic)));
}

void test_software_restart_keeps_streak() {
  Sim sim;
  sim.boot(ResetReason::kPowerOn);
  sim.boot(ResetReason::kPanic);
  sim.boot(ResetReason::kSoftware);
  sim.boot(ResetReason::kPanic);
  TEST_ASSERT_EQUAL(2, sim.nvs.failStreak);
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kBackoff), static_cast<int>(sim.boot(ResetReason::kPanic)));
}

void test_streak_is_capped() {
  BootState s;
  s.failStreak = 100;
  BootContext ctx;
  ctx.reason = ResetReason::kPanic;
  const BootDecision d = onBoot(s, ctx);
  TEST_ASSERT_EQUAL(100, d.next.failStreak);
  TEST_ASSERT_FALSE(d.persist);
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kBackoff), static_cast<int>(d.action));
  s.failStreak = -2;  // Müll im NVS
  ctx.reason = ResetReason::kDeepSleep;
  TEST_ASSERT_EQUAL(0, onBoot(s, ctx).next.failStreak);
}

void test_pending_image_crashing_is_never_backed_off() {
  // Mit Absturzserie aus der alten Version: das neue Bild bekommt trotzdem seine Versuche
  BootState s;
  s.failStreak = 7;
  s = onInstalled(s, "app1");
  s.failStreak = 7;
  BootContext ctx;
  ctx.reason = ResetReason::kPanic;
  ctx.runningSlot = "app1";
  ctx.previousAvailable = true;
  const BootDecision d = onBoot(s, ctx);
  TEST_ASSERT_EQUAL(static_cast<int>(BootAction::kRun), static_cast<int>(d.action));
  TEST_ASSERT_TRUE(d.attemptCounted);
}

// --- Exhaustiv: jede Folge von Reset-Gründen

void test_exhaustive_reset_sequences() {
  const ResetReason all[] = {ResetReason::kPowerOn, ResetReason::kDeepSleep, ResetReason::kBrownout,
                             ResetReason::kPanic,   ResetReason::kWatchdog,  ResetReason::kSoftware,
                             ResetReason::kOther};
  constexpr int n = 7;
  // Folgen der Länge 5 nach einem Update, ohne abgeschlossenen Zyklus
  for (int code = 0; code < n * n * n * n * n; ++code) {
    Sim sim;
    sim.boot(ResetReason::kPowerOn);
    sim.complete();
    sim.install("1.1.0");
    int c = code;
    for (int i = 0; i < 5; ++i) {
      sim.boot(all[c % n]);
      c /= n;
      // Invarianten
      TEST_ASSERT_TRUE(sim.nvs.attempts >= 0 && sim.nvs.attempts <= kMaxBootAttempts);
      TEST_ASSERT_TRUE(sim.nvs.pendingVerify || sim.nvs.attempts == 0);
      TEST_ASSERT_EQUAL(sim.nvs.pendingVerify, sim.diag.pendingVerify);
      TEST_ASSERT_TRUE(sim.diag.bootCount >= 1);
      if (sim.rollbacks > 0) {
        TEST_ASSERT_EQUAL_STRING("app0", sim.running.c_str());
        TEST_ASSERT_TRUE(sim.diag.rolledBack);
      }
    }
    // Spätestens der 4. Start schaltet zurück, nie mehr als einmal
    TEST_ASSERT_EQUAL(1, sim.rollbacks);
    TEST_ASSERT_EQUAL(0, sim.backoffs);  // die Vorversion startet ohne Absturzserie
  }
  // Gleiche Folgen, aber der erste Start schließt einen Zyklus ab → nie Rollback
  for (int code = 0; code < n * n * n * n; ++code) {
    Sim sim;
    sim.install("1.1.0");
    sim.boot(ResetReason::kSoftware);
    sim.complete();
    int c = code;
    for (int i = 0; i < 4; ++i) {
      sim.boot(all[c % n]);
      c /= n;
      TEST_ASSERT_FALSE(sim.diag.pendingVerify);
    }
    TEST_ASSERT_EQUAL(0, sim.rollbacks);
    TEST_ASSERT_EQUAL_STRING("app1", sim.running.c_str());
  }
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_reset_reason_names);
  RUN_TEST(test_unclean_resets);
  RUN_TEST(test_boot_count);
  RUN_TEST(test_diag_fields);
  RUN_TEST(test_valid_image_deep_sleep_no_writes);
  RUN_TEST(test_many_deep_sleep_wakes_never_roll_back);
  RUN_TEST(test_first_cycle_records_confirmed_version);
  RUN_TEST(test_install_marks_pending);
  RUN_TEST(test_update_confirms_after_first_cycle);
  RUN_TEST(test_cycle_without_drawing_does_not_confirm);
  RUN_TEST(test_confirms_on_third_attempt);
  RUN_TEST(test_rollback_after_three_panics);
  RUN_TEST(test_rollback_counts_watchdog_and_mixed_resets);
  RUN_TEST(test_power_loss_mid_verify);
  RUN_TEST(test_power_loss_three_times_rolls_back);
  RUN_TEST(test_brownout_loop_on_pending_image_rolls_back);
  RUN_TEST(test_rollback_without_previous_image_stays);
  RUN_TEST(test_rollback_switch_failed_retry_without_previous);
  RUN_TEST(test_bootloader_already_rolled_back);
  RUN_TEST(test_usb_flash_while_pending_is_not_a_rollback);
  RUN_TEST(test_pending_without_slot_counts_attempts);
  RUN_TEST(test_negative_attempts_are_repaired);
  RUN_TEST(test_second_update_after_rollback);
  RUN_TEST(test_install_without_notify_is_detected);
  RUN_TEST(test_install_without_notify_confirms);
  RUN_TEST(test_new_image_with_same_version_is_not_pending);
  RUN_TEST(test_crash_loop_backoff_on_valid_image);
  RUN_TEST(test_brownout_counts_but_does_not_back_off);
  RUN_TEST(test_power_on_resets_crash_streak);
  RUN_TEST(test_software_restart_keeps_streak);
  RUN_TEST(test_streak_is_capped);
  RUN_TEST(test_pending_image_crashing_is_never_backed_off);
  RUN_TEST(test_exhaustive_reset_sequences);
  return UNITY_END();
}
