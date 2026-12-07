// SPDX-License-Identifier: GPL-3.0-or-later
// Refresh-Strategie (since_core/refresh.h): FULL vs. PARTIAL, Schmutz-Rechteck, Zähler,
// Persistenz im RTC-Speicher und das Zusammenspiel mit since::runCycle.
#include <unity.h>

#include <cstring>
#include <vector>

#include "since_core.h"

using namespace since;

static TimeZone tz;

void setUp() { TimeZone::parse(kDefaultTz, &tz); }
void tearDown() {}

static Epoch local(int y, int mo, int d, int h, int mi, int s = 0) {
  return tz.toUtc(DateTime{y, mo, d, h, mi, s});
}

static int secondOfDay(Epoch utc) {
  const DateTime l = tz.toLocal(utc);
  return l.hour * 3600 + l.minute * 60 + l.second;
}

static ScreenModel standard(const std::string& headline = "3 Jahre · 2 Monate · 14 Tage") {
  ScreenModel m;
  m.kind = ScreenKind::kStandard;
  m.title = "Mila";
  m.subtitle = "seit deiner Geburt";
  m.headline = headline;
  m.line1 = "seit 12.03.2023, 08:15";
  m.line2 = "1.171 Tage · 167 Wochen";
  m.batteryPercent = 80;
  return m;
}

// Feste Testlayouts: jedes Feld eine eigene Zeile, Länge abhängig vom Text.
static Rect fakeRect(int row, const std::string& s, int x = 100) {
  if (s.empty()) return Rect{};
  return Rect{x + row, 20 + row * 50, static_cast<int>(s.size()) * 10, 30};
}
static void fakeLayout(const ScreenModel& m, FieldRects* out) {
  *out = FieldRects();
  (*out)[Field::kSubtitle] = fakeRect(0, m.subtitle);
  (*out)[Field::kTitle] = fakeRect(1, m.title);
  (*out)[Field::kHeadline] = fakeRect(3, m.headline);
  (*out)[Field::kLine1] = fakeRect(5, m.line1);
  (*out)[Field::kLine2] = fakeRect(6, m.line2);
  if (!m.banner.empty()) (*out)[Field::kBanner] = Rect{0, 396, 800, 84};
  if (m.batteryPercent >= 0) (*out)[Field::kBattery] = Rect{731, 14, 45, 18};
}

// Zustand: Panel zeigt shown, letzter Voll-Refresh um lastFull, n Teil-Refreshes seitdem
static RefreshState state(const ScreenModel& shown, Epoch lastFull, int partials) {
  RefreshState s;
  s.valid = true;
  s.shown = shown;
  s.lastFullUtc = lastFull;
  s.partialsSinceFull = static_cast<uint16_t>(partials);
  return s;
}

static RefreshInputs inputs(const RefreshState& s, const ScreenModel& next, Epoch now) {
  RefreshInputs in;
  in.state = s;
  in.next = next;
  in.nowUtc = now;
  in.localSecondOfDay = secondOfDay(now);
  in.layout = fakeLayout;
  return in;
}

static void assertFull(const RefreshDecision& d, RefreshReason why) {
  TEST_ASSERT_TRUE_MESSAGE(d.mode == RefreshMode::kFull, "erwartet FULL");
  TEST_ASSERT_EQUAL_STRING(refreshReasonName(why), refreshReasonName(d.reason));
}

static void assertPartial(const RefreshDecision& d) {
  TEST_ASSERT_EQUAL_STRING("partial", refreshReasonName(d.reason));
  TEST_ASSERT_TRUE(d.mode == RefreshMode::kPartial);
  TEST_ASSERT_FALSE(d.window.empty());
  TEST_ASSERT_EQUAL(0, d.window.x % kRefreshAlignX);
  TEST_ASSERT_EQUAL(0, d.window.w % kRefreshAlignX);
  TEST_ASSERT_TRUE(d.window.x >= 0 && d.window.y >= 0);
  TEST_ASSERT_TRUE(d.window.x + d.window.w <= kRefreshWidth);
  TEST_ASSERT_TRUE(d.window.y + d.window.h <= kRefreshHeight);
}

