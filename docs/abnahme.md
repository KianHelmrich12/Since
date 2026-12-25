# Hardware-Abnahme (MANUELL PRÜFEN)

Diese Punkte lassen sich nicht ohne Gerät prüfen. Bitte abhaken und die Ergebnisse (Fotos,
Messwerte, serielle Ausgabe) zurückmelden. Erst danach wird `v1.0.0` getaggt.

## Phase 3 – Bring-up
- [ ] Verdrahtung nach [hardware/wiring.md](../hardware/wiring.md) aufgebaut, Umbauten am ZS042 erledigt
- [ ] Nach dem Flashen zeigt das Display „Willkommen!“. Serielle Ausgabe: `since 0.9.0, wake=0`
- [ ] Panel-Controller passt (UC8179 / GxEPD2_750_GDEY075T7). Falls das Bild gestört ist: Aufdruck des Panels melden
- [ ] RTC: Uhrzeit im Portal stellen, USB und Akku 1 min trennen, wieder anschließen → Status zeigt die richtige Uhrzeit, kein „Uhrzeit einstellen“
- [ ] Akkuspannung im Portal (Status) mit dem Multimeter vergleichen (Abweichung < 50 mV, sonst Faktor kalibrieren)

## Phase 4 – Darstellung
- [ ] Standard-, Minimal- (Taste 3), Setup-, Meilenstein- und „Bitte laden“-Screen sehen aus wie in [previews/](previews/). Umlaute und „·“ werden korrekt dargestellt

## Phase 5 – Strom
- [ ] Ruhestrom nach [power.md](power.md) gemessen und eingetragen (Ziel < 50 µA)
- [ ] Im Schlaf liegen an GPIO8 (INT) ≈ 3,3 V an, und das Gerät wacht nicht dauernd auf
- [ ] Gerät wacht zur erwarteten Zeit auf (serielle Ausgabe „sleep until …“) und zeichnet nur bei Änderung neu

## Phase 6 / 6b – Einrichtung
- [ ] Taste 1 → Hotspot erscheint, QR-Code verbindet das Handy, Portal öffnet sich automatisch
- [ ] Einstellungen speichern, „Uhrzeit vom Handy übernehmen“, „Fertig“ → Display zeigt die Daten
- [ ] Nach einem Neustart (RESET) sind die Einstellungen noch da
- [ ] Firmware-Update über „Mehr“ funktioniert
- [ ] App: Gerät finden, mit dem Passkey koppeln, Einstellungen und Uhrzeit setzen, Setup beenden

## Phase 7 – Robustheit
- [ ] Mit WLAN und NTP: serielle Ausgabe zeigt den Sync, Status zeigt „Letzter Zeit-Sync“
- [ ] Taste 1 zehn Sekunden halten → Werksreset, Display zeigt „Willkommen!“

## Phase 8 – Gehäuse
- [ ] `bay_test` passt an die Platine (USB-C, Taster, Schalter)
- [ ] Panel sitzt im Frontrahmen, Fenster deckt den aktiven Bereich ab
- [ ] Gerät steht stabil auf dem Aufsteller, Wandaufhängung hält

## Update & Rollback
Der Rollback lässt sich nur auf echter Hardware prüfen. Benötigt werden ein USB-Kabel, der
serielle Monitor (`pio device monitor -b 115200`) und ein Handy mit dem Portal. Den Status liest
man im Portal oder über `GET /api/status` ab (Feld `diag`). Vertrag:
[update-protocol.md](update-protocol.md), Logik: `src/boot_guard.h`.

