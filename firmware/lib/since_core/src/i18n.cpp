// SPDX-License-Identifier: GPL-3.0-or-later
#include "i18n.h"

namespace since {
namespace {

const char* const kBirthDe[] = {"geburt", nullptr};
// Auch „Geburt“, damit ein deutscher Anlass bei englischer Anzeige Geburtstag bleibt.
const char* const kBirthEn[] = {"birth", "born", "geburt", nullptr};

const char* const kMonthsEn[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                 "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

const Locale kDe = {
    Language::kDe,
    '.',
    {
        {"Jahr", "Jahre", "Jahren"},
        {"Monat", "Monate", "Monaten"},
        {"Woche", "Wochen", "Wochen"},
        {"Tag", "Tage", "Tagen"},
        {"Stunde", "Stunden", "Stunden"},
        {"Minute", "Minuten", "Minuten"},
    },
    DateStyle::kNumeric,
    nullptr,
    ", ",
    "seit ",
    "bis ",
    "noch ",
    "noch ",
    "",
    kBirthDe,
    "Alles Gute zum ",
    " Geburtstag!",
    "Heute: ",
    "!",
    "Heute ist Tag ",
    "!",
    "Einrichtung",
    "1. QR-Code scannen oder",
    "WLAN: ",
    "ohne Passwort",
    "Passwort: ",
    "Dann im Browser: ",
    "Code (App, Update): ",
    "Ende nach 10 min ohne Aktivität.",
    "Bitte laden",
    "Akku fast leer",
    "USB-C anschließen",
    "Uhrzeit einstellen",
    "Die Uhr hat ihre Zeit verloren.",
    "Taste 1 drücken und im Portal",
    "»Uhrzeit vom Handy übernehmen« wählen.",
    "Willkommen!",
    "Zum Einrichten Taste 1 drücken.",
};

// Das Portal bleibt deutsch; deshalb nennt der Uhrzeit-Hinweis die deutsche Schaltfläche.
const Locale kEn = {
    Language::kEn,
    ',',
    {
        {"year", "years", "years"},
        {"month", "months", "months"},
        {"week", "weeks", "weeks"},
        {"day", "days", "days"},
        {"hour", "hours", "hours"},
        {"minute", "minutes", "minutes"},
    },
    DateStyle::kMonthName,
    kMonthsEn,
    ", ",
    "since ",
    "until ",
    "in ",
    "",
    " to go",
    kBirthEn,
    "Happy ",
    " birthday!",
    "Today: ",
    "!",
    "Day ",
    " today!",
    "Setup",
    "1. Scan the QR code or",
    "Wi-Fi: ",
    "no password",
    "Password: ",
    "Then in a browser: ",
    "Code (app, update): ",
    "Ends after 10 min without activity.",
    "Please charge",
    "Battery almost empty",
    "Connect USB-C",
    "Set the time",
    "The clock has lost its time.",
    "Press button 1, then in the portal",
    "tap »Uhrzeit vom Handy übernehmen«.",
    "Welcome!",
    "Press button 1 to set up.",
};

}  // namespace

const Locale& localeDe() { return kDe; }
const Locale& localeEn() { return kEn; }
const Locale& localeFor(Language l) { return l == Language::kEn ? kEn : kDe; }

}  // namespace since
