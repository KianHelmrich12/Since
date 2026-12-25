# Changelog

Format nach [Keep a Changelog](https://keepachangelog.com/de/1.1.0/),
Versionierung nach [Semantic Versioning](https://semver.org/lang/de/).

## [Unreleased]
### Added
- **Display-Sprache Deutsch oder Englisch:**
  - Config-Schema v3 mit Feld `language`, Migration von v1 und v2
  - englische Plural- und Ordinalregeln („Happy 3rd birthday!“), Tausendertrennzeichen je Sprache
  - Auswahl im Portal und in der App
- **Teil-Refresh des E-Papers:**
  - nur der geänderte Bereich wird neu gezeichnet
  - Voll-Refresh spätestens nach 12 Teil-Refreshes, nach 24 h oder nachts nach 02:00
  - unter 10 °C immer voll
  - mit Stundenanzeige rund 30 % längere Akkulaufzeit (Simulation: 665 → 875 Tage)
- **Temperaturschutz über die DS3231:**
  - Display nur zwischen 0 und 50 °C (Hysterese 2 °C, stündlicher neuer Versuch)
  - Akku-Korrektur bei Kälte
  - Updates nur zwischen 0 und 45 °C
  - `temperatureC` im Status und in der App
- Emulator: Temperatur-Regler, Anzeige von Teil- und Voll-Refresh, englische Prüfung.

### Fixed
- Eine klemmende Taste weckt das Gerät nicht mehr in Dauerschleife, bis der Akku leer ist.
- „Fertig“ oder ein Timeout im Setup-Modus bricht ein laufendes Update nicht mehr ab.
- Ein Stromausfall beim Schreiben der Web-UI hinterlässt keine neue Firmware mit kaputtem Portal: Umgeschaltet wird erst, wenn beide Images fertig sind.
- Nach einem manuellen oder abgebrochenen Upload von `littlefs.bin` lädt das nächste Update die Web-UI neu.
- NTP-Sync ist nicht mehr gesperrt, wenn die Uhr falsch in der Zukunft stand und korrigiert wurde.
- Portal: verständliche Meldung, wenn es für ein Update zu kalt oder zu warm ist, und Temperatur im Status.
- `setTime` lehnt den 1.1.2100 ab, den die DS3231 nicht darstellen kann.
- Temperatur der DS3231 wird mit Vorzeichen gelesen. RTClib liefert negative Werte als ca. 250 °C.

### Security
- `POST /api/ota` ohne Datei löste ohne Code einen Neustart aus, ohne `multipart/form-data` einen Absturz. Beides wird jetzt abgelehnt.
- Der Code vom Display lässt sich nicht mehr durchprobieren: Sperre nach 10 falschen Codes im Portal und nach 5 fehlgeschlagenen Kopplungen über BLE.
- App: Build-Abhängigkeiten mit bekannten Schwachstellen aktualisiert (nur Lockfile).

### Added
- CI: Änderungserkennung (Firmware/App nur bei Bedarf), Pflicht-Check `ci-ok`, Timeouts, Job-Zusammenfassung mit Größenbudget, Display-Bilder als Artefakt, actionlint.
- Wöchentlicher Upstream-Canary (neueste Bibliotheken, automatisches Issue) und CodeQL.

### Changed
- CI läuft bei Push nur noch auf `main`; PR-Branches werden über ihren PR geprüft (keine Doppelläufe). PlatformIO-Version gepinnt.
- Firmware baut auch mit Adafruit GFX 2.0 (Warnung des GxEPD2-Headers gezielt unterdrückt).

### Added
- **Firmware-Updates über das Netz (OTA) von GitHub:**
  - signiertes Update-Manifest (Ed25519, Monocypher)
  - HTTPS mit CA-Bundle, Prüfung von SHA-256 und Größe, Akku-Grenze 40 %
  - automatische Prüfung beim wöchentlichen NTP-Sync (`autoUpdate`)
  - manuell im Portal, in der App und per BLE (`updateCheck`/`updateStart`)
- **Boot-Schutz:** Eine neue Firmware bestätigt sich nach dem ersten vollständigen Zyklus, sonst Rollback nach 3 Starts; Pause bei Absturzschleifen; Diagnose (`status.diag`).
- **Release-Pipeline:**
  - die Version kommt aus dem Git-Tag
  - Firmware, LittleFS und APK werden gebaut und das Manifest signiert
  - GitHub Release und GitHub Pages (Update-Kanal, Web-Flasher, `app/latest.json`)
  - Probelauf bei jedem PR
- **App:**
  - Firmware-Update mit Fortschritt
  - Diagnose
  - Schalter „Updates automatisch installieren“
  - Hinweis auf eine neue App-Version
- **Config-Schema v2** (`autoUpdate`) mit Migration von v1.
- **Repo:**
  - SECURITY.md, CONTRIBUTING.md, CODE_OF_CONDUCT.md, README.en.md, `docs/production.md`, `docs/release.md`
  - REUSE-Konformität, Dependabot, Issue- und PR-Vorlagen
  - Linkprüfung in der CI
- Emulator: Boot-Schutz, simulierte Abstürze und Rollback.

### Changed
- Alle Firmware-Bibliotheken sind exakt gepinnt. Adafruit GFX 2.0.0 hat den Build gebrochen.
- CI modernisiert (aktuelle Action-Versionen, Concurrency, Python-, REUSE- und Link-Prüfung).

### Added
- Geräte-Emulator im Browser (`tools/emulator.py`):
  - echtes Firmware-Rendering mit den echten Fonts, Tasten, Zeitraffer, Akku, RTC-Verlust
  - Portal und BLE-RPC für die App (`?transport=emu`)
- Automatischer Emulator-Test mit Prüfung der Zeichenabdeckung der Fonts (CI).
- Validierung: Name und Anlass nur mit Zeichen, die das Display darstellen kann (`unsupported_char`).

### Changed
- Rendering nach `src/render.cpp` ausgelagert (gemeinsam für Gerät und Emulator).
- Display-Fonts FreeUniversal statt logisoso: logisoso enthält kein „·“ (mit dem Emulator gefunden).

### Fixed
- NTP-Sync: Der Sync-Status wurde doppelt gelesen, deshalb wurde die RTC nie gestellt.
- Setup-Ende: Antworten werden noch ausgeliefert, BLE-Verbindungen sauber getrennt.
- BLE: MTU pro Verbindung, `notify()` mit Wiederholung.
- OTA: Watchdog wird während des Uploads gefüttert.
- Setup-Timeout zählt nur echte Portal-Aufrufe; harte Obergrenze 30 min.
- ISO-Datum strikt wie in der App; Sekunden bleiben erhalten.
- Altes WLAN-Passwort wird beim Netzwechsel verworfen; „Passwort entfernen“ im Portal.
- Weckzeit bei Ereignis-Uhrzeit in einer DST-Lücke.

### Security
- OTA und Werksreset im Portal verlangen den Code vom Display (`X-Setup-Code`).

## [0.9.0] – 2026-11-23
Release-Kandidat: Software vollständig, Hardware-Abnahme (docs/abnahme.md) steht aus.
Nach bestandener Abnahme folgt 1.0.0.

### Added
- Repo-Grundgerüst, PlatformIO-Projekt mit `ee04`- und `native`-Env, Lizenzdateien.
- since_core: Kalenderdifferenz mit Countdown, POSIX-TZ, deutsche Formatierung, Meilensteine.
- Config-Schema v1 mit Validierung, JSON-Merge, NVS-Speicher und gemeinsamen Fixtures.
- Firmware für das EE04:
  - GxEPD2-Rendering mit UTF-8-Fonts
  - DS3231-Alarm als Weckquelle, Deep Sleep, nur Neuzeichnen bei Änderung
  - Akkuschutz mit Hysterese
- Setup-Modus: Hotspot mit QR-Code und Captive Portal (Einstellungen, Uhrzeit vom Handy, Status, OTA, Werksreset), parallel BLE-GATT mit Passkey.
- Wöchentlicher NTP-Sync (optional), Watchdog, Brownout-Schutz, Werksreset per 10-s-Tastendruck.
- Android-App (Angular, zenit-ui, Capacitor) mit Mock-Gerät und Kontrakttests.
- Parametrisches OpenSCAD-Gehäuse (7,5″/4,2″) mit STL/3MF und Druckanleitung.
- Host-Renderer für Display-Vorschauen, Portal-Mock, CI, Release-Workflow, Web-Flasher.
