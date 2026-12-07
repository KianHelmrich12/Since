// SPDX-License-Identifier: GPL-3.0-or-later
// Boot-Wächter: NVS, RTC-Speicher und OTA-Partitionen für since_core/boot.h.
// Schlüssel und Ablauf: siehe boot_guard.h.
#include "boot_guard.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_app_desc.h>
#include <esp_attr.h>
#include <esp_ota_ops.h>
#include <esp_sleep.h>
#include <esp_system.h>

#include <cstdio>
#include <string>

#include "board_ee04.h"
#include "boot.h"
#include "hw.h"

// Arduino-Core (esp32-hal-misc.c): ohne diese Funktion markiert initArduino() ein frisch
// installiertes Bild schon vor setup() als gültig. So bleibt es bis bootGuardOnStart()
// „PENDING_VERIFY“, und ein Absturz davor lässt den ESP-IDF-Bootloader zurückschalten.
extern "C" bool verifyRollbackLater() { return true; }

namespace {

constexpr const char* kNs = "since";
constexpr const char* kKeyPending = "bgPend";
constexpr const char* kKeyTries = "bgTries";
constexpr const char* kKeySlot = "bgSlot";
constexpr const char* kKeyOkImage = "bgOkVer";
constexpr const char* kKeyRolled = "bgRolled";
constexpr const char* kKeyFails = "bgFails";

constexpr uint32_t kRtcMagic = 0x51CEB007;

// Übersteht Software-, Panic-, Watchdog-Resets und Deep Sleep, nicht Stromverlust.
// RTC_DATA_ATTR würde bei jedem Reset außer Deep Sleep neu initialisiert.
struct RtcBoot {
  uint32_t magic;
  int32_t bootCount;
  uint32_t check;
};
RTC_NOINIT_ATTR RtcBoot g_rtc;

since::BootState g_state;
since::DiagStatus g_diag;
since::ResetReason g_reason = since::ResetReason::kOther;
bool g_started = false;

uint32_t rtcCheck(int32_t count) { return kRtcMagic ^ static_cast<uint32_t>(count) ^ 0xA5A5A5A5u; }

since::ResetReason mapReset(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return since::ResetReason::kPowerOn;
    case ESP_RST_DEEPSLEEP: return since::ResetReason::kDeepSleep;
    case ESP_RST_BROWNOUT:
    case ESP_RST_PWR_GLITCH: return since::ResetReason::kBrownout;
    case ESP_RST_PANIC:
    case ESP_RST_CPU_LOCKUP: return since::ResetReason::kPanic;
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return since::ResetReason::kWatchdog;
    case ESP_RST_SW: return since::ResetReason::kSoftware;
    default: return since::ResetReason::kOther;  // EXT, USB, JTAG, SDIO, EFUSE, UNKNOWN
  }
}

std::string imageId(const uint8_t* sha) {
  char buf[17];
  for (int i = 0; i < 8; ++i) snprintf(buf + 2 * i, 3, "%02x", sha[i]);
  return std::string(buf, 16);
}

since::BootState loadState() {
  since::BootState s;
  Preferences p;
  if (!p.begin(kNs, /*readOnly=*/true)) return s;  // Namespace fehlt: Werkszustand
  s.pendingVerify = p.getUChar(kKeyPending, 0) != 0;
  s.attempts = p.getUChar(kKeyTries, 0);
  s.pendingSlot = p.getString(kKeySlot, "").c_str();
  s.confirmedImage = p.getString(kKeyOkImage, "").c_str();
  s.rolledBack = p.getUChar(kKeyRolled, 0) != 0;
  s.failStreak = p.getUChar(kKeyFails, 0);
  p.end();
  return s;
}

bool saveState(const since::BootState& s) {
  Preferences p;
  if (!p.begin(kNs, /*readOnly=*/false)) return false;
  auto clamp = [](int v) { return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v)); };
  bool ok = p.putUChar(kKeyPending, s.pendingVerify ? 1 : 0) == 1;
  ok &= p.putUChar(kKeyTries, clamp(s.attempts)) == 1;
  ok &= p.putString(kKeySlot, s.pendingSlot.c_str()) == s.pendingSlot.size();
  ok &= p.putString(kKeyOkImage, s.confirmedImage.c_str()) == s.confirmedImage.size();
  ok &= p.putUChar(kKeyRolled, s.rolledBack ? 1 : 0) == 1;
  ok &= p.putUChar(kKeyFails, clamp(s.failStreak)) == 1;
  p.end();
  if (!ok) Serial.println("boot: NVS-Schreiben fehlgeschlagen");
  return ok;
}

// Andere OTA-Partition mit startbarem Bild (gültiger App-Header, nicht als defekt markiert)
const esp_partition_t* previousPartition(std::string* image) {
  const esp_partition_t* running = esp_ota_get_running_partition();
  const esp_partition_t* other = esp_ota_get_next_update_partition(nullptr);
  if (running == nullptr || other == nullptr || other == running) return nullptr;
  esp_app_desc_t desc;
  if (esp_ota_get_partition_description(other, &desc) != ESP_OK) return nullptr;
  esp_ota_img_states_t st;
  if (esp_ota_get_state_partition(other, &st) == ESP_OK &&
      (st == ESP_OTA_IMG_INVALID || st == ESP_OTA_IMG_ABORTED)) {
    return nullptr;
  }
  if (image != nullptr) *image = imageId(desc.app_elf_sha256);
  return other;
}