// --- Grundregeln ----------------------------------------------------------------------
static void test_partial_for_small_text_change() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  const RefreshState s = state(standard(), now - 3600, 1);
  const RefreshDecision d = decideRefresh(inputs(s, standard("3 Jahre · 2 Monate · 15 Tage"), now));
  assertPartial(d);
  TEST_ASSERT_EQUAL_UINT32(1u << static_cast<int>(Field::kHeadline), d.fields);
}

static void test_unknown_content_is_full() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  RefreshState s = state(standard(), now - 3600, 1);
  s.valid = false;
  assertFull(decideRefresh(inputs(s, standard("x"), now)), RefreshReason::kUnknownContent);
  // Standardzustand (Einschalten) ist ungültig
  assertFull(decideRefresh(inputs(RefreshState(), standard(), now)), RefreshReason::kUnknownContent);
}

static void test_forced_is_full() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  RefreshInputs in = inputs(state(standard(), now - 3600, 1), standard("x"), now);
  in.force = true;
  assertFull(decideRefresh(in), RefreshReason::kForced);
  // auch ohne Änderung
  in.next = standard();
  assertFull(decideRefresh(in), RefreshReason::kForced);
}

static void test_special_screens_are_full() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  ScreenModel setup;
  setup.kind = ScreenKind::kSetup;
  setup.title = "Einrichtung";
  setup.qr = "WIFI:T:nopass;S:since-1234;;";
  ScreenModel setup2 = setup;
  setup2.line2 = "Code: 123456";
  // Setup → Setup (gleiche Art) bleibt FULL
  assertFull(decideRefresh(inputs(state(setup, now - 60, 0), setup2, now)),
             RefreshReason::kSpecialScreen);
  // Weg vom Setup-Screen: FULL, auch wenn die Art gleich wäre
  ScreenModel qrStandard = standard();
  qrStandard.qr = "x";
  assertFull(decideRefresh(inputs(state(qrStandard, now - 60, 0), standard(), now)),
             RefreshReason::kSpecialScreen);
  // „Bitte laden“
  ScreenModel empty;
  empty.kind = ScreenKind::kBatteryEmpty;
  empty.title = "Bitte laden";
  ScreenModel empty2 = empty;
  empty2.batteryPercent = 2;
  assertFull(decideRefresh(inputs(state(empty, now - 60, 0), empty2, now)),
             RefreshReason::kSpecialScreen);
  assertFull(decideRefresh(inputs(state(standard(), now - 60, 0), empty, now)),
             RefreshReason::kSpecialScreen);
}

static void test_battery_critical_is_full() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  RefreshInputs in = inputs(state(standard(), now - 3600, 1), standard("x"), now);
  in.battery = BatteryLevel::kCritical;
  assertFull(decideRefresh(in), RefreshReason::kBatteryCritical);
  in.battery = BatteryLevel::kLow;
  assertPartial(decideRefresh(in));
}

static void test_kind_change_is_full() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  ScreenModel ms = standard();
  ms.kind = ScreenKind::kMilestone;
  ms.banner = "Heute ist Tag 1.000!";
  assertFull(decideRefresh(inputs(state(standard(), now - 3600, 1), ms, now)),
             RefreshReason::kKindChange);
  ScreenModel minimal = standard();
  minimal.kind = ScreenKind::kMinimal;
  assertFull(decideRefresh(inputs(state(standard(), now - 3600, 1), minimal, now)),
             RefreshReason::kKindChange);
}

static void test_clock_implausible_is_full() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  assertFull(decideRefresh(inputs(state(standard(), 0, 1), standard("x"), now)),
             RefreshReason::kClock);
  // Zeit zurückgesprungen (NTP, RTC gestellt)
  assertFull(decideRefresh(inputs(state(standard(), now + 10, 1), standard("x"), now)),
             RefreshReason::kClock);
}

