// SPDX-License-Identifier: GPL-3.0-or-later
// Temperatur: Display-Schutz mit Hysterese, Akku-Korrektur in der Kälte, Update-Schwelle,
// Einbindung in runCycle und das Status-Objekt.
#include <ArduinoJson.h>
#include <cstring>
#include <unity.h>

#include "since_core.h"

using namespace since;

void setUp() {}
void tearDown() {}

static Temperature temp(float c) {
  Temperature t;
  t.known = true;
  t.celsius = c;
  return t;
}

static Epoch local(int y, int mo, int d, int h, int mi) {
  TimeZone tz;
  TimeZone::parse(kDefaultTz, &tz);
  return tz.toUtc(DateTime{y, mo, d, h, mi, 0});
}

static CycleInputs baseCycle() {
  CycleInputs ci;
  ci.config = defaultConfig();
  ci.config.name = "Mila";
  ci.config.occasion = "seit deiner Geburt";
  ci.config.hasEvent = true;
  ci.config.event = DateTime{2023, 3, 12, 8, 15, 0};
  ci.nowUtc = local(2026, 5, 26, 9, 0);
  ci.batteryMv = 3900;
  ci.temperature = temp(20.0f);
  return ci;
}

// --- Display-Schutz
static void test_display_range_and_hysteresis() {
  // Unbekannt sperrt nie
  TEST_ASSERT_FALSE(displayTemperatureBlocked(Temperature{}, false));
  TEST_ASSERT_FALSE(displayTemperatureBlocked(Temperature{}, true));
  // Grenzen gehören zum Bereich
  TEST_ASSERT_FALSE(displayTemperatureBlocked(temp(0.0f), false));
  TEST_ASSERT_FALSE(displayTemperatureBlocked(temp(50.0f), false));
  TEST_ASSERT_TRUE(displayTemperatureBlocked(temp(-0.25f), false));
  TEST_ASSERT_TRUE(displayTemperatureBlocked(temp(50.25f), false));
  TEST_ASSERT_TRUE(displayTemperatureBlocked(temp(-20.0f), false));
  // Hysterese: gesperrt bleibt gesperrt bis 2 °C bzw. 48 °C
  TEST_ASSERT_TRUE(displayTemperatureBlocked(temp(0.0f), true));
  TEST_ASSERT_TRUE(displayTemperatureBlocked(temp(1.75f), true));
  TEST_ASSERT_FALSE(displayTemperatureBlocked(temp(2.0f), true));
  TEST_ASSERT_TRUE(displayTemperatureBlocked(temp(48.25f), true));
  TEST_ASSERT_FALSE(displayTemperatureBlocked(temp(48.0f), true));
  TEST_ASSERT_FALSE(displayTemperatureBlocked(temp(20.0f), true));
}

// --- Akku-Korrektur
static void test_battery_compensation() {
  // Ohne Temperatur, ab 10 °C und ohne Akku unverändert
  TEST_ASSERT_EQUAL(3480, batteryCompensatedMv(3480, Temperature{}));
  TEST_ASSERT_EQUAL(3480, batteryCompensatedMv(3480, temp(10.0f)));
  TEST_ASSERT_EQUAL(3480, batteryCompensatedMv(3480, temp(35.0f)));
  TEST_ASSERT_EQUAL(2400, batteryCompensatedMv(2400, temp(-10.0f)));
  // 2 mV/°C unter 10 °C, höchstens 40 mV
  TEST_ASSERT_EQUAL(3482, batteryCompensatedMv(3480, temp(9.0f)));
  TEST_ASSERT_EQUAL(3500, batteryCompensatedMv(3480, temp(0.0f)));
  TEST_ASSERT_EQUAL(3520, batteryCompensatedMv(3480, temp(-10.0f)));
  TEST_ASSERT_EQUAL(3520, batteryCompensatedMv(3480, temp(-30.0f)));
  // monoton: kälter → nie weniger Korrektur, nie mehr als das Maximum
  int prev = 0;
  for (float c = 12.0f; c >= -25.0f; c -= 0.25f) {
    const int add = batteryCompensatedMv(3600, temp(c)) - 3600;
    TEST_ASSERT_TRUE(add >= prev);
    TEST_ASSERT_TRUE(add <= kBatteryTempCompMaxMv);
    prev = add;
  }
  // Konservativ: ein wirklich leerer Akku bleibt auch bei −20 °C kritisch
  TEST_ASSERT_TRUE(batteryLevel(batteryCompensatedMv(3400, temp(-20.0f)), BatteryLevel::kOk) ==
                   BatteryLevel::kCritical);
}