Vorbereitung: drei Test-Images bauen. Sie bleiben lokal und werden nie veröffentlicht. Die
Umgebungsvariable fügt nur ein Define hinzu, `platformio.ini` bleibt unverändert:
```sh
cd firmware
pio run -e ee04 && cp .pio/build/ee04/firmware.bin good.bin
PLATFORMIO_BUILD_SRC_FLAGS="-DSINCE_TEST_CRASH=1" pio run -e ee04 && cp .pio/build/ee04/firmware.bin panic.bin
PLATFORMIO_BUILD_SRC_FLAGS="-DSINCE_TEST_CRASH=2" pio run -e ee04 && cp .pio/build/ee04/firmware.bin hang.bin
pio run -e ee04 -t upload          # Ausgangszustand: gute Firmware per USB
```
- [ ] **Ausgangszustand:** Nach dem Flashen meldet die serielle Ausgabe `boot: reset=poweron count=1 pending=0 …`. `diag` zeigt `resetReason: "poweron"`, `rolledBack: false` und `pendingVerify: false`. Nach einem Weckzyklus (Taste 2) steigt `bootCount`, `resetReason` ist dann `deepsleep`.
- [ ] **Gutes Update bestätigt sich:** Taste 1 → Portal → „Mehr“ → Firmware-Update mit `good.bin`. Nach dem Neustart zeigt die serielle Ausgabe `pending=1 tries=1` und danach `boot: neue Firmware bestätigt`. Anschließend ist `diag.pendingVerify` `false`, ein Rollback findet nicht statt. Drei weitere Weckzyklen mit Taste 2: es wird nichts mehr gezählt (`tries=0`).
- [ ] **Fehlerhaftes Update (Panic) → Rollback:** `panic.bin` im Portal hochladen. Erwartet: `SINCE_TEST_CRASH=1` mit Panic-Backtrace insgesamt dreimal (`tries=1`, `2`, `3`), danach `boot: Bild unbestätigt nach 3 Starts, zurück auf app…` und ein Neustart der vorherigen Firmware. Das Display zeigt wieder das normale Bild. `diag`: `rolledBack: true`, `pendingVerify: false`, `resetReason: "software"`.
- [ ] **rolledBack bleibt sichtbar:** Auch nach weiteren Weckzyklen ist `rolledBack` `true`. Nach dem nächsten erfolgreichen Update mit `good.bin` ist es wieder `false`.
- [ ] **Fehlerhaftes Update (Hänger) → Watchdog → Rollback:** `hang.bin` im Portal hochladen. Jeder Start hängt etwa 60 s und endet mit einem Task-Watchdog-Reset (`reset=watchdog`). Nach dem dritten folgt der Rollback wie oben, insgesamt nach etwa 3–4 min.
- [ ] **Stromausfall während der Prüfung:** `panic.bin` hochladen. Nach dem ersten Absturz den Akku mit dem Schalter trennen und USB abziehen, 10 s warten, wieder einschalten. Die serielle Ausgabe zeigt `reset=poweron count=1` und den nächsten Versuch (`tries=2`, nicht wieder `tries=1`). Danach folgt der Rollback.
- [ ] **Absturzschleife einer bestätigten Firmware (Pause):** `panic.bin` per USB flashen (`PLATFORMIO_BUILD_SRC_FLAGS="-DSINCE_TEST_CRASH=1" pio run -e ee04 -t upload`). Per USB geflasht gilt es nicht als Update, also gibt es keinen Rollback. Nach dem dritten Panic in Folge meldet die serielle Ausgabe `boot: Absturzschleife, Pause 3600 s`, und das Gerät schläft. Den Strom im Schlaf messen: er muss dem normalen Ruhestrom entsprechen. Ein Tastendruck weckt das Gerät für genau einen weiteren Versuch, nach dem Panic folgt sofort die nächste Pause. Danach `good.bin` per USB flashen: nach dem ersten Zyklus steht `fails=0`.
- [ ] **Rollback ohne Vorversion:** Mit `good.bin` (USB, liegt in app0) `panic.bin` per Portal installieren (landet in app1). Sofort danach app0 löschen: `esptool.py --chip esp32s3 erase_region 0x10000 0x640000` (Offsets aus `default_16MB.csv`). Nach dem 3. Start erscheint `boot: Rollback fällig, aber keine Vorversion`, `diag.pendingVerify` bleibt `true`, und es greift die Pause aus dem vorigen Punkt. Wiederherstellung per USB.
- [ ] **Bootloader-Netz:** Beim ersten Start nach einem Update per Portal meldet die serielle Ausgabe `boot: neues Bild, idf=pending`. Dann hat der ESP-IDF-Bootloader den Rollback-Zustand gesetzt und schaltet bei einem Absturz vor `setup()` selbst zurück. Steht dort `idf=new`, wertet der Bootloader den Zustand nicht aus: Das Software-Netz (3 Starts) funktioniert trotzdem, das Bootloader-Netz aber nicht. In diesem Fall melden.

## Robustheit
Alle Punkte **MANUELL PRÜFEN**, serielle Ausgabe mitlesen.
- [ ] **Klemmende Taste:** Taste 2 drücken und halten. Nach dem Neuzeichnen erscheint nach etwa 5 s `sleep: Taste klemmt …`, das Gerät schläft und zeichnet nicht in Dauerschleife. Loslassen: spätestens nach 1 h weckt die Taste wieder, die anderen beiden Tasten wecken die ganze Zeit.
- [ ] **„Fertig“ während eines Updates:** Update starten und sofort „Fertig“ drücken. Der Setup-Modus bleibt an, bis das Update installiert ist, danach startet das Gerät neu.
- [ ] **Stromausfall beim Schreiben der Web-UI:** Update mit neuem `littlefs.bin` starten und den Strom trennen, sobald der Fortschritt nach der Firmware weiterläuft. Danach startet die alte Firmware, und ein erneutes Update installiert beide Images.
- [ ] **Falscher Code:** Im Portal zehnmal einen falschen Code eingeben. Danach wird auch der richtige abgelehnt, nach einem neuen Setup-Modus gilt der neue Code.
- [ ] **Upload ohne Datei:** `curl -X POST http://192.168.4.1/api/ota` und dasselbe mit `-H 'Content-Type: text/plain' -d x` melden HTTP 400. Das Gerät startet nicht neu.
- [ ] **Falscher Passkey:** Fünfmal mit falschem Passkey koppeln. Danach ist das Gerät in der App nicht mehr zu finden, das Portal funktioniert weiter.