static void test_partial_limit() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  assertPartial(decideRefresh(inputs(state(standard(), now - 3600, kMaxPartials - 1),
                                     standard("x"), now)));
  assertFull(decideRefresh(inputs(state(standard(), now - 3600, kMaxPartials), standard("x"), now)),
             RefreshReason::kPartialLimit);
  assertFull(decideRefresh(inputs(state(standard(), now - 3600, 0xFFFF), standard("x"), now)),
             RefreshReason::kPartialLimit);
}

static void test_max_age() {
  // 01:30 lokal: vor der Nachtpflege, damit nur das Alter zählt
  const Epoch now = local(2026, 5, 27, 1, 30);
  const Epoch limit = kMaxFullAgeS - kFullAgeSlackS;
  assertPartial(decideRefresh(inputs(state(standard(), now - limit + 1, 3), standard("x"), now)));
  assertFull(decideRefresh(inputs(state(standard(), now - limit, 3), standard("x"), now)),
             RefreshReason::kMaxAge);
  // auch ohne vorherige Teil-Refreshes: mindestens einmal pro 24 h voll
  assertFull(decideRefresh(inputs(state(standard(), now - kMaxFullAgeS, 0), standard("x"), now)),
             RefreshReason::kMaxAge);
}

static void test_nightly_preferred_after_two() {
  const Epoch lastFull = local(2026, 5, 26, 16, 15);
  // 01:59:59: noch nicht
  Epoch now = local(2026, 5, 27, 1, 59, 59);
  assertPartial(decideRefresh(inputs(state(standard(), lastFull, 5), standard("x"), now)));
  // genau 02:00:00 und danach: erster Zyklus nach 02:00 → FULL
  now = local(2026, 5, 27, 2, 0, 0);
  assertFull(decideRefresh(inputs(state(standard(), lastFull, 5), standard("x"), now)),
             RefreshReason::kNightly);
  now = local(2026, 5, 27, 9, 0);
  assertFull(decideRefresh(inputs(state(standard(), lastFull, 5), standard("x"), now)),
             RefreshReason::kNightly);
  // Voll-Refresh schon nach 02:00 heute → kein zweiter
  now = local(2026, 5, 27, 3, 15);
  assertPartial(decideRefresh(inputs(state(standard(), local(2026, 5, 27, 2, 15), 1), standard("x"), now)));
  // ohne Teil-Refreshes seit dem letzten Voll-Refresh ist nichts zu pflegen
  now = local(2026, 5, 27, 9, 0);
  assertPartial(decideRefresh(inputs(state(standard(), lastFull, 0), standard("x"), now)));
}

static void test_no_change_and_disallowed_partial() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  assertFull(decideRefresh(inputs(state(standard(), now - 3600, 1), standard(), now)),
             RefreshReason::kNoChange);
  RefreshInputs in = inputs(state(standard(), now - 3600, 1), standard("x"), now);
  in.allowPartial = false;
  TEST_ASSERT_TRUE(decideRefresh(in).mode == RefreshMode::kFull);
}