// Absturzschleife: 1 h schlafen. Panel-Versorgung aus, nur Tasten und Timer wecken (der
// RTC-INT kann von einem alten Alarm noch auf LOW hängen). Gedrückte/klemmende Tasten werden
// ausgenommen, sonst weckten sie sofort wieder.
[[noreturn]] void backoffSleep() {
  pinMode(board::kEpdPowerEnable, OUTPUT);
  hw::railOff();
  uint64_t mask = 0;
  for (int pin : {board::kKey0, board::kKey1, board::kKey2}) {
    pinMode(pin, INPUT);
    if (digitalRead(pin) == HIGH) mask |= 1ULL << pin;
  }
  if (mask != 0) esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_LOW);
  esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(since::kCrashBackoffS) * 1000000ULL);
  Serial.printf("boot: Absturzschleife, Pause %ld s\n", since::kCrashBackoffS);
  Serial.flush();
  esp_deep_sleep_start();
}

}  // namespace

void bootGuardOnStart() {
  g_reason = mapReset(esp_reset_reason());
  const esp_partition_t* running = esp_ota_get_running_partition();

  // ESP-IDF-Ebene: erster Start nach dem Umschalten? Dann sofort als gültig markieren; ab hier
  // übernimmt der Software-Wächter (3 Starts statt 1).
  bool newImage = false;
  esp_ota_img_states_t st;
  if (running != nullptr && esp_ota_get_state_partition(running, &st) == ESP_OK &&
      (st == ESP_OTA_IMG_NEW || st == ESP_OTA_IMG_PENDING_VERIFY)) {
    newImage = true;
    // pending = Bootloader wertet den Rollback-Zustand aus, new = er tut es nicht
    Serial.printf("boot: neues Bild, idf=%s\n", st == ESP_OTA_IMG_NEW ? "new" : "pending");
    if (esp_ota_mark_app_valid_cancel_rollback() != ESP_OK) {
      Serial.println("boot: Markieren als gültig fehlgeschlagen");
    }
  }

  since::BootContext ctx;
  ctx.reason = g_reason;
  ctx.runningSlot = running != nullptr ? running->label : "";
  ctx.runningImage = imageId(esp_app_get_description()->app_elf_sha256);
  const esp_partition_t* prev = previousPartition(&ctx.previousImage);
  ctx.previousAvailable = prev != nullptr;
  ctx.newImageBoot = newImage;
  ctx.volatileValid = g_rtc.magic == kRtcMagic && g_rtc.check == rtcCheck(g_rtc.bootCount);
  ctx.previousBootCount = g_rtc.bootCount;

  const since::BootState stored = loadState();
  since::BootDecision d = since::onBoot(stored, ctx);

  if (d.action == since::BootAction::kRollBack) {
    // Erst umschalten, dann speichern: fällt der Strom dazwischen aus, erkennt der nächste
    // Start den Rollback an der Partition.
    Serial.printf("boot: Bild unbestätigt nach %d Starts, zurück auf %s\n", stored.attempts,
                  prev->label);
    if (esp_ota_set_boot_partition(prev) == ESP_OK) {
      saveState(d.next);
      g_rtc.bootCount = d.bootCount;
      g_rtc.check = rtcCheck(d.bootCount);
      g_rtc.magic = kRtcMagic;
      Serial.flush();
      esp_restart();
    }
    Serial.println("boot: Umschalten fehlgeschlagen, bleibe");
    ctx.previousAvailable = false;
    d = since::onBoot(stored, ctx);
  }

  g_rtc.magic = kRtcMagic;
  g_rtc.bootCount = d.bootCount;
  g_rtc.check = rtcCheck(d.bootCount);
  if (d.persist) saveState(d.next);
  g_state = d.next;
  g_diag = d.diag;
  g_started = true;

  Serial.printf("boot: reset=%s count=%d pending=%d tries=%d rolledBack=%d fails=%d\n",
                g_diag.resetReason.c_str(), g_diag.bootCount, g_state.pendingVerify,
                g_state.attempts, g_state.rolledBack, g_state.failStreak);
  if (d.rollbackUnavailable) Serial.println("boot: Rollback fällig, aber keine Vorversion");
  if (d.action == since::BootAction::kBackoff) backoffSleep();
}

void bootGuardCycleCompleted(bool displayDrawn) {
  if (!g_started) return;
  const std::string image = imageId(esp_app_get_description()->app_elf_sha256);
  const since::CycleDecision c = since::onCycleCompleted(g_state, image, displayDrawn);
  if (c.persist) saveState(c.next);
  if (c.markValid) Serial.println("boot: neue Firmware bestätigt");
  g_state = c.next;
  g_diag = since::diagFor(g_state, g_reason, g_diag.bootCount);
}

bool bootGuardMarkPendingAfterInstall() {
  const esp_partition_t* boot = esp_ota_get_boot_partition();
  const esp_partition_t* running = esp_ota_get_running_partition();
  if (boot == nullptr || boot == running) return false;
  const since::BootState next = since::onInstalled(loadState(), boot->label);
  if (!saveState(next)) return false;
  g_state = next;
  return true;
}

since::DiagStatus bootGuardDiag() {
  if (!g_started) {
    since::DiagStatus d;
    d.resetReason = since::resetReasonName(mapReset(esp_reset_reason()));
    return d;
  }
  return g_diag;
}
