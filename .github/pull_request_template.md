## Zweck
<!-- Warum diese Änderung? Issue verlinken: „Closes #123“ -->

## Änderungen
<!-- Stichpunkte: was wurde geändert, in welchen Teilen (firmware, app, enclosure, docs …) -->
-

## Tests
<!-- Was zutrifft ankreuzen, Nicht-Zutreffendes streichen -->
- [ ] `cd firmware && pio test -e native`
- [ ] `cd firmware && pio run -e ee04` (ohne Warnungen)
- [ ] `cd firmware && python3 tools/emulator_check.py`
- [ ] `cd app && npx prettier --check src && npx ng test --watch=false`
- [ ] `reuse lint` und `python3 tools/ci/check_links.py`
- [ ] Neue Logik steht in `since_core` und hat Tests

## MANUELL PRÜFEN
<!-- Schritte, die nur am echten Gerät gehen (Display, Strom, RTC, BLE, OTA, Gehäuse).
     Nie Erfolg annehmen: entweder mit Ergebnis (Foto, Messwert, serielle Ausgabe)
     abhaken oder offen lassen. -->
- [ ]

## Checkliste
- [ ] Commits folgen [Conventional Commits](https://www.conventionalcommits.org/de/) und sind klein und thematisch
- [ ] `CHANGELOG.md` unter `[Unreleased]` ergänzt (falls für Nutzer sichtbar)
- [ ] Keine Secrets im Diff (WLAN-Daten, Schlüssel, Tokens, Setup-Codes)
- [ ] Sleep-Strom nicht erhöht, oder die Erhöhung ist in `docs/power.md` dokumentiert
- [ ] Doku angepasst (README, `docs/`, Protokolle), Display-Texte nur mit druckbarem Latin-1