// --- Schmutz-Rechteck --------------------------------------------------------------------
static void test_window_covers_old_and_new_text() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  const ScreenModel a = standard("kurz");
  const ScreenModel b = standard("deutlich laengerer Text");
  const RefreshDecision d = decideRefresh(inputs(state(a, now - 3600, 1), b, now));
  assertPartial(d);
  FieldRects ra, rb;
  fakeLayout(a, &ra);
  fakeLayout(b, &rb);
  const Rect u = unite(ra[Field::kHeadline], rb[Field::kHeadline]);
  // Fenster enthält beide Rechtecke plus Rand
  TEST_ASSERT_TRUE(d.window.x <= u.x - kRefreshPadding);
  TEST_ASSERT_TRUE(d.window.y <= u.y - kRefreshPadding);
  TEST_ASSERT_TRUE(d.window.x + d.window.w >= u.x + u.w + kRefreshPadding);
  TEST_ASSERT_EQUAL(u.y - kRefreshPadding, d.window.y);
  TEST_ASSERT_EQUAL(u.h + 2 * kRefreshPadding, d.window.h);
  // und nicht mehr als nötig (höchstens 7 px Ausrichtung je Seite)
  TEST_ASSERT_TRUE(d.window.x >= u.x - kRefreshPadding - 7);
  TEST_ASSERT_TRUE(d.window.x + d.window.w <= u.x + u.w + kRefreshPadding + 7);

  // Text wird kürzer: altes Rechteck muss gelöscht werden
  const RefreshDecision back = decideRefresh(inputs(state(b, now - 3600, 1), a, now));
  TEST_ASSERT_TRUE(back.window == d.window);
}

static void test_window_unites_several_fields() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  ScreenModel b = standard("x");
  b.line2 = "1.172 Tage · 167 Wochen";
  const RefreshDecision d = decideRefresh(inputs(state(standard(), now - 3600, 1), b, now));
  assertPartial(d);
  FieldRects r;
  fakeLayout(b, &r);
  TEST_ASSERT_TRUE(d.window.y <= r[Field::kHeadline].y);
  TEST_ASSERT_TRUE(d.window.y + d.window.h >= r[Field::kLine2].y + r[Field::kLine2].h);
  // Titel und Untertitel (oben, unverändert) liegen außerhalb
  TEST_ASSERT_TRUE(d.window.y > r[Field::kTitle].y + r[Field::kTitle].h);
}

static void test_battery_change_uses_exact_percent() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  ScreenModel b = standard();
  b.batteryPercent = 79;  // gleiche 20-%-Stufe im Fingerprint, aber anderes Symbol
  TEST_ASSERT_EQUAL_UINT32(1u << static_cast<int>(Field::kBattery), changedFields(standard(), b));
  const RefreshDecision d = decideRefresh(inputs(state(standard(), now - 3600, 1), b, now));
  assertPartial(d);
  TEST_ASSERT_EQUAL(728, d.window.x);   // 731 − 2 → 729 → auf 728 ausgerichtet
  TEST_ASSERT_EQUAL(12, d.window.y);
  TEST_ASSERT_EQUAL(784 - 728, d.window.w);  // 731 + 45 + 2 = 778 → auf 784 ausgerichtet
  b = standard();
  b.batteryWarning = true;
  TEST_ASSERT_EQUAL_UINT32(1u << static_cast<int>(Field::kBattery), changedFields(standard(), b));
}

static void test_window_without_layout_is_full_screen() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  RefreshInputs in = inputs(state(standard(), now - 3600, 1), standard("x"), now);
  in.layout = nullptr;
  const RefreshDecision d = decideRefresh(in);
  assertPartial(d);
  TEST_ASSERT_TRUE(d.window == (Rect{0, 0, kRefreshWidth, kRefreshHeight}));
}

static void emptyLayout(const ScreenModel&, FieldRects* out) { *out = FieldRects(); }

static void test_window_with_empty_rects_is_full_screen() {
  const Epoch now = local(2026, 5, 26, 14, 15);
  RefreshInputs in = inputs(state(standard(), now - 3600, 1), standard("x"), now);
  in.layout = emptyLayout;
  TEST_ASSERT_TRUE(decideRefresh(in).window == (Rect{0, 0, kRefreshWidth, kRefreshHeight}));
}