## Temperatur
Der Temperatursensor der DS3231 steuert Display-Schutz, Akku-Korrektur und Update-Sperre
(Regeln: `since_core/temperature.h`, [ble-protocol.md](ble-protocol.md) unter „Status-Objekt“).
Benötigt werden ein Kühlschrank (≈ 4–7 °C), ein Gefrierfach (≈ −18 °C), ein Thermometer, das mit
ins Gerät bzw. direkt neben die Platine gelegt wird, das USB-Kabel für die serielle Ausgabe
(`temp: … C`) und das Handy mit Portal oder App. Akku vorher voll laden. Kondenswasser: das Gerät
nach dem Gefrierfach in einem verschlossenen Gefrierbeutel auftauen lassen, erst danach öffnen.
- [ ] **Raumtemperatur:** Setup-Modus, Status in App oder Portal: `temperatureC` weicht höchstens
  ±3 °C vom Thermometer ab (Genauigkeit DS3231 laut Datenblatt). Die App zeigt die Temperatur
  unter „Status“.
- [ ] **Negativer Wert:** Gerät mindestens 1 h ins Gefrierfach legen, danach Taste 2 drücken und
  sofort die serielle Ausgabe lesen (Gerät dafür kurz herausnehmen, USB anstecken). Erwartet
  `temp: -1x.xx C` mit negativem Vorzeichen, nicht 2xx °C, und
  `temp: Display ausserhalb 0..50 C, altes Bild bleibt`. Das Display bleibt unverändert, es blitzt
  nicht.
- [ ] **Stündlicher neuer Versuch:** Im Gefrierfach lassen. Die serielle Ausgabe beim nächsten
  Aufwachen (oder `sleep until …`) zeigt einen Abstand von 3600 s statt bis zur nächsten
  Tagesgrenze.
- [ ] **Hysterese und Rückkehr:** Gerät herausnehmen und im Beutel auftauen lassen. Zwischen 0 und
  2 °C wird noch nicht gezeichnet. Spätestens eine Stunde nachdem das Thermometer über 2 °C zeigt,
  zeichnet das Gerät das aktuelle Bild (auch ein im Frost erzwungenes Neuzeichnen per Taste 2 wird
  nachgeholt). Das Bild ist vollständig, ohne Geisterbilder.
- [ ] **Kühlschrank (im Bereich):** Gerät 1 h in den Kühlschrank. Taste 2 zeichnet normal (über
  2 °C). Die serielle Ausgabe zeigt den Wert, er passt ±3 °C zum Thermometer.
- [ ] **Akku in der Kälte:** Mit Akku um 3,5 V (Labornetzteil statt Akku oder fast leerer Akku)
  im Kühlschrank: Unter 10 °C erscheint „Bitte laden“ erst unterhalb von ≈ 3,48–3,49 V
  (Korrektur 2 mV/°C, höchstens 40 mV). Ein Akku unter 3,46 V bleibt auch im Gefrierfach kritisch.
- [ ] **Update-Sperre:** Im Kühlschrank ist ein Update möglich (über 0 °C). Direkt aus dem
  Gefrierfach (unter 0 °C) meldet „Update installieren“ den Fehler `temperature`, die App zeigt
  „Das Gerät ist zu kalt oder zu warm für ein Update …“. Die Firmware bleibt unverändert.
- [ ] **Wärme (optional):** Gerät in die Nähe einer Heizung bis über 45 °C (nie über 60 °C):
  Update wird mit `temperature` abgelehnt. Über 50 °C wird nicht mehr gezeichnet, unter 48 °C
  wieder.
- [ ] **Ruhestrom:** Das Lesen der Temperatur ändert den Schlafstrom nicht (gleicher Wert wie in
  Phase 5).