// Kein falsches „Bitte laden“ in der Kälte
static void test_cycle_cold_battery_not_critical() {
  CycleInputs ci = baseCycle();
  ci.batteryMv = 3480;  // ohne Korrektur kritisch
  ci.temperature = Temperature{};
  TEST_ASSERT_TRUE(runCycle(ci).level == BatteryLevel::kCritical);
  ci.temperature = temp(20.0f);
  TEST_ASSERT_TRUE(runCycle(ci).level == BatteryLevel::kCritical);
  ci.temperature = temp(2.0f);  // +16 mV → 3496, noch kritisch
  TEST_ASSERT_TRUE(runCycle(ci).level == BatteryLevel::kCritical);
  ci.temperature = temp(-5.0f);  // +30 mV → 3510
  const CycleResult r = runCycle(ci);
  TEST_ASSERT_TRUE(r.level == BatteryLevel::kLow);
  TEST_ASSERT_TRUE(r.model.kind != ScreenKind::kBatteryEmpty);
}

// --- runCycle: Display-Schutz
static void test_cycle_cold_keeps_image_and_retries_hourly() {
  CycleInputs ci = baseCycle();
  CycleResult r = runCycle(ci);
  TEST_ASSERT_TRUE(r.draw);
  TEST_ASSERT_FALSE(r.temperatureBlocked);
  const uint32_t shown = r.fingerprint;
  const Epoch normalWake = r.nextWakeUtc;
  TEST_ASSERT_TRUE(normalWake > ci.nowUtc + kDisplayTempRetryS);  // sonst wäre der Test sinnlos

  // Frost: nichts zeichnen, auch nicht erzwungen; stündlich erneut versuchen
  ci.lastFingerprint = shown;
  ci.temperature = temp(-5.0f);
  ci.forceRedraw = true;
  r = runCycle(ci);
  TEST_ASSERT_FALSE(r.draw);
  TEST_ASSERT_TRUE(r.temperatureBlocked);
  TEST_ASSERT_EQUAL_INT64(ci.nowUtc + kDisplayTempRetryS, r.nextWakeUtc);
  TEST_ASSERT_EQUAL_UINT32(0, r.fingerprint);  // erzwungenes Neuzeichnen bleibt vorgemerkt

  // Eine Stunde später: knapp über 0 °C, Hysterese hält die Sperre
  ci.forceRedraw = false;
  ci.lastFingerprint = r.fingerprint;
  ci.temperatureBlocked = r.temperatureBlocked;
  ci.nowUtc += kDisplayTempRetryS;
  ci.temperature = temp(1.0f);
  r = runCycle(ci);
  TEST_ASSERT_FALSE(r.draw);
  TEST_ASSERT_TRUE(r.temperatureBlocked);
  TEST_ASSERT_EQUAL_INT64(ci.nowUtc + kDisplayTempRetryS, r.nextWakeUtc);

  // Wieder warm: zeichnet sofort, Sperre aufgehoben, normaler Weckplan
  ci.lastFingerprint = r.fingerprint;
  ci.temperatureBlocked = r.temperatureBlocked;
  ci.nowUtc += kDisplayTempRetryS;
  ci.temperature = temp(20.0f);
  r = runCycle(ci);
  TEST_ASSERT_TRUE(r.draw);
  TEST_ASSERT_FALSE(r.temperatureBlocked);
  TEST_ASSERT_EQUAL_UINT32(shown, r.fingerprint);
  TEST_ASSERT_TRUE(r.nextWakeUtc > ci.nowUtc + kDisplayTempRetryS);
}

static void test_cycle_hot_and_changed_text_waits() {
  CycleInputs ci = baseCycle();
  ci.lastFingerprint = 1234;  // anderes Bild auf dem Panel → Text hat sich geändert
  ci.temperature = temp(55.0f);
  CycleResult r = runCycle(ci);
  TEST_ASSERT_FALSE(r.draw);
  TEST_ASSERT_TRUE(r.temperatureBlocked);
  TEST_ASSERT_EQUAL_UINT32(1234, r.fingerprint);  // unverändert → zeichnet später
  // 49 °C: noch gesperrt (Hysterese), 47 °C: zeichnet
  ci.temperatureBlocked = true;
  ci.temperature = temp(49.0f);
  TEST_ASSERT_FALSE(runCycle(ci).draw);
  ci.temperature = temp(47.0f);
  TEST_ASSERT_TRUE(runCycle(ci).draw);
}

static void test_cycle_unknown_temperature_unchanged() {
  CycleInputs ci = baseCycle();
  CycleResult warm = runCycle(ci);
  ci.temperature = Temperature{};
  ci.temperatureBlocked = true;  // alter Zustand ohne Messwert ignorieren
  CycleResult r = runCycle(ci);
  TEST_ASSERT_TRUE(r.draw);
  TEST_ASSERT_FALSE(r.temperatureBlocked);
  TEST_ASSERT_EQUAL_INT64(warm.nextWakeUtc, r.nextWakeUtc);
  TEST_ASSERT_EQUAL_UINT32(warm.fingerprint, r.fingerprint);
}