static void test_align_to_controller() {
  TEST_ASSERT_TRUE(alignToController(Rect{}).empty());
  TEST_ASSERT_TRUE(alignToController(Rect{10, 10, 0, 5}).empty());
  TEST_ASSERT_TRUE(alignToController(Rect{16, 8, 8, 4}) == (Rect{16, 8, 8, 4}));
  TEST_ASSERT_TRUE(alignToController(Rect{17, 8, 1, 4}) == (Rect{16, 8, 8, 4}));
  TEST_ASSERT_TRUE(alignToController(Rect{15, 8, 2, 4}) == (Rect{8, 8, 16, 4}));
  TEST_ASSERT_TRUE(alignToController(Rect{-5, -5, 20, 20}) == (Rect{0, 0, 16, 15}));
  TEST_ASSERT_TRUE(alignToController(Rect{790, 470, 50, 50}) == (Rect{784, 470, 16, 10}));
  TEST_ASSERT_TRUE(alignToController(Rect{900, 10, 10, 10}).empty());
  TEST_ASSERT_TRUE(alignToController(Rect{0, 0, 800, 480}) == (Rect{0, 0, 800, 480}));
}

static void test_unite() {
  TEST_ASSERT_TRUE(unite(Rect{}, Rect{}).empty());
  TEST_ASSERT_TRUE(unite(Rect{1, 2, 3, 4}, Rect{}) == (Rect{1, 2, 3, 4}));
  TEST_ASSERT_TRUE(unite(Rect{}, Rect{1, 2, 3, 4}) == (Rect{1, 2, 3, 4}));
  TEST_ASSERT_TRUE(unite(Rect{0, 0, 10, 10}, Rect{20, 5, 5, 20}) == (Rect{0, 0, 25, 25}));
}

// --- Zähler ------------------------------------------------------------------------------
static void test_counters_after_refresh() {
  const Epoch t = local(2026, 5, 26, 14, 15);
  RefreshState s = afterRefresh(RefreshState(), standard(), RefreshMode::kFull, t);
  TEST_ASSERT_TRUE(s.valid);
  TEST_ASSERT_EQUAL(0, s.partialsSinceFull);
  TEST_ASSERT_EQUAL_INT64(t, s.lastFullUtc);
  s = afterRefresh(s, standard("a"), RefreshMode::kPartial, t + 60);
  s = afterRefresh(s, standard("b"), RefreshMode::kPartial, t + 120);
  TEST_ASSERT_EQUAL(2, s.partialsSinceFull);
  TEST_ASSERT_EQUAL_INT64(t, s.lastFullUtc);
  TEST_ASSERT_EQUAL_STRING("b", s.shown.headline.c_str());
  s = afterRefresh(s, standard("c"), RefreshMode::kFull, t + 180);
  TEST_ASSERT_EQUAL(0, s.partialsSinceFull);
  TEST_ASSERT_EQUAL_INT64(t + 180, s.lastFullUtc);
  s.partialsSinceFull = 0xFFFF;
  s = afterRefresh(s, standard("d"), RefreshMode::kPartial, t + 240);
  TEST_ASSERT_EQUAL(0xFFFF, s.partialsSinceFull);  // sättigt
}

