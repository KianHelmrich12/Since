// SPDX-License-Identifier: GPL-3.0-or-later
// Virtuelles since-Gerät für den Host. Bildet den Ablauf von src/main.cpp nach und nutzt
// dieselbe Logik (since::runCycle, since::callApi, since::handleRpc) und dasselbe Rendering
// (src/render.cpp) wie die Firmware, inklusive Teil-Refresh (since::decideRefresh): Ein
// Teil-Refresh übernimmt nur das Fenster ins Panelbild, so fallen zu kleine Fenster als
// stehengebliebene Pixel auf (geprüft, gezählt und im Protokoll gemeldet).
// Simuliert werden RTC (DS3231, inkl. Temperatursensor), Akku, NVS, Tasten, Setup-Modus,
// optional ein erfolgreicher NTP-Sync sowie Abstürze und zwei OTA-Partitionen für den
// Boot-Wächter (since::onBoot/onCycleCompleted wie src/boot_guard.cpp). Echte Updates kann
// der Emulator nicht (checkUpdate/startUpdate bleiben "unsupported").
//
// C-Schnittstelle für tools/emulator.py (ctypes). Rückgaben sind JSON-Strings, gültig bis
// zum nächsten Aufruf. Nicht threadsicher: der Aufrufer serialisiert.
#include <Adafruit_GFX.h>
#include <ArduinoJson.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <string>

#include "boot.h"
#include "render.h"
#include "since_core.h"

using namespace since;