## Teil-Refresh
Regeln und Logik: `firmware/lib/since_core/src/refresh.h`, Ansteuerung: `firmware/src/display.cpp`
(GxEPD2 `GxEPD2_750_GDEY075T7`, schnelle Teil-Wellenform aus dem OTP). Der Emulator prüft nur
Entscheidung und Fenster; Ghosting, Bildqualität und Strom lassen sich nur am echten Panel
prüfen. Benötigt: serielle Ausgabe (`pio device monitor -b 115200`), Handy für Portal und Fotos,
Strommessgerät bzw. Power-Profiler wie in [power.md](power.md) „Messung“.

Vorbereitung: Im Portal ein Ereignis mit **Uhrzeit anzeigen** speichern (dann ändert sich der
Text stündlich), „Fertig“. Jeder Zyklus meldet seriell
`refresh: full|partial (<Grund>) window x,y wxh, partials since full n`. Für den Langlauf das
Gerät am Abend starten (z. B. 18:00) und bis zum nächsten Vormittag laufen lassen.

- [ ] **Erster Refresh voll:** Einschalten (RESET) und das Ende von „Fertig“ zeigen `refresh: full (unknown_content)` bzw. `full (forced)`, das Panel blinkt wie bisher.
- [ ] **Teil-Refresh sichtbar richtig:** Der nächste stündliche Wechsel meldet `partial (partial)` mit einem Fenster um die Kopfzeile (typisch 672×36 px bei y≈223). Das Panel blinkt nicht; nur die Kopfzeile ändert sich. Rest des Bildes (Titel, Akku-Symbol, Ränder) bleibt unverändert, keine Streifen, keine invertierten oder grauen Flächen außerhalb des Fensters. Foto machen.
- [ ] **Kein Müll nach dem Deep Sleep:** Mehrere Teil-Refreshes hintereinander (jeweils nach Deep Sleep, Panel war in Hibernate und stromlos) zeigen keine Reste des Bildes von vor zwei Zyklen und keine Störungen an den Fensterkanten (x auf 8 px ausgerichtet).
- [ ] **Ghosting nach N Teil-Refreshes:** Nach dem 12. Teil-Refresh in Folge (`partials since full 12`) das Panel fotografieren, schräg und frontal. Schatten früherer Ziffern in der Kopfzeile notieren (keine / schwach / deutlich). Der 13. Zyklus muss `full (partial_limit)` melden und das Ghosting vollständig entfernen (Foto). Bei deutlichem Ghosting schon vor dem 12. Teil-Refresh: Anzahl notieren und melden (dann `kMaxPartials` senken).
- [ ] **Nächtlicher Voll-Refresh:** In den Protokollen des Langlaufs meldet der erste Zyklus nach 02:00 Lokalzeit `full (nightly)` (falls nicht gerade ein `partial_limit` fällig war). Zwischen zwei Voll-Refreshes liegen nie mehr als 24 h und nie mehr als 12 Teil-Refreshes.
- [ ] **Bildschirmwechsel voll:** Taste 3 (Layout) und ein Meilenstein-Banner (Datum des Ereignisses auf heute stellen) melden `full (kind_change)`; Taste 2 `full (forced)`; Taste 1 (Setup-Screen mit QR) wird voll gezeichnet, nach „Fertig“ ebenfalls.
- [ ] **Bildqualität:** Text nach einem Teil-Refresh ist so schwarz und scharf wie nach einem Voll-Refresh (Fotos nebeneinander). Kein Grauschleier in hellen Flächen innerhalb des Fensters.
- [ ] **Kälte:** Die schnelle Teil-Wellenform nutzt eine feste Temperatur (GxEPD2: `useFastPartialUpdateFromOTP`). Einen Teil-Refresh bei ca. 5 °C (Kühlschrank, Gerät 30 min vorher hineinlegen) und bei Raumtemperatur vergleichen. Bei schlechtem Ergebnis melden.
- [ ] **Strom Teil-Refresh:** Power-Profiler in Reihe zum Akku, USB ab. Ladung eines ganzen Weckzyklus mit Teil-Refresh und mit Voll-Refresh (Taste 2) messen, jeweils in mAs und Dauer der Aktivphase. Annahme in `tools/sim` und power.md: Voll 4,5 s × 35 mA = 158 mAs, Teil 1,2 s × 35 mA = 42 mAs. Messwerte in power.md „Ergebnisse“ eintragen und `--draw-ms/--partial-ms` anpassen.
- [ ] **Ruhestrom unverändert:** Nach einem Teil-Refresh ist der Deep-Sleep-Strom gleich dem nach einem Voll-Refresh (Panel in Hibernate, VCC_3V3 aus).
- [ ] **Speicher:** Der Teil-Refresh braucht 48 KB Heap für das alte Bild. Die serielle Ausgabe zeigt nie `display: no memory for partial refresh` (sonst fällt das Gerät auf einen Voll-Refresh zurück).