// --- Persistenz (RTC-Speicher) -------------------------------------------------------------
static void test_state_roundtrip() {
  RefreshState s = state(standard(), 1780000000, 7);
  s.shown.banner = "Alles Gute zum 3. Geburtstag!";
  s.shown.batteryWarning = true;
  s.shown.batteryPercent = -1;
  s.shown.kind = ScreenKind::kMilestone;
  uint8_t buf[kRefreshStateMaxBytes];
  const size_t n = encodeRefreshState(s, buf, sizeof buf);
  TEST_ASSERT_TRUE(n > 0 && n < 300);
  RefreshState r;
  TEST_ASSERT_TRUE(decodeRefreshState(buf, n, &r));
  TEST_ASSERT_TRUE(r.valid);
  TEST_ASSERT_EQUAL(7, r.partialsSinceFull);
  TEST_ASSERT_EQUAL_INT64(1780000000, r.lastFullUtc);
  TEST_ASSERT_TRUE(r.shown.kind == ScreenKind::kMilestone);
  TEST_ASSERT_EQUAL_STRING(s.shown.title.c_str(), r.shown.title.c_str());
  TEST_ASSERT_EQUAL_STRING(s.shown.subtitle.c_str(), r.shown.subtitle.c_str());
  TEST_ASSERT_EQUAL_STRING(s.shown.headline.c_str(), r.shown.headline.c_str());
  TEST_ASSERT_EQUAL_STRING(s.shown.line1.c_str(), r.shown.line1.c_str());
  TEST_ASSERT_EQUAL_STRING(s.shown.line2.c_str(), r.shown.line2.c_str());
  TEST_ASSERT_EQUAL_STRING(s.shown.banner.c_str(), r.shown.banner.c_str());
  TEST_ASSERT_EQUAL(-1, r.shown.batteryPercent);
  TEST_ASSERT_TRUE(r.shown.batteryWarning);
  TEST_ASSERT_EQUAL_UINT32(0, changedFields(s.shown, r.shown));
  // Negativzeit und ungültiger Zustand bleiben erhalten
  RefreshState neg;
  neg.lastFullUtc = -5;
  const size_t n2 = encodeRefreshState(neg, buf, sizeof buf);
  TEST_ASSERT_TRUE(decodeRefreshState(buf, n2, &r));
  TEST_ASSERT_FALSE(r.valid);
  TEST_ASSERT_EQUAL_INT64(-5, r.lastFullUtc);
}

static void test_state_decode_rejects_garbage() {
  RefreshState s = state(standard(), 1780000000, 3);
  uint8_t buf[kRefreshStateMaxBytes];
  const size_t n = encodeRefreshState(s, buf, sizeof buf);
  RefreshState r;
  // leer / zu kurz / null
  TEST_ASSERT_FALSE(decodeRefreshState(buf, 0, &r));
  TEST_ASSERT_FALSE(r.valid);
  TEST_ASSERT_FALSE(decodeRefreshState(nullptr, n, &r));
  TEST_ASSERT_FALSE(decodeRefreshState(buf, n - 1, &r));
  TEST_ASSERT_FALSE(decodeRefreshState(buf, n, nullptr));
  // jedes einzelne gekippte Byte wird erkannt
  for (size_t i = 0; i < n; ++i) {
    buf[i] ^= 0x5A;
    TEST_ASSERT_FALSE(decodeRefreshState(buf, n, &r));
    TEST_ASSERT_FALSE(r.valid);
    buf[i] ^= 0x5A;
  }
  TEST_ASSERT_TRUE(decodeRefreshState(buf, n, &r));
  // frisch initialisierter RTC-Speicher (Nullen)
  std::memset(buf, 0, sizeof buf);
  TEST_ASSERT_FALSE(decodeRefreshState(buf, sizeof buf, &r));
}

static void test_state_encode_capacity() {
  RefreshState s = state(standard(), 1, 1);
  uint8_t buf[kRefreshStateMaxBytes];
  const size_t n = encodeRefreshState(s, buf, sizeof buf);
  TEST_ASSERT_EQUAL(n, encodeRefreshState(s, buf, n));  // passt genau
  TEST_ASSERT_EQUAL(0, encodeRefreshState(s, buf, n - 1));
  TEST_ASSERT_EQUAL(0, encodeRefreshState(s, nullptr, sizeof buf));
  s.shown.qr = std::string(2000, 'q');  // zu groß → 0 (nächster Refresh dann FULL)
  TEST_ASSERT_EQUAL(0, encodeRefreshState(s, buf, sizeof buf));
}

// --- runCycle --------------------------------------------------------------------------------
static Config showTimeConfig() {
  Config c = defaultConfig();
  c.name = "Mila";
  c.occasion = "seit deiner Geburt";
  c.hasEvent = true;
  c.event = DateTime{2023, 3, 12, 8, 15, 0};
  c.showTime = true;
  return c;
}

