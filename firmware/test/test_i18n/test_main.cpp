// SPDX-License-Identifier: GPL-3.0-or-later
// Sprache der Anzeige: englische Formatierung, Ordinalzahlen, alle Bildschirme in beiden
// Sprachen und die unveränderten deutschen Texte.
#include <unity.h>

#include <string>
#include <vector>

#include "since_core.h"

using namespace since;

void setUp() {}
void tearDown() {}

static const Locale& en() { return localeEn(); }

static TimeZone berlin() {
  TimeZone tz;
  TimeZone::parse(kDefaultTz, &tz);
  return tz;
}

static Epoch local(int y, int mo, int d, int h, int mi) {
  return berlin().toUtc(DateTime{y, mo, d, h, mi, 0});
}

static Config eventConfig(DateTime ev, Language lang) {
  Config c = defaultConfig();
  c.name = "Mila";
  c.occasion = "since you were born";
  c.hasEvent = true;
  c.event = ev;
  c.language = lang;
  return c;
}

static ScreenInputs inputs(const Config& c, Epoch now) {
  ScreenInputs in;
  in.config = c;
  in.nowUtc = now;
  in.batteryMv = 3900;
  return in;
}

static Elapsed ymd(int y, int m, int d, int h = 0, int mi = 0) {
  Elapsed e;
  e.years = y;
  e.months = m;
  e.days = d;
  e.hours = h;
  e.minutes = mi;
  e.totalMonths = y * 12 + m;
  return e;
}

static FormatOptions enOptions() {
  FormatOptions o;
  o.locale = &en();
  return o;
}