static void test_cycle_cold_critical_still_retries_hourly() {
  CycleInputs ci = baseCycle();
  ci.batteryMv = 3300;
  ci.temperature = temp(-15.0f);
  const CycleResult r = runCycle(ci);
  TEST_ASSERT_TRUE(r.level == BatteryLevel::kCritical);
  TEST_ASSERT_FALSE(r.draw);
  TEST_ASSERT_EQUAL_INT64(ci.nowUtc + kDisplayTempRetryS, r.nextWakeUtc);
}

// --- Update-Schwelle
static void test_update_temperature_gate() {
  TEST_ASSERT_TRUE(updateTemperatureOk(false, -30.0f));  // unbekannt sperrt nicht
  TEST_ASSERT_TRUE(updateTemperatureOk(true, 0.0f));
  TEST_ASSERT_TRUE(updateTemperatureOk(true, 20.0f));
  TEST_ASSERT_TRUE(updateTemperatureOk(true, 45.0f));
  TEST_ASSERT_FALSE(updateTemperatureOk(true, -0.25f));
  TEST_ASSERT_FALSE(updateTemperatureOk(true, 45.25f));
  TEST_ASSERT_FALSE(updateTemperatureOk(true, -10.0f));
}

// --- Status-Objekt
static void test_status_temperature() {
  DeviceStatus s;
  JsonDocument d;
  deserializeJson(d, statusJson(s));
  TEST_ASSERT_TRUE(d["temperatureC"].isNull());
  TEST_ASSERT_TRUE(d.as<JsonObject>()["temperatureC"].isNull());
  TEST_ASSERT_NOT_NULL(strstr(statusJson(s).c_str(), "\"temperatureC\":null"));
  s.temperatureKnown = true;
  s.temperatureC = 21.25f;
  deserializeJson(d, statusJson(s));
  TEST_ASSERT_TRUE(d["temperatureC"].is<float>());
  TEST_ASSERT_EQUAL_FLOAT(21.25f, d["temperatureC"].as<float>());
  s.temperatureC = -5.5f;
  deserializeJson(d, statusJson(s));
  TEST_ASSERT_EQUAL_FLOAT(-5.5f, d["temperatureC"].as<float>());
}

// --- Teil-Refresh nur ab 10 °C (Wellenform ohne Kälte-Kompensation)
static void test_partial_refresh_needs_warmth() {
  TEST_ASSERT_TRUE(partialRefreshAllowed(Temperature{}));  // ohne Messwert erlaubt
  TEST_ASSERT_TRUE(partialRefreshAllowed(temp(10.0f)));
  TEST_ASSERT_FALSE(partialRefreshAllowed(temp(9.75f)));

  // Zyklus 1: Voll-Refresh (Einschalten). Zyklus 2: eine Stunde später ändert sich nur die
  // Stundenanzeige → bei 20 °C Teil-Refresh, bei 5 °C Voll-Refresh mit eigenem Grund.
  CycleInputs ci = baseCycle();
  ci.config.showTime = true;
  ci.forceRedraw = true;
  const CycleResult first = runCycle(ci);
  TEST_ASSERT_TRUE(first.draw);
  ci.forceRedraw = false;
  ci.lastFingerprint = first.fingerprint;
  ci.refresh = first.refreshState;
  ci.nowUtc += 3600;
  const CycleResult warm = runCycle(ci);
  TEST_ASSERT_TRUE(warm.draw);
  TEST_ASSERT_TRUE(warm.refresh.mode == RefreshMode::kPartial);
  ci.temperature = temp(5.0f);
  const CycleResult cold = runCycle(ci);
  TEST_ASSERT_TRUE(cold.draw);
  TEST_ASSERT_TRUE(cold.refresh.mode == RefreshMode::kFull);
  TEST_ASSERT_TRUE(cold.refresh.reason == RefreshReason::kPartialDisallowed);
  TEST_ASSERT_EQUAL_STRING("partial_disallowed", refreshReasonName(cold.refresh.reason));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_display_range_and_hysteresis);
  RUN_TEST(test_battery_compensation);
  RUN_TEST(test_cycle_cold_battery_not_critical);
  RUN_TEST(test_cycle_cold_keeps_image_and_retries_hourly);
  RUN_TEST(test_cycle_hot_and_changed_text_waits);
  RUN_TEST(test_cycle_unknown_temperature_unchanged);
  RUN_TEST(test_cycle_cold_critical_still_retries_hourly);
  RUN_TEST(test_update_temperature_gate);
  RUN_TEST(test_status_temperature);
  RUN_TEST(test_partial_refresh_needs_warmth);
  return UNITY_END();
}