static void test_cycle_compatible_without_state() {
  CycleInputs ci;
  ci.config = showTimeConfig();
  ci.nowUtc = local(2026, 5, 26, 9, 0);
  ci.batteryMv = 3900;
  const CycleResult r = runCycle(ci);
  TEST_ASSERT_TRUE(r.draw);
  assertFull(r.refresh, RefreshReason::kUnknownContent);
  TEST_ASSERT_TRUE(r.refreshState.valid);
  TEST_ASSERT_EQUAL_INT64(ci.nowUtc, r.refreshState.lastFullUtc);
}

static void test_cycle_no_draw_keeps_state() {
  CycleInputs ci;
  ci.config = showTimeConfig();
  ci.nowUtc = local(2026, 5, 26, 9, 20);
  ci.batteryMv = 3900;
  CycleResult r = runCycle(ci);
  ci.lastFingerprint = r.fingerprint;
  ci.refresh = r.refreshState;
  ci.nowUtc += 60;  // gleicher Text
  r = runCycle(ci);
  TEST_ASSERT_FALSE(r.draw);
  TEST_ASSERT_EQUAL_INT64(ci.refresh.lastFullUtc, r.refreshState.lastFullUtc);
  // Brownout: nie zeichnen, Zustand bleibt
  ci.brownout = true;
  ci.refresh.partialsSinceFull = 3;
  ci.refresh.lastFullUtc = ci.nowUtc - 2 * kMaxFullAgeS;
  r = runCycle(ci);
  TEST_ASSERT_FALSE(r.draw);
  TEST_ASSERT_EQUAL(3, r.refreshState.partialsSinceFull);
}

// Kein zusätzlicher Pflege-Refresh ohne Textänderung (kostet nur Strom)
static void test_cycle_no_extra_draw_without_change() {
  CycleInputs ci;
  ci.config = showTimeConfig();
  ci.config.showTime = false;
  ci.nowUtc = local(2026, 5, 26, 9, 20);
  ci.batteryMv = 3900;
  CycleResult r = runCycle(ci);
  ci.lastFingerprint = r.fingerprint;
  ci.refresh = r.refreshState;
  ci.refresh.partialsSinceFull = 2;
  ci.refresh.lastFullUtc = ci.nowUtc - 2 * kMaxFullAgeS;
  ci.nowUtc += 30;  // gleicher Text
  r = runCycle(ci);
  TEST_ASSERT_FALSE(r.draw);
  TEST_ASSERT_EQUAL(2, r.refreshState.partialsSinceFull);
  // das nächste Zeichnen ist dann voll
  for (int i = 0; i < 3 && !r.draw; ++i) {  // Mitternacht ändert hier nichts, 08:15 schon
    ci.nowUtc = r.nextWakeUtc;
    r = runCycle(ci);
  }
  TEST_ASSERT_TRUE(r.draw);
  assertFull(r.refresh, RefreshReason::kMaxAge);
}