// --- Formatierung
static void test_en_singular_plural() {
  const GrammarCase nom = GrammarCase::kNominative;
  TEST_ASSERT_EQUAL_STRING("1 year", formatQuantity(1, Unit::kYear, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("2 years", formatQuantity(2, Unit::kYear, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("1 month", formatQuantity(1, Unit::kMonth, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("5 months", formatQuantity(5, Unit::kMonth, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("1 week", formatQuantity(1, Unit::kWeek, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("3 weeks", formatQuantity(3, Unit::kWeek, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("1 day", formatQuantity(1, Unit::kDay, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("0 days", formatQuantity(0, Unit::kDay, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("-1 day", formatQuantity(-1, Unit::kDay, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("-2 days", formatQuantity(-2, Unit::kDay, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("1 hour", formatQuantity(1, Unit::kHour, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("2 minutes", formatQuantity(2, Unit::kMinute, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("1 minute", formatQuantity(1, Unit::kMinute, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("11 days", formatQuantity(11, Unit::kDay, nom, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("21 days", formatQuantity(21, Unit::kDay, nom, en()).c_str());
}

static void test_en_dative_equals_plural() {
  const GrammarCase d = GrammarCase::kDative;
  TEST_ASSERT_EQUAL_STRING("3 years", formatQuantity(3, Unit::kYear, d, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("1 year", formatQuantity(1, Unit::kYear, d, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("2 months", formatQuantity(2, Unit::kMonth, d, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("14 days", formatQuantity(14, Unit::kDay, d, en()).c_str());
}

static void test_en_thousands() {
  TEST_ASSERT_EQUAL_STRING("0", formatThousands(0, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("999", formatThousands(999, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("1,000", formatThousands(1000, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("1,234,567", formatThousands(1234567, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("-1,234", formatThousands(-1234, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("1,234 days",
                           formatQuantity(1234, Unit::kDay, GrammarCase::kNominative, en()).c_str());
  // Deutsch weiterhin mit Punkt, auch über localeFor
  TEST_ASSERT_EQUAL_STRING("1.234.567", formatThousands(1234567, localeFor(Language::kDe)).c_str());
}

static void test_en_ordinals() {
  const struct {
    int64_t n;
    const char* s;
  } cases[] = {
      {0, "0th"},     {1, "1st"},     {2, "2nd"},     {3, "3rd"},     {4, "4th"},
      {9, "9th"},     {10, "10th"},   {11, "11th"},   {12, "12th"},   {13, "13th"},
      {14, "14th"},   {20, "20th"},   {21, "21st"},   {22, "22nd"},   {23, "23rd"},
      {24, "24th"},   {100, "100th"}, {101, "101st"}, {102, "102nd"}, {103, "103rd"},
      {111, "111th"}, {112, "112th"}, {113, "113th"}, {121, "121st"}, {1001, "1001st"},
      {1011, "1011th"},
  };
  for (const auto& c : cases) {
    TEST_ASSERT_EQUAL_STRING(c.s, formatOrdinal(c.n, en()).c_str());
  }
}

static void test_de_ordinals() {
  TEST_ASSERT_EQUAL_STRING("1.", formatOrdinal(1).c_str());
  TEST_ASSERT_EQUAL_STRING("3.", formatOrdinal(3).c_str());
  TEST_ASSERT_EQUAL_STRING("11.", formatOrdinal(11, localeDe()).c_str());
  TEST_ASSERT_EQUAL_STRING("101.", formatOrdinal(101, localeDe()).c_str());
}

static void test_en_elapsed() {
  const FormatOptions o = enOptions();
  TEST_ASSERT_EQUAL_STRING("3 years · 2 months · 14 days", formatElapsed(ymd(3, 2, 14), o).c_str());
  TEST_ASSERT_EQUAL_STRING("1 year · 1 month · 1 day", formatElapsed(ymd(1, 1, 1), o).c_str());
  TEST_ASSERT_EQUAL_STRING("2 years · 3 days", formatElapsed(ymd(2, 0, 3), o).c_str());
  TEST_ASSERT_EQUAL_STRING("0 days", formatElapsed(ymd(0, 0, 0), o).c_str());
  FormatOptions h = enOptions();
  h.hours = true;
  h.minutes = true;
  h.maxParts = 2;
  TEST_ASSERT_EQUAL_STRING("3 days · 4 hours", formatElapsed(ymd(0, 0, 3, 4, 5), h).c_str());
  TEST_ASSERT_EQUAL_STRING("1 hour · 1 minute", formatElapsed(ymd(0, 0, 0, 1, 1), h).c_str());
  TEST_ASSERT_EQUAL_STRING("0 minutes", formatElapsed(ymd(0, 0, 0), h).c_str());
  FormatOptions carry = enOptions();
  carry.years = false;
  TEST_ASSERT_EQUAL_STRING("26 months · 4 days", formatElapsed(ymd(2, 2, 4), carry).c_str());
  // nullptr fällt auf Deutsch zurück
  FormatOptions none;
  none.locale = nullptr;
  TEST_ASSERT_EQUAL_STRING("1 Jahr · 1 Tag", formatElapsed(ymd(1, 0, 1), none).c_str());
}

static void test_en_dates() {
  TEST_ASSERT_EQUAL_STRING("12 Mar 2026", formatDate(Date{2026, 3, 12}, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("1 Jan 2026", formatDate(Date{2026, 1, 1}, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("31 Dec 1999", formatDate(Date{1999, 12, 31}, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("29 Feb 2024", formatDate(Date{2024, 2, 29}, en()).c_str());
  TEST_ASSERT_EQUAL_STRING("12 Mar 2026, 08:15",
                           formatDateTime(DateTime{2026, 3, 12, 8, 15, 30}, en()).c_str());
  const char* months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                          "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  for (int m = 1; m <= 12; ++m) {
    const std::string s = formatDate(Date{2026, m, 5}, en());
    TEST_ASSERT_EQUAL_STRING((std::string("5 ") + months[m - 1] + " 2026").c_str(), s.c_str());
  }
  TEST_ASSERT_EQUAL_STRING("12.03.2026", formatDate(Date{2026, 3, 12}, localeDe()).c_str());
}

// --- Bildschirme auf Englisch
static void test_en_screen_standard() {
  const Config c = eventConfig({2023, 3, 12, 8, 15, 0}, Language::kEn);
  const ScreenModel m = buildScreen(inputs(c, local(2026, 5, 26, 9, 0)));
  TEST_ASSERT_TRUE(m.kind == ScreenKind::kStandard);
  TEST_ASSERT_EQUAL_STRING("Mila", m.title.c_str());
  TEST_ASSERT_EQUAL_STRING("since you were born", m.subtitle.c_str());
  TEST_ASSERT_EQUAL_STRING("3 years · 2 months · 14 days", m.headline.c_str());
  TEST_ASSERT_EQUAL_STRING("since 12 Mar 2023, 08:15", m.line1.c_str());
  TEST_ASSERT_EQUAL_STRING("1,171 days · 167 weeks", m.line2.c_str());
  TEST_ASSERT_TRUE(m.banner.empty());
}

static void test_en_screen_show_time() {
  Config c = eventConfig({2023, 3, 12, 8, 15, 0}, Language::kEn);
  c.showTime = true;
  const ScreenModel m = buildScreen(inputs(c, local(2026, 5, 26, 10, 30)));
  TEST_ASSERT_EQUAL_STRING("3 years · 2 months · 14 days · 2 hours", m.headline.c_str());
}

static void test_en_screen_countdown() {
  const Config c = eventConfig({2026, 12, 24, 18, 0, 0}, Language::kEn);
  const ScreenModel m = buildScreen(inputs(c, local(2026, 11, 23, 12, 0)));
  TEST_ASSERT_EQUAL_STRING("in 1 month · 1 day", m.headline.c_str());
  TEST_ASSERT_EQUAL_STRING("until 24 Dec 2026, 18:00", m.line1.c_str());
  TEST_ASSERT_EQUAL_STRING("31 days to go", m.line2.c_str());
  // Deutsch: gleiche Situation
  Config d = c;
  d.language = Language::kDe;
  const ScreenModel g = buildScreen(inputs(d, local(2026, 11, 23, 12, 0)));
  TEST_ASSERT_EQUAL_STRING("noch 1 Monat · 1 Tag", g.headline.c_str());
  TEST_ASSERT_EQUAL_STRING("noch 31 Tage", g.line2.c_str());
}

static void test_en_screen_countdown_last_day() {
  const Config c = eventConfig({2026, 12, 24, 18, 0, 0}, Language::kEn);
  const ScreenModel m = buildScreen(inputs(c, local(2026, 12, 23, 12, 0)));
  TEST_ASSERT_EQUAL_STRING("in 1 day", m.headline.c_str());
  TEST_ASSERT_EQUAL_STRING("1 day to go", m.line2.c_str());
}

static void test_en_screen_milestones() {
  Config c = eventConfig({2023, 3, 12, 8, 15, 0}, Language::kEn);
  ScreenModel m = buildScreen(inputs(c, local(2026, 3, 12, 9, 0)));
  TEST_ASSERT_TRUE(m.kind == ScreenKind::kMilestone);
  TEST_ASSERT_EQUAL_STRING("Happy 3rd birthday!", m.banner.c_str());
  m = buildScreen(inputs(c, local(2024, 3, 12, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Happy 1st birthday!", m.banner.c_str());
  m = buildScreen(inputs(c, local(2025, 3, 12, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Happy 2nd birthday!", m.banner.c_str());
  // Ohne Anlass gilt ein Jahrestag als Geburtstag (wie auf Deutsch)
  c.occasion = "";
  m = buildScreen(inputs(c, local(2026, 3, 12, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Happy 3rd birthday!", m.banner.c_str());
  // Deutscher Anlass bei englischer Anzeige bleibt ein Geburtstag
  c.occasion = "seit deiner Geburt";
  m = buildScreen(inputs(c, local(2026, 3, 12, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Happy 3rd birthday!", m.banner.c_str());
  c.occasion = "Our BIRTHDAY girl";
  m = buildScreen(inputs(c, local(2026, 3, 12, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Happy 3rd birthday!", m.banner.c_str());
  c.occasion = "married";
  m = buildScreen(inputs(c, local(2026, 3, 12, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Today: 3 years!", m.banner.c_str());
  m = buildScreen(inputs(c, local(2024, 3, 12, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Today: 1 year!", m.banner.c_str());
  // Tag 1000 (12.03.2023 + 1000 Tage = 06.12.2025)
  m = buildScreen(inputs(c, local(2025, 12, 6, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Day 1,000 today!", m.banner.c_str());
  // Tag 100 und Monatstage
  m = buildScreen(inputs(c, local(2023, 6, 20, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Day 100 today!", m.banner.c_str());
  m = buildScreen(inputs(c, local(2023, 8, 12, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Today: 5 months!", m.banner.c_str());
  m = buildScreen(inputs(c, local(2023, 4, 12, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Today: 1 month!", m.banner.c_str());
  // Minimal-Layout behält das Banner
  c.layout = Layout::kMinimal;
  m = buildScreen(inputs(c, local(2025, 12, 6, 9, 0)));
  TEST_ASSERT_TRUE(m.kind == ScreenKind::kMinimal);
  TEST_ASSERT_EQUAL_STRING("Day 1,000 today!", m.banner.c_str());
  TEST_ASSERT_TRUE(m.line2.empty());
}

static void test_de_day_count_banner_unchanged() {
  Config c = eventConfig({2023, 3, 12, 8, 15, 0}, Language::kDe);
  c.occasion = "verheiratet";
  ScreenModel m = buildScreen(inputs(c, local(2025, 12, 6, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Heute ist Tag 1.000!", m.banner.c_str());
  m = buildScreen(inputs(c, local(2023, 8, 12, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Heute: 5 Monate!", m.banner.c_str());
  // Auf Deutsch löst nur „Geburt“ den Geburtstag aus (unverändert)
  c.occasion = "since you were born";
  m = buildScreen(inputs(c, local(2026, 3, 12, 9, 0)));
  TEST_ASSERT_EQUAL_STRING("Heute: 3 Jahre!", m.banner.c_str());
}

static ScreenInputs setupInputs(Language lang, const char* password) {
  ScreenInputs in = inputs(eventConfig({2023, 3, 12, 8, 15, 0}, lang), local(2026, 5, 26, 9, 0));
  in.setupMode = true;
  in.setup.ssid = "since-AB12";
  in.setup.password = password;
  in.setup.passkey = "482913";
  return in;
}

static void test_en_special_screens() {
  const Config c = eventConfig({2023, 3, 12, 8, 15, 0}, Language::kEn);
  ScreenInputs in = inputs(c, local(2026, 5, 26, 9, 0));
  in.battery = BatteryLevel::kCritical;
  ScreenModel m = buildScreen(in);
  TEST_ASSERT_TRUE(m.kind == ScreenKind::kBatteryEmpty);
  TEST_ASSERT_EQUAL_STRING("Please charge", m.title.c_str());
  TEST_ASSERT_EQUAL_STRING("Battery almost empty", m.subtitle.c_str());
  TEST_ASSERT_EQUAL_STRING("Connect USB-C", m.line1.c_str());

  in.battery = BatteryLevel::kOk;
  in.rtcLostPower = true;
  m = buildScreen(in);
  TEST_ASSERT_TRUE(m.kind == ScreenKind::kSetTime);
  TEST_ASSERT_EQUAL_STRING("Set the time", m.title.c_str());
  TEST_ASSERT_EQUAL_STRING("The clock has lost its time.", m.subtitle.c_str());
  TEST_ASSERT_EQUAL_STRING("Press button 1, then in the portal", m.line1.c_str());
  // Das Portal bleibt deutsch: die Schaltfläche heißt dort so
  TEST_ASSERT_EQUAL_STRING("tap »Uhrzeit vom Handy übernehmen«.", m.line2.c_str());

  Config w = defaultConfig();
  w.language = Language::kEn;
  m = buildScreen(inputs(w, 0));
  TEST_ASSERT_TRUE(m.kind == ScreenKind::kWelcome);
  TEST_ASSERT_EQUAL_STRING("since", m.title.c_str());
  TEST_ASSERT_EQUAL_STRING("Welcome!", m.subtitle.c_str());
  TEST_ASSERT_EQUAL_STRING("Press button 1 to set up.", m.line1.c_str());

  m = buildScreen(setupInputs(Language::kEn, "k7mqp2xv9a"));
  TEST_ASSERT_TRUE(m.kind == ScreenKind::kSetup);
  TEST_ASSERT_EQUAL_STRING("Setup", m.title.c_str());
  TEST_ASSERT_EQUAL_STRING("Wi-Fi: since-AB12", m.subtitle.c_str());
  TEST_ASSERT_EQUAL_STRING("Password: k7mqp2xv9a", m.headline.c_str());
  TEST_ASSERT_EQUAL_STRING("Then in a browser: http://192.168.4.1", m.line1.c_str());
  TEST_ASSERT_EQUAL_STRING("Code (app, update): 482913", m.line2.c_str());
  TEST_ASSERT_EQUAL_STRING("1. Scan the QR code or", m.hint.c_str());
  TEST_ASSERT_EQUAL_STRING("Ends after 10 min without activity.", m.footer.c_str());
  TEST_ASSERT_EQUAL_STRING("WIFI:T:WPA;S:since-AB12;P:k7mqp2xv9a;;", m.qr.c_str());
  m = buildScreen(setupInputs(Language::kEn, ""));
  TEST_ASSERT_EQUAL_STRING("no password", m.headline.c_str());
}

// Die deutschen Texte sind byteweise dieselben wie vor der Spracheinstellung.
static void test_de_special_screens_unchanged() {
  const Config c = eventConfig({2023, 3, 12, 8, 15, 0}, Language::kDe);
  ScreenInputs in = inputs(c, local(2026, 5, 26, 9, 0));
  in.battery = BatteryLevel::kCritical;
  ScreenModel m = buildScreen(in);
  TEST_ASSERT_EQUAL_STRING("Bitte laden", m.title.c_str());
  TEST_ASSERT_EQUAL_STRING("Akku fast leer", m.subtitle.c_str());
  TEST_ASSERT_EQUAL_STRING("USB-C anschließen", m.line1.c_str());

  in.battery = BatteryLevel::kOk;
  in.rtcLostPower = true;
  m = buildScreen(in);
  TEST_ASSERT_EQUAL_STRING("Uhrzeit einstellen", m.title.c_str());
  TEST_ASSERT_EQUAL_STRING("Die Uhr hat ihre Zeit verloren.", m.subtitle.c_str());
  TEST_ASSERT_EQUAL_STRING("Taste 1 drücken und im Portal", m.line1.c_str());
  TEST_ASSERT_EQUAL_STRING("»Uhrzeit vom Handy übernehmen« wählen.", m.line2.c_str());

  m = buildScreen(inputs(defaultConfig(), 0));
  TEST_ASSERT_EQUAL_STRING("since", m.title.c_str());
  TEST_ASSERT_EQUAL_STRING("Willkommen!", m.subtitle.c_str());
  TEST_ASSERT_EQUAL_STRING("Zum Einrichten Taste 1 drücken.", m.line1.c_str());

  m = buildScreen(setupInputs(Language::kDe, "k7mqp2xv9a"));
  TEST_ASSERT_EQUAL_STRING("Einrichtung", m.title.c_str());
  TEST_ASSERT_EQUAL_STRING("WLAN: since-AB12", m.subtitle.c_str());
  TEST_ASSERT_EQUAL_STRING("Passwort: k7mqp2xv9a", m.headline.c_str());
  TEST_ASSERT_EQUAL_STRING("Dann im Browser: http://192.168.4.1", m.line1.c_str());
  TEST_ASSERT_EQUAL_STRING("Code (App, Update): 482913", m.line2.c_str());
  TEST_ASSERT_EQUAL_STRING("1. QR-Code scannen oder", m.hint.c_str());
  TEST_ASSERT_EQUAL_STRING("Ende nach 10 min ohne Aktivität.", m.footer.c_str());
  m = buildScreen(setupInputs(Language::kDe, ""));
  TEST_ASSERT_EQUAL_STRING("ohne Passwort", m.headline.c_str());
}

// Alle Texte beider Sprachen lassen sich mit den Display-Fonts darstellen.
static void test_all_texts_displayable() {
  std::vector<ScreenModel> models;
  for (Language lang : {Language::kDe, Language::kEn}) {
    Config c = eventConfig({2023, 3, 12, 8, 15, 0}, lang);
    models.push_back(buildScreen(inputs(c, local(2026, 5, 26, 9, 0))));
    models.push_back(buildScreen(inputs(c, local(2026, 3, 12, 9, 0))));
    models.push_back(buildScreen(inputs(c, local(2025, 12, 6, 9, 0))));
    models.push_back(buildScreen(inputs(c, local(2023, 8, 12, 9, 0))));
    models.push_back(buildScreen(inputs(c, local(2022, 1, 1, 9, 0))));
    c.occasion = "x";
    models.push_back(buildScreen(inputs(c, local(2026, 3, 12, 9, 0))));
    ScreenInputs in = inputs(c, local(2026, 5, 26, 9, 0));
    in.battery = BatteryLevel::kCritical;
    models.push_back(buildScreen(in));
    in.battery = BatteryLevel::kOk;
    in.rtcLostPower = true;
    models.push_back(buildScreen(in));
    models.push_back(buildScreen(setupInputs(lang, "k7mqp2xv9a")));
    models.push_back(buildScreen(setupInputs(lang, "")));
    Config w = defaultConfig();
    w.language = lang;
    models.push_back(buildScreen(inputs(w, 0)));
  }
  for (const ScreenModel& m : models) {
    for (const std::string* s : {&m.title, &m.subtitle, &m.headline, &m.line1, &m.line2,
                                 &m.banner, &m.hint, &m.footer}) {
      TEST_ASSERT_TRUE_MESSAGE(isDisplayable(*s), s->c_str());
    }
  }
  for (const Locale* loc : {&localeDe(), &localeEn()}) {
    for (int u = 0; u < kUnitCount; ++u) {
      TEST_ASSERT_TRUE(isDisplayable(loc->units[u].one));
      TEST_ASSERT_TRUE(isDisplayable(loc->units[u].other));
      TEST_ASSERT_TRUE(isDisplayable(loc->units[u].otherDative));
    }
  }
}

static void test_language_from_json_and_fingerprint() {
  Config c = eventConfig({2023, 3, 12, 8, 15, 0}, Language::kDe);
  const Epoch now = local(2026, 5, 26, 9, 0);
  const uint32_t de = screenFingerprint(buildScreen(inputs(c, now)));
  TEST_ASSERT_TRUE(applyJson("{\"language\":\"en\"}", &c).ok());
  TEST_ASSERT_TRUE(c.language == Language::kEn);
  const ScreenModel m = buildScreen(inputs(c, now));
  TEST_ASSERT_EQUAL_STRING("3 years · 2 months · 14 days", m.headline.c_str());
  // Sprachwechsel zeichnet neu
  TEST_ASSERT_NOT_EQUAL(de, screenFingerprint(m));
  TEST_ASSERT_TRUE(localeFor(Language::kEn).language == Language::kEn);
  TEST_ASSERT_TRUE(localeFor(Language::kDe).language == Language::kDe);
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_en_singular_plural);
  RUN_TEST(test_en_dative_equals_plural);
  RUN_TEST(test_en_thousands);
  RUN_TEST(test_en_ordinals);
  RUN_TEST(test_de_ordinals);
  RUN_TEST(test_en_elapsed);
  RUN_TEST(test_en_dates);
  RUN_TEST(test_en_screen_standard);
  RUN_TEST(test_en_screen_show_time);
  RUN_TEST(test_en_screen_countdown);
  RUN_TEST(test_en_screen_countdown_last_day);
  RUN_TEST(test_en_screen_milestones);
  RUN_TEST(test_de_day_count_banner_unchanged);
  RUN_TEST(test_en_special_screens);
  RUN_TEST(test_de_special_screens_unchanged);
  RUN_TEST(test_all_texts_displayable);
  RUN_TEST(test_language_from_json_and_fingerprint);
  return UNITY_END();
}