namespace {

constexpr Epoch kRtcResetEpoch = 946684800;  // DS3231 nach Stromverlust: 2000-01-01
constexpr Epoch kSetupTimeoutS = kSetupTimeoutMs / 1000;

struct World {
  Epoch realUtc = 0;   // wahre Zeit der simulierten Welt
  int batteryMv = 4000;
  bool internet = false;  // WLAN mit Internet erreichbar (NTP)
  Temperature temperature{true, 20.0f};  // DS3231-Sensor (Umgebung im Gehäuse)
};

struct Rtc {
  Epoch offset = 0;  // RTC = real + offset
  bool lostPower = false;
};

struct Nvs {
  std::string configJson;  // mit Secrets, wie auf dem Gerät
  Epoch lastSync = 0;
  Epoch lastTry = 0;
};

// Zwei OTA-Partitionen. image = Kennung des Bildes (leer = keine Firmware), faulty = stürzt bei
// jedem Start vor dem Ende des Zyklus ab.
struct Slots {
  int running = 0;
  int boot = 0;  // Boot-Partition für den nächsten Start
  std::string image[2] = {"emu-1", ""};
  bool faulty[2] = {false, false};
  bool newImage = false;  // ESP-IDF-Zustand NEW nach dem Umschalten
  int counter = 1;
};

const char* slotName(int i) { return i == 1 ? "app1" : "app0"; }

struct SetupSession {
  bool active = false;
  std::string ssid, password, passkey;
  Epoch start = 0, lastActivity = 0;
  bool exitRequested = false;
};

World g_world;
Rtc g_rtc;
Nvs g_nvs;
SetupSession g_setup;
std::string g_statePath;
BootState g_boot;  // NVS-Schlüssel bg* (übersteht Werksreset wie auf dem Gerät)
Slots g_slots;
DiagStatus g_diag;
ResetReason g_reason = ResetReason::kPowerOn;
// RTC_NOINIT-Speicher: Startzähler (übersteht Resets, nicht Stromverlust)
int g_bootCount = 0;
bool g_bootCountValid = false;
int g_crashesLeft = 0;  // simulierte Absturzschleife: so viele Starts stürzen noch ab
// RTC-Slow-Memory (überlebt Deep Sleep, nicht Stromverlust)
uint32_t g_lastFingerprint = 0;
BatteryLevel g_level = BatteryLevel::kOk;
bool g_temperatureBlocked = false;
Epoch g_nextWake = 0;
bool g_drawnOnce = false;
RefreshState g_refresh;  // Teil-Refresh: Panelzustand wie g_refreshBlob in main.cpp

// Teil-Refresh-Statistik (nur Emulator)
struct RefreshStats {
  long fulls = 0, partials = 0, mismatches = 0;
  bool lastValid = false;
  RefreshDecision last;
};
RefreshStats g_stats;

GFXcanvas1 g_canvas(render::kWidth, render::kHeight);   // Panel
GFXcanvas1 g_scratch(render::kWidth, render::kHeight);  // neues Bild vor dem Refresh
std::mt19937 g_rng(0x51CE);
std::string g_out;
std::string g_log;

Epoch rtcNow() { return g_world.realUtc + g_rtc.offset; }

void log(const std::string& s) {
  if (!g_log.empty()) g_log += "\n";
  g_log += s;
}

void persist() {
  if (g_statePath.empty()) return;
  JsonDocument d;
  d["config"] = g_nvs.configJson;
  d["lastSync"] = g_nvs.lastSync;
  d["lastTry"] = g_nvs.lastTry;
  JsonObject b = d["boot"].to<JsonObject>();
  b["pending"] = g_boot.pendingVerify;
  b["tries"] = g_boot.attempts;
  b["slot"] = g_boot.pendingSlot;
  b["okImage"] = g_boot.confirmedImage;
  b["rolledBack"] = g_boot.rolledBack;
  b["fails"] = g_boot.failStreak;
  JsonObject sl = d["slots"].to<JsonObject>();
  sl["running"] = g_slots.running;
  sl["boot"] = g_slots.boot;
  sl["counter"] = g_slots.counter;
  for (int i = 0; i < 2; ++i) {
    sl["image"][i] = g_slots.image[i];
    sl["faulty"][i] = g_slots.faulty[i];
  }
  std::ofstream f(g_statePath);
  serializeJsonPretty(d, f);
}

Config loadConfig() {
  Config c = defaultConfig();
  if (!g_nvs.configJson.empty()) {
    Config cand = defaultConfig();
    if (applyJson(g_nvs.configJson, &cand).ok()) c = cand;
  }
  return c;
}

bool saveConfig(const Config& c) {
  if (!validate(c).empty()) return false;
  g_nvs.configJson = toJson(c, true);
  persist();
  return true;
}

class EmuHooks : public DeviceHooks {
 public:
  Config loadConfig() override { return ::loadConfig(); }
  bool saveConfig(const Config& c) override { return ::saveConfig(c); }
  bool setTime(Epoch utc) override {
    g_rtc.offset = utc - g_world.realUtc;
    g_rtc.lostPower = false;
    log("RTC gestellt");
    return true;
  }
  DeviceStatus status() override {
    DeviceStatus s;
    s.fw = "emulator";
    s.name = g_setup.ssid.empty() ? "since-EMU0" : g_setup.ssid;
    s.batteryMv = g_world.batteryMv;
    s.batteryPercent = batteryPercent(g_world.batteryMv);
    s.charging = -1;
    s.rtcOk = true;
    s.rtcLostPower = g_rtc.lostPower;
    s.nowUtc = rtcNow();
    s.lastSync = g_nvs.lastSync;
    s.diag = g_diag;
    s.temperatureKnown = g_world.temperature.known;
    s.temperatureC = g_world.temperature.celsius;
    const Epoch idle = g_world.realUtc - g_setup.lastActivity;
    s.setupRemainingS = g_setup.active && idle < kSetupTimeoutS ? static_cast<int>(kSetupTimeoutS - idle) : 0;
    return s;
  }
  void requestRedraw() override {}
  void requestExitSetup() override { g_setup.exitRequested = true; }
  void touch() override { g_setup.lastActivity = g_world.realUtc; }
};
EmuHooks g_hooks;

void modelJson(JsonObject o, const ScreenModel& m) {
  static const char* kKinds[] = {"standard", "minimal", "milestone", "battery", "setup", "settime", "welcome"};
  o["kind"] = kKinds[static_cast<int>(m.kind)];
  o["title"] = m.title;
  o["subtitle"] = m.subtitle;
  o["headline"] = m.headline;
  o["line1"] = m.line1;
  o["line2"] = m.line2;
  o["banner"] = m.banner;
  o["batteryPercent"] = m.batteryPercent;
}

const char* result(bool drawn, const ScreenModel* m) {
  JsonDocument d;
  d["drawn"] = drawn;
  d["setup"] = g_setup.active;
  d["nextWakeUtc"] = g_setup.active ? 0 : g_nextWake;
  d["rtcUtc"] = rtcNow();
  d["rtcLostPower"] = g_rtc.lostPower;
  d["level"] = static_cast<int>(g_level);
  d["temperatureBlocked"] = g_temperatureBlocked;
  if (m != nullptr) modelJson(d["screen"].to<JsonObject>(), *m);
  if (drawn && g_stats.lastValid) {
    JsonObject rf = d["refresh"].to<JsonObject>();
    const RefreshDecision& rd = g_stats.last;
    rf["mode"] = rd.mode == RefreshMode::kFull ? "full" : "partial";
    rf["reason"] = refreshReasonName(rd.reason);
    JsonArray w = rf["rect"].to<JsonArray>();
    w.add(rd.window.x);
    w.add(rd.window.y);
    w.add(rd.window.w);
    w.add(rd.window.h);
    rf["partialsSinceFull"] = g_refresh.partialsSinceFull;
  }
  JsonObject st = d["refreshStats"].to<JsonObject>();
  st["fulls"] = g_stats.fulls;
  st["partials"] = g_stats.partials;
  st["mismatches"] = g_stats.mismatches;
  d["log"] = g_log;
  g_log.clear();
  g_out.clear();
  serializeJson(d, g_out);
  return g_out.c_str();
}

// Zeichnet wie display::show(): FULL ersetzt das ganze Panelbild, PARTIAL nur das Fenster.
// Danach muss das Panel exakt dem neuen Bild entsprechen, sonst war das Fenster zu klein.
void draw(const ScreenModel& m, const RefreshDecision& d) {
  render::draw(g_scratch, m);
  const int stride = (render::kWidth + 7) / 8;
  if (d.mode == RefreshMode::kPartial && !d.window.empty()) {
    const Rect w = alignToController(d.window);
    for (int y = w.y; y < w.y + w.h; ++y) {
      std::memcpy(g_canvas.getBuffer() + y * stride + w.x / 8,
                  g_scratch.getBuffer() + y * stride + w.x / 8, w.w / 8);
    }
    ++g_stats.partials;
  } else {
    std::memcpy(g_canvas.getBuffer(), g_scratch.getBuffer(), stride * render::kHeight);
    ++g_stats.fulls;
  }
  g_stats.last = d;
  g_stats.lastValid = true;
  long stale = 0;
  for (int i = 0; i < stride * render::kHeight; ++i) {
    stale += __builtin_popcount(static_cast<unsigned>(g_canvas.getBuffer()[i] ^ g_scratch.getBuffer()[i]));
  }
  if (stale > 0) {
    ++g_stats.mismatches;
    log("FEHLER Teil-Refresh: " + std::to_string(stale) + " Pixel außerhalb des Fensters veraltet");
  }
  g_drawnOnce = true;
  const Rect& w = d.window;
  log("Display neu gezeichnet (" + m.title + ", " +
      (d.mode == RefreshMode::kFull
           ? std::string("voll: ") + refreshReasonName(d.reason)
           : "Teil-Refresh " + std::to_string(w.x) + "," + std::to_string(w.y) + " " +
                 std::to_string(w.w) + "×" + std::to_string(w.h) + ", " +
                 std::to_string(g_refresh.partialsSinceFull) + " seit voll") +
      ")");
}

// Setup-Screen wie runSetup(): immer voll, danach ist der Zustand ungültig (main.cpp)
void drawFull(const ScreenModel& m) {
  RefreshDecision d;
  d.reason = RefreshReason::kSpecialScreen;
  g_refresh = RefreshState();
  draw(m, d);
}

// Ein Start der Firmware bis vor den Zyklus, wie bootGuardOnStart(). Rückgabe true, wenn der
// Zyklus laufen soll; false bei Pause (Absturzschleife).
bool bootGuard(ResetReason reason) {
  for (int guard = 0; guard < 16; ++guard) {
    const bool switched = g_slots.running != g_slots.boot;
    g_slots.running = g_slots.boot;
    if (reason == ResetReason::kPowerOn) g_bootCountValid = false;
    const int other = 1 - g_slots.running;
    BootContext ctx;
    ctx.reason = reason;
    ctx.runningSlot = slotName(g_slots.running);
    ctx.runningImage = g_slots.image[g_slots.running];
    ctx.previousAvailable = !g_slots.image[other].empty();
    ctx.previousImage = g_slots.image[other];
    ctx.newImageBoot = switched && g_slots.newImage;
    ctx.volatileValid = g_bootCountValid;
    ctx.previousBootCount = g_bootCount;
    g_slots.newImage = false;
    const BootDecision d = onBoot(g_boot, ctx);
    g_reason = reason;
    g_boot = d.next;
    g_bootCount = d.bootCount;
    g_bootCountValid = true;
    g_diag = d.diag;
    persist();
    std::string line = std::string("Start: ") + resetReasonName(reason) + ", " + ctx.runningSlot +
                       " (" + ctx.runningImage + ")";
    if (d.attemptCounted) line += ", unbestätigt, Versuch " + std::to_string(g_boot.attempts);
    log(line);
    if (d.action == BootAction::kRollBack) {
      log(std::string("Boot-Wächter: nicht bestätigt nach ") + std::to_string(kMaxBootAttempts) +
          " Starts, Rollback auf " + slotName(other));
      g_slots.boot = other;
      g_slots.newImage = true;
      reason = ResetReason::kSoftware;
      continue;
    }
    if (d.rollbackUnavailable) log("Boot-Wächter: Rollback fällig, aber keine Vorversion");
    if (d.action == BootAction::kBackoff) {
      log("Boot-Wächter: Absturzschleife, Pause " + std::to_string(kCrashBackoffS / 60) + " min");
      g_nextWake = g_world.realUtc + kCrashBackoffS;
      return false;
    }
    if (g_slots.faulty[g_slots.running] || g_crashesLeft > 0) {
      if (g_crashesLeft > 0) --g_crashesLeft;
      log(g_slots.faulty[g_slots.running] ? "Absturz (fehlerhafte Firmware), Neustart"
                                          : "Absturz (Panic), Neustart");
      g_lastFingerprint = 0;  // RTC_DATA_ATTR wird nach Panic neu initialisiert
      g_level = BatteryLevel::kOk;
      g_temperatureBlocked = false;
      g_refresh = RefreshState();
      reason = ResetReason::kPanic;
      continue;
    }
    return true;
  }
  return false;
}

std::string randomDigits() {
  return randomPasskey([]() { return static_cast<uint32_t>(g_rng()); });
}

const char* enterSetup() {
  const Config cfg = loadConfig();
  g_setup = SetupSession();
  g_setup.active = true;
  g_setup.ssid = "since-EMU0";
  g_setup.password = cfg.portalSecure ? randomWifiPassword([]() { return static_cast<uint32_t>(g_rng()); }) : "";
  g_setup.passkey = randomDigits();
  g_setup.start = g_setup.lastActivity = g_world.realUtc;

  ScreenInputs in;
  in.config = cfg;
  in.nowUtc = rtcNow();
  in.batteryMv = g_world.batteryMv;
  in.battery = g_level;
  in.setupMode = true;
  in.setup.ssid = g_setup.ssid;
  in.setup.password = g_setup.password;
  in.setup.passkey = g_setup.passkey;
  const ScreenModel m = buildScreen(in);
  drawFull(m);
  g_lastFingerprint = 0;
  log("Setup-Modus: Hotspot " + g_setup.ssid + " + BLE aktiv");
  return result(true, &m);
}

// Normaler Zyklus wie in main.cpp nach der Tastenauswertung
const char* cycle(bool force, bool brownout) {
  Config cfg = loadConfig();
  bool lost = g_rtc.lostPower;
  Epoch now = rtcNow();
  const int levelMv = batteryCompensatedMv(g_world.batteryMv, g_world.temperature);
  const bool critical = batteryLevel(levelMv, g_level) == BatteryLevel::kCritical || brownout;
  if (!critical && isSyncDue(cfg, now, g_nvs.lastSync, g_nvs.lastTry, lost)) {
    if (g_world.internet) {
      g_rtc.offset = 0;
      g_rtc.lostPower = false;
      lost = false;
      now = rtcNow();
      g_nvs.lastSync = g_nvs.lastTry = now;
      log("NTP-Sync erfolgreich");
    } else {
      g_nvs.lastTry = now;
      log("NTP-Sync fehlgeschlagen (kein Internet)");
    }
    persist();
  }
  CycleInputs ci;
  ci.config = cfg;
  ci.nowUtc = now;
  ci.rtcLostPower = lost;
  ci.batteryMv = g_world.batteryMv;
  ci.previousLevel = g_level;
  ci.brownout = brownout;
  ci.forceRedraw = force || !g_drawnOnce;
  ci.lastFingerprint = g_lastFingerprint;
  ci.temperature = g_world.temperature;
  ci.temperatureBlocked = g_temperatureBlocked;
  ci.refresh = g_refresh;  // Teil-Refresh wie main.cpp
  ci.layout = render::layout;
  const CycleResult r = runCycle(ci);
  g_level = r.level;
  g_lastFingerprint = r.fingerprint;
  g_temperatureBlocked = r.temperatureBlocked;
  if (r.draw) {
    g_refresh = r.refreshState;
    draw(r.model, r.refresh);
  } else if (r.temperatureBlocked) {
    log("Temperatur außerhalb 0–50 °C: altes Bild bleibt, neuer Versuch in 1 h");
  } else {
    log("Text unverändert, kein Neuzeichnen");
  }
  // Boot-Wächter wie bootGuardCycleCompleted() in main.cpp
  const CycleDecision cd = onCycleCompleted(g_boot, g_slots.image[g_slots.running], r.draw);
  if (cd.markValid) log("Boot-Wächter: neue Firmware bestätigt");
  g_boot = cd.next;
  g_diag = diagFor(g_boot, g_reason, g_bootCount);
  if (cd.persist) persist();
  // nextWake ist RTC-Zeit; in Weltzeit umrechnen
  g_nextWake = r.nextWakeUtc - g_rtc.offset;
  return result(r.draw, &r.model);
}

}  // namespace

