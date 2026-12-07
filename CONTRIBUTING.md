# Mitmachen bei since

*English: contributions in English are welcome too. See [README.en.md](README.en.md) for an
overview; the rules below apply in either language.*

Danke, dass du helfen möchtest! Fehlerberichte, Fotos von nachgebauten Geräten, Messwerte,
Doku-Verbesserungen und Code sind gleichermaßen willkommen.

## Bevor du anfängst
- **Fehler und Wünsche:** als Issue über die Vorlagen (Fehlerbericht, Funktionswunsch,
  Hardware-Frage). Bei größeren Änderungen bitte zuerst ein Issue, damit wir die Richtung klären.
- **Sicherheitslücken:** nie öffentlich, sondern wie in [SECURITY.md](SECURITY.md) beschrieben.
- **Verhalten:** Es gilt der [Verhaltenskodex](CODE_OF_CONDUCT.md).
- Der Phasenplan steht in [PLAN.md](PLAN.md), die Projektregeln in [CLAUDE.md](CLAUDE.md)
  (Abschnitt „Regeln“). Die wichtigsten stehen unten.

## Entwicklungsumgebung
| Teil | Voraussetzungen | Befehle |
|---|---|---|
| Firmware | Python 3, [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html), gcc oder clang | `cd firmware && pio test -e native && pio run -e ee04` |
| Emulator | wie Firmware, dazu `pip install pillow` | `python3 tools/emulator_check.py`, `python3 tools/emulator.py` |
| App | Node LTS, JDK 21, Android SDK | `cd app && npm ci && npx ng test --watch=false` |
| Gehäuse | OpenSCAD | siehe [enclosure/README.md](enclosure/README.md) |
| Lizenzen und Links | `pip install reuse` | `reuse lint`, `python3 tools/ci/check_links.py` |

Ohne Hardware lässt sich fast alles mit dem Emulator und den Host-Tests prüfen.

## Regeln für Änderungen
- **Kernlogik nach `since_core`.** Was sich ohne Hardware testen lässt (Zeitrechnung,
  Formatierung, Config, Weckzyklus), gehört in `firmware/lib/since_core` und bekommt Unit-Tests.
  `since_core` bindet weder `Arduino.h` noch ESP-IDF-Header ein.
- **Gezeichnet wird nur in `src/render.cpp`.** Display-Texte nur mit druckbarem Latin-1;
  `tools/emulator_check.py` prüft das.
- **Keine Warnungen.** Eigener Code baut mit `-Werror` (Firmware und native).
- **Strom sparen ist ein Feature.** WLAN nur im Portal und beim NTP-Sync. Wenn eine Änderung den
  Sleep-Strom erhöht, steht das in [docs/power.md](docs/power.md).
- **Zeit intern in UTC,** Lokalzeit nur für Anzeige und Eingabe (POSIX-TZ).
- **Protokolle sind Verträge.** Änderungen an Config-Schema, BLE- oder Update-Protokoll
  betreffen Firmware und App gleichzeitig: Doku in `docs/`, Fixtures in `shared/fixtures/` und
  Tests auf beiden Seiten anpassen.
- **Pinbelegungen nie raten:** nur mit Quelle (Seeed-Wiki, Schaltplan) in
  `firmware/include/board_ee04.h` und [hardware/ee04-pinout.md](hardware/ee04-pinout.md).
- **Keine Secrets** im Repo: keine WLAN-Daten, Schlüssel oder Tokens, auch nicht in Fixtures.
- **Hardware-Schritte** als **MANUELL PRÜFEN** kennzeichnen und nie Erfolg annehmen.
- Code und Doku sind betriebssystemneutral: keine distributionsspezifischen Pfade oder Tools.

## Commits und Pull Requests
- [Conventional Commits](https://www.conventionalcommits.org/de/): `feat:`, `fix:`, `docs:`,
  `test:`, `ci:`, `build:`, `chore:`, `refactor:`, optional mit Bereich, z. B. `fix(portal): …`.
- Kleine, thematische Commits. Ein PR behandelt ein Thema.
- Für Nutzer sichtbare Änderungen in [CHANGELOG.md](CHANGELOG.md) unter `[Unreleased]`
  eintragen (Format: Keep a Changelog).
- Die PR-Vorlage fragt Tests und MANUELL-PRÜFEN-Punkte ab. Die CI muss grün sein: Host-Tests,
  Firmware- und LittleFS-Build, Emulator-Check, App (Prettier, Tests, Build, APK), Python-Tools,
  `reuse lint` und der Link-Check.
- Wer ein Release vorbereitet, folgt der Release-Anleitung (`docs/release.md`).

## CI im Überblick
| Workflow | Wann | Was |
|---|---|---|
| `ci.yml` | PRs, Push auf `main`, manuell | Firmware und App laufen nur, wenn ihr Bereich (oder `shared/`) geändert wurde. Python-Tools, REUSE, Links und actionlint laufen immer. Der Job **`ci-ok`** fasst alles zusammen. |
| `release.yml` | Tags `v*`; Probelauf bei PRs | Release bauen, signieren und veröffentlichen (`docs/release.md`) |
| `codeql.yml` | PRs, `main`, wöchentlich | Sicherheitsanalyse für TypeScript, Python und die Workflows |
| `canary.yml` | montags, manuell | Firmware mit den **neuesten** Bibliotheken bauen. Bei einem Bruch entsteht ein Issue (Label `upstream-canary`). |

- **Job-Zusammenfassung:** Die Firmware-Läufe zeigen Testzahl, Flash- und RAM-Nutzung. Größenbudget: Warnung ab 70 % Flash, Fehler ab 90 % Flash oder 80 % RAM.
- **Display-Bilder:** Das Artefakt `display-screens` enthält das echte Firmware-Rendering der wichtigsten Screens, zum Prüfen von Layout-Änderungen im PR.
- **Branch-Schutz (Repo-Owner):** Als Pflicht-Check genügt `ci-ok`, optional zusätzlich `CodeQL`.

## Lizenzen
Mit einem Beitrag stimmst du zu, dass er unter der Lizenz des jeweiligen Teils steht:

| Teil | Lizenz |
|---|---|
| Firmware, App, Tools, Doku und alles Übrige | GPL-3.0-or-later |
| `hardware/` | CERN-OHL-S-2.0 |
| `enclosure/` und Gehäuse-Renderings | CC-BY-SA-4.0 |

Die Zuordnung pro Datei steht maschinenlesbar in [REUSE.toml](REUSE.toml), die Lizenztexte in
[LICENSES/](LICENSES/). Neue Dateien brauchen in der Regel nichts, die Pfadregeln greifen
automatisch. Fremdcode kommt nach `third_party/` (mit Herkunft und Lizenz) und bekommt einen
eigenen Eintrag in `REUSE.toml`. `reuse lint` muss grün bleiben.

Es gibt kein CLA. Mit dem Commit bestätigst du, dass du den Beitrag unter diesen Lizenzen
einbringen darfst.