// Mehrere Tage im Stundentakt (showTime), Zustand jedes Mal durch den RTC-Speicher
// (encode/decode) wie auf dem Gerät.
static void test_cycle_days_of_hourly_updates() {
  CycleInputs ci;
  ci.config = showTimeConfig();
  ci.batteryMv = 3900;
  ci.forceRedraw = true;  // Einschalten
  ci.layout = fakeLayout;
  Epoch now = local(2026, 5, 26, 11, 0);
  uint8_t rtc[kRefreshStateMaxBytes];
  size_t rtcLen = 0;
  int fulls = 0, partials = 0, run = 0, maxRun = 0, nightly = 0;
  Epoch lastFull = 0, maxGap = 0;
  const Epoch end = now + 4 * 86400;
  while (now < end) {
    ci.nowUtc = now;
    decodeRefreshState(rtc, rtcLen, &ci.refresh);
    const CycleResult r = runCycle(ci);
    if (r.draw) {
      if (r.refresh.mode == RefreshMode::kFull) {
        ++fulls;
        if (lastFull != 0 && now - lastFull > maxGap) maxGap = now - lastFull;
        lastFull = now;
        run = 0;
        if (r.refresh.reason == RefreshReason::kNightly) {
          ++nightly;
          const DateTime l = tz.toLocal(now);
          TEST_ASSERT_EQUAL_MESSAGE(2, l.hour, "Nacht-Refresh in der ersten Stunde nach 02:00");
        }
      } else {
        ++partials;
        assertPartial(r.refresh);
        if (++run > maxRun) maxRun = run;
      }
      rtcLen = encodeRefreshState(r.refreshState, rtc, sizeof rtc);
      TEST_ASSERT_TRUE(rtcLen > 0);
    }
    ci.lastFingerprint = r.fingerprint;
    ci.forceRedraw = false;
    now = r.nextWakeUtc;
  }
  TEST_ASSERT_TRUE_MESSAGE(partials > 3 * fulls, "überwiegend Teil-Refreshes");
  TEST_ASSERT_TRUE(maxRun <= kMaxPartials);
  TEST_ASSERT_TRUE(maxGap <= kMaxFullAgeS);
  TEST_ASSERT_TRUE(nightly >= 3);
}

// Default-Config ohne Uhrzeit: ein Zeichnen pro Tag. Nach dem ersten Tag (Einschalten um
// 11:00, erstes Zeichnen um 08:15 nach 21 h → Teil-Refresh) ist jedes Zeichnen voll
// (24-h-Regel); es kommen keine zusätzlichen Refreshes hinzu.
static void test_cycle_daily_updates_stay_full() {
  CycleInputs ci;
  ci.config = showTimeConfig();
  ci.config.showTime = false;
  ci.batteryMv = 3900;
  ci.forceRedraw = true;
  Epoch now = local(2026, 5, 26, 11, 0);
  int partials = 0, draws = 0;
  for (int i = 0; i < 20; ++i) {
    ci.nowUtc = now;
    const CycleResult r = runCycle(ci);
    if (r.draw) {
      ++draws;
      if (r.refresh.mode == RefreshMode::kPartial) ++partials;
      ci.refresh = r.refreshState;
    }
    ci.lastFingerprint = r.fingerprint;
    ci.forceRedraw = false;
    now = r.nextWakeUtc;
  }
  TEST_ASSERT_TRUE(draws >= 9 && draws <= 11);
  TEST_ASSERT_EQUAL(1, partials);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_partial_for_small_text_change);
  RUN_TEST(test_unknown_content_is_full);
  RUN_TEST(test_forced_is_full);
  RUN_TEST(test_special_screens_are_full);
  RUN_TEST(test_battery_critical_is_full);
  RUN_TEST(test_kind_change_is_full);
  RUN_TEST(test_clock_implausible_is_full);
  RUN_TEST(test_partial_limit);
  RUN_TEST(test_max_age);
  RUN_TEST(test_nightly_preferred_after_two);
  RUN_TEST(test_no_change_and_disallowed_partial);
  RUN_TEST(test_window_covers_old_and_new_text);
  RUN_TEST(test_window_unites_several_fields);
  RUN_TEST(test_battery_change_uses_exact_percent);
  RUN_TEST(test_window_without_layout_is_full_screen);
  RUN_TEST(test_window_with_empty_rects_is_full_screen);
  RUN_TEST(test_align_to_controller);
  RUN_TEST(test_unite);
  RUN_TEST(test_counters_after_refresh);
  RUN_TEST(test_state_roundtrip);
  RUN_TEST(test_state_decode_rejects_garbage);
  RUN_TEST(test_state_encode_capacity);
  RUN_TEST(test_cycle_compatible_without_state);
  RUN_TEST(test_cycle_no_draw_keeps_state);
  RUN_TEST(test_cycle_no_extra_draw_without_change);
  RUN_TEST(test_cycle_days_of_hourly_updates);
  RUN_TEST(test_cycle_daily_updates_stay_full);
  return UNITY_END();
}