extern "C" {

void emu_init(const char* statePath) {
  g_canvas.fillScreen(0xFFFF);  // neues Panel: weiß
  g_statePath = statePath ? statePath : "";
  g_nvs = Nvs();
  std::ifstream f(g_statePath);
  if (f) {
    std::stringstream ss;
    ss << f.rdbuf();
    JsonDocument d;
    if (deserializeJson(d, ss.str()) == DeserializationError::Ok) {
      g_nvs.configJson = d["config"] | "";
      g_nvs.lastSync = d["lastSync"] | 0;
      g_nvs.lastTry = d["lastTry"] | 0;
      JsonObject b = d["boot"];
      g_boot.pendingVerify = b["pending"] | false;
      g_boot.attempts = b["tries"] | 0;
      g_boot.pendingSlot = b["slot"] | "";
      g_boot.confirmedImage = b["okImage"] | "";
      g_boot.rolledBack = b["rolledBack"] | false;
      g_boot.failStreak = b["fails"] | 0;
      JsonObject sl = d["slots"];
      if (!sl.isNull()) {
        g_slots.running = (sl["running"] | 0) == 1 ? 1 : 0;
        g_slots.boot = (sl["boot"] | 0) == 1 ? 1 : 0;
        g_slots.counter = sl["counter"] | 1;
        for (int i = 0; i < 2; ++i) {
          g_slots.image[i] = sl["image"][i] | "";
          g_slots.faulty[i] = sl["faulty"][i] | false;
        }
      }
    }
  }
}

void emu_set_world(long long realUtc, int batteryMv, int internet) {
  g_world.realUtc = realUtc;
  g_world.batteryMv = batteryMv;
  g_world.internet = internet != 0;
}

// Temperatur am DS3231-Sensor; known = 0: RTC liefert keinen Messwert
void emu_set_temperature(double celsius, int known) {
  g_world.temperature.known = known != 0;
  g_world.temperature.celsius = static_cast<float>(celsius);
}

// Knopfzelle raus: DS3231 verliert die Zeit und setzt OSF
void emu_rtc_lose_power() {
  g_rtc.offset = kRtcResetEpoch - g_world.realUtc;
  g_rtc.lostPower = true;
}

// Akku/USB komplett getrennt und wieder verbunden (RTC läuft auf der Knopfzelle weiter)
void emu_power_cycle() {
  g_lastFingerprint = 0;
  g_level = BatteryLevel::kOk;
  g_temperatureBlocked = false;
  g_refresh = RefreshState();
  g_setup = SetupSession();
}

// reason: power_on, rtc_alarm, timer, key0, key0_hold, key1, key2, brownout
const char* emu_wake(const char* reasonC) {
  const std::string reason = reasonC ? reasonC : "";
  log("Aufwachen: " + reason);
  if (g_setup.active) return result(false, nullptr);  // im Setup reagiert die Firmware nicht
  if (reason == "power_on") emu_power_cycle();
  const ResetReason rr = reason == "power_on"   ? ResetReason::kPowerOn
                         : reason == "brownout" ? ResetReason::kBrownout
                                                : ResetReason::kDeepSleep;
  if (!bootGuard(rr)) return result(false, nullptr);
  if (reason == "key0_hold") {
    g_nvs = Nvs();
    persist();
    emu_power_cycle();
    log("Werksreset (Taste 1, 10 s)");
    return cycle(true, false);
  }
  if (reason == "key0") return enterSetup();
  if (reason == "key2") {
    Config c = loadConfig();
    c.layout = c.layout == Layout::kStandard ? Layout::kMinimal : Layout::kStandard;
    saveConfig(c);
    log(std::string("Layout: ") + layoutName(c.layout));
  }
  return cycle(reason == "power_on" || reason == "key1", reason == "brownout");
}

// Absturz simulieren: Panic → Neustart. Danach läuft der Start wie nach einem echten Panic
// (Boot-Wächter zählt, Zyklus mit Neuzeichnen, da der Weckgrund „Einschalten“ ist).
// times > 1: Absturzschleife, auch die nächsten times-1 Starts stürzen ab.
const char* emu_crash(int times) {
  log("Absturz (Panic), Neustart");
  g_crashesLeft = times > 1 ? times - 1 : 0;
  g_setup = SetupSession();
  g_lastFingerprint = 0;
  g_level = BatteryLevel::kOk;
  g_temperatureBlocked = false;
  g_refresh = RefreshState();
  const bool run = bootGuard(ResetReason::kPanic);
  g_crashesLeft = 0;  // nach einer Pause läuft der nächste Start wieder normal
  if (!run) return result(false, nullptr);
  return cycle(true, false);
}

// Update simulieren: neues Bild in die andere Partition, als unbestätigt markieren
// (bootGuardMarkPendingAfterInstall) und neu starten. faulty: das Bild stürzt bei jedem Start ab.
const char* emu_install_image(int faulty) {
  const int target = 1 - g_slots.running;
  g_slots.image[target] = "emu-" + std::to_string(++g_slots.counter);
  g_slots.faulty[target] = faulty != 0;
  g_slots.boot = target;
  g_slots.newImage = true;
  g_boot = onInstalled(g_boot, slotName(target));
  persist();
  log(std::string("Update installiert: ") + g_slots.image[target] + " in " + slotName(target) +
      (faulty ? " (fehlerhaft)" : "") + ", Neustart");
  g_setup = SetupSession();
  g_lastFingerprint = 0;
  g_level = BatteryLevel::kOk;
  g_temperatureBlocked = false;
  g_refresh = RefreshState();
  if (!bootGuard(ResetReason::kSoftware)) return result(false, nullptr);
  return cycle(true, false);
}

// Boot-Wächter-Zustand: status.diag plus interne Felder für Anzeige und Tests
const char* emu_diag() {
  JsonDocument d;
  d["resetReason"] = g_diag.resetReason;
  d["bootCount"] = g_diag.bootCount;
  d["rolledBack"] = g_diag.rolledBack;
  d["pendingVerify"] = g_diag.pendingVerify;
  d["attempts"] = g_boot.attempts;
  d["failStreak"] = g_boot.failStreak;
  d["slot"] = slotName(g_slots.running);
  d["image"] = g_slots.image[g_slots.running];
  g_out.clear();
  serializeJson(d, g_out);
  return g_out.c_str();
}

// Regelmäßig im Setup-Modus aufrufen: beendet ihn bei „Fertig“, Timeout oder Obergrenze.
const char* emu_setup_tick() {
  if (!g_setup.active) return result(false, nullptr);
  const Epoch idle = g_world.realUtc - g_setup.lastActivity;
  const Epoch total = g_world.realUtc - g_setup.start;
  SetupProgress p;  // gleiche Regel wie runSetup() in main.cpp; Updates sind nicht emuliert
  p.exitRequested = g_setup.exitRequested;
  p.idleMs = static_cast<uint32_t>(idle * 1000);
  p.totalMs = static_cast<uint32_t>(total * 1000);
  if (!setupShouldEnd(p)) return result(false, nullptr);
  log(g_setup.exitRequested ? "Setup beendet (Fertig)" : "Setup beendet (Timeout)");
  g_setup = SetupSession();
  return cycle(true, false);
}

const char* emu_setup_info() {
  JsonDocument d;
  d["active"] = g_setup.active;
  d["ssid"] = g_setup.ssid;
  d["password"] = g_setup.password;
  d["passkey"] = g_setup.passkey;
  g_out.clear();
  serializeJson(d, g_out);
  return g_out.c_str();
}

// Portal-API: op wie in api.h, zusätzlich factoryReset und ota. Antwort {"http":…,"body":…}
const char* emu_api(const char* opC, const char* params, const char* code) {
  const std::string op = opC ? opC : "";
  JsonDocument d;
  if (!g_setup.active) {
    d["http"] = 503;
    d["body"] = "{\"error\":\"hotspot_off\"}";
  } else if (op == "factoryReset" || op == "ota") {
    g_hooks.touch();
    if (code == nullptr || g_setup.passkey != code) {
      d["http"] = 403;
      d["body"] = "{\"error\":\"unauthorized\"}";
    } else if (op == "ota") {
      d["http"] = 501;
      d["body"] = "{\"error\":\"ota_not_emulated\"}";
    } else {
      g_nvs = Nvs();
      persist();
      g_setup = SetupSession();
      emu_power_cycle();
      log("Werksreset über das Portal");
      cycle(true, false);
      d["http"] = 200;
      d["body"] = "{}";
    }
  } else {
    const ApiResponse r = callApi(g_hooks, op, params ? params : "{}");
    d["http"] = r.httpStatus();
    d["body"] = r.body;
  }
  g_out.clear();
  serializeJson(d, g_out);
  return g_out.c_str();
}

// BLE-RPC (wie handleRpc auf dem Gerät), nur im Setup-Modus
const char* emu_rpc(const char* request) {
  if (!g_setup.active) {
    g_out = "{\"id\":null,\"ok\":false,\"error\":\"ble_off\"}";
    return g_out.c_str();
  }
  g_out = handleRpc(g_hooks, request ? request : "");
  return g_out.c_str();
}

// 1-bit-Bildspeicher 800×480, zeilenweise, MSB zuerst, Bit 1 = weiß
const uint8_t* emu_framebuffer() { return g_canvas.getBuffer(); }
int emu_framebuffer_size() { return render::kWidth * render::kHeight / 8; }

// Zeichenabdeckung aller Gerätefonts prüfen (siehe render::missingGlyphs)
const char* emu_missing_glyphs(const char* utf8) {
  std::string report;
  render::missingGlyphs(g_canvas, utf8 ? utf8 : "", &report);
  g_out = report;
  return g_out.c_str();
}

}  // extern "C"
