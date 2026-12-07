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
