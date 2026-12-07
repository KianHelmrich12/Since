# Kleinserie: Fertigung und Qualitätssicherung

Ablauf für eine kleine Serie (etwa 5 bis 50 Geräte), vom Flashen bis zur Rücksendung.
Der Aufbau eines einzelnen Geräts steht in [assembly.md](assembly.md), die einmalige
Hardware-Abnahme des Designs in [abnahme.md](abnahme.md). Dieses Dokument beschreibt, was
**jedes** Gerät durchläuft.

> Alle Prüfschritte am Gerät sind **MANUELL PRÜFEN**: Ergebnis ins Prüfprotokoll eintragen,
> nie Erfolg annehmen.

## 1. Vorbereitung pro Serie
- **Release festlegen.** In Serie geht nur ein getaggtes Release (`vX.Y.Z`), nie ein lokaler
  Build (`X.Y.Z-dev+<commit>`). Die Version steht später auf dem Etikett.
- **Artefakte laden** vom GitHub Release: `firmware.factory.bin`, `firmware.bin`,
  `littlefs.bin`, `SHA256SUMS`. Prüfsummen kontrollieren:
  ```sh
  sha256sum -c SHA256SUMS        # macOS: shasum -a 256 -c SHA256SUMS
  ```
- **Design-Abnahme erledigt:** Alle Punkte in [abnahme.md](abnahme.md) sind für dieses
  Hardware-Design einmal abgehakt. Neue Bauteil-Lieferungen (anderes Panel, anderer
  RTC-Händler) bekommen ein Mustergerät mit voller Abnahme.
- **Bauteile** nach [hardware/BOM.md](../hardware/BOM.md), Gehäuseteile aus
  [enclosure/exports/](../enclosure/exports/). Akkus vor dem Einbau auf Polarität des
  JST-Steckers prüfen (siehe [hardware/wiring.md](../hardware/wiring.md)).
- **Prüfmittel:** Multimeter (Spannung), für Stichproben ein Strommessgerät für µA (siehe
  [power.md](power.md)), ein Handy mit WLAN und der since-App, USB-C-Kabel mit Datenleitungen.

## 2. Flashen
Ein neues Gerät wird immer **komplett** geflasht (Factory-Image ab Adresse 0 plus LittleFS),
damit Bootloader, Partitionstabelle, Firmware und Web-UI zusammenpassen und der NVS leer ist.

### Variante A: Web-Flasher (empfohlen)
1. Chrome oder Edge am Rechner öffnen, den Web-Flasher auf GitHub Pages aufrufen
   (`https://kianhelmrich12.github.io/Since/`, Quelle: [flasher/](flasher/)).
2. Gerät per USB-C anschließen, „Installieren“ wählen, den seriellen Port auswählen.
3. Die Frage nach dem Löschen des Geräts mit **Ja** beantworten (neue Geräte immer löschen).
4. Warten, bis der Flasher „fertig“ meldet. Das Gerät startet neu.

### Variante B: esptool (Kommandozeile, auch für Stationen ohne Chrome)
```sh
pip install esptool
esptool --chip esp32s3 --port <PORT> erase-flash
esptool --chip esp32s3 --port <PORT> --baud 921600 write-flash \
  0x0 firmware.factory.bin \
  0xc90000 littlefs.bin
```
- `<PORT>` ist z. B. `/dev/ttyACM0`, `/dev/cu.usbmodem…` oder `COM5`.
- Ältere esptool-Versionen (4.x) schreiben `erase_flash` und `write_flash` mit Unterstrich.
- Die LittleFS-Adresse `0xc90000` (= 13172736) stammt aus
  [flasher/manifest.json](flasher/manifest.json) und der Partitionstabelle
  `default_16MB.csv`. Ändert sich die Partitionstabelle, gilt der Wert aus dem Manifest des
  jeweiligen Releases.
- Erscheint kein Port: am XIAO-Modul **B** (Boot) gedrückt halten, **R** (Reset) kurz drücken,
  B loslassen und erneut flashen. **MANUELL PRÜFEN**, ob das beim EE04 im Gehäuse erreichbar ist;
  sonst vor dem Einbau flashen.

### Nach dem Flashen
- Display zeigt „Willkommen!“.
- Optional seriell prüfen (`pio device monitor -b 115200` oder ein beliebiges Terminal mit
  115200 Baud): `since X.Y.Z, wake=0` mit der Release-Version.

## 3. Endprüfung (pro Gerät)
Die Endprüfung ist eine Kurzfassung von [abnahme.md](abnahme.md). Reihenfolge einhalten; der
Werksreset am Ende sorgt dafür, dass keine Prüfdaten beim Kunden ankommen.

| # | Prüfung | Soll |
|---|---|---|
| 1 | Sichtprüfung: Gehäuse, Fenster, Panel sitzt gerade, Schalter, USB-C, Taster bewegen sich frei | keine Mängel |
| 2 | Einschalten (Schalter) | Display zeigt „Willkommen!“ (bzw. bleibt bei Prüfwiederholung auf dem letzten Bild) |
| 3 | Taste 1 kurz | Setup-Screen mit QR-Code, WLAN-Name `since-XXXX`, Passwort, Passkey |
| 4 | Handy mit dem Hotspot verbinden (QR-Code) | Portal öffnet sich (sonst `http://192.168.4.1`) |
| 5 | Portal → Status: „Firmware“ | gleich der Release-Version |
| 6 | Portal → Status: „Akku“ mit Multimeter an den Akku-Kontakten vergleichen | Abweichung < 50 mV |
| 7 | Portal → Uhrzeit: „Uhrzeit vom Handy übernehmen“, dann Status: „Uhr“ | richtige Uhrzeit, kein „Zeit verloren“ |
| 8 | Testeinstellung speichern (Name „Test“, beliebiges Datum), „Fertig“ | Display zeigt die Testdaten |
| 9 | Taste 2 und Taste 3 | Neuzeichnen bzw. Wechsel Standard ↔ Minimal |
| 10 | Schalter aus, USB ab, 1 min warten, wieder ein, Taste 1, Status | Uhrzeit stimmt noch (RTC + Knopfzelle), Einstellungen noch da |
| 11 | App: „Gerät suchen“, `since-XXXX` koppeln (Passkey vom Display), Status lesen | Kopplung klappt, Status kommt an |
| 12 | Diagnose (siehe Abschnitt 6): `diag.rolledBack`, `diag.pendingVerify`, `rtcOk`, `rtcLostPower` | `false`, `false`, `true`, `false` |
| 13 | USB-C-Ladegerät anstecken | Status: `charging` ist `true` (sofern ermittelbar) |
| 14 | Stichprobe, jedes 10. Gerät: Ruhestrom nach [power.md](power.md) | < 50 µA |
| 15 | Taste 1 zehn Sekunden halten (Werksreset) | Display zeigt „Willkommen!“ |
| 16 | Schalter aus | Gerät lagerfähig |

Fällt ein Punkt durch: Gerät mit Zettel „gesperrt“ markieren, Fehler im Protokoll notieren,
nicht ausliefern. Nach der Reparatur die komplette Endprüfung wiederholen.

### Prüfprotokoll (Vorlage)
| Gerätename | Firmware | Datum | Prüfer | 1–13 ok | Akku Soll/Ist (mV) | Ruhestrom (µA) | Werksreset | Bemerkung |
|---|---|---|---|---|---|---|---|---|
| since-XXXX | X.Y.Z | | | | | | | |

Das Protokoll bleibt beim Hersteller (nicht im Repo, es kann Kundendaten enthalten).

## 4. Kennzeichnung
Etikett auf der Rückseite (oder innen im Batteriefach), gut lesbar und abriebfest:
- **Gerätename `since-XXXX`.** XXXX sind die letzten zwei Bytes der WLAN-MAC in Hex; so heißen
  auch Hotspot und Bluetooth-Gerät. Ablesen: Setup-Screen, Portal-Überschrift oder `name` aus
  `/api/status`.
- **Firmware-Version** zum Zeitpunkt der Auslieferung, z. B. `FW 1.0.0`. Spätere OTA-Updates
  ändern sie; die aktuelle steht immer im Portal-Status.
- **Charge/Datum** (z. B. `2026-12`) für die Rückverfolgung zum Prüfprotokoll.
- Hinweise zum Akku (LiPo, nicht öffnen, nicht über den Hausmüll entsorgen) und
  Projekt-URL bzw. QR-Code zur Doku.

Rechtliches vor dem **Verkauf** klären (kein Rechtsrat): Das Gerät enthält Funk (WLAN, Bluetooth)
und einen Lithium-Akku. In der EU betrifft das u. a. CE-Kennzeichnung nach der
Funkanlagenrichtlinie, Elektro- und Batterierecht (Registrierung, Rücknahme) und
Kennzeichnungspflichten. Für Geschenke im privaten Umfeld gilt das meist nicht in gleichem Maß.

## 5. Verpackung und Versand
- Gerät nach dem Werksreset **ausgeschaltet** verpacken; das Display zeigt dauerhaft
  „Willkommen!“.
- Akku vorher auf etwa 50–80 % laden: genug für die Einrichtung, schonend für die Lagerung.
- Beilegen: ausgedruckte [Kurzanleitung](kurzanleitung.md), optional USB-C-Kabel.
- Display-Fenster mit Schutzfolie oder Papier abdecken, Gerät stoßsicher polstern.
- Versand mit eingebautem Lithium-Ionen-Akku: Vorgaben des Versanddienstleisters beachten
  (in der Regel „Lithium-Ionen-Batterien in Ausrüstung“, UN 3481, Kennzeichnungspflicht je
  nach Dienstleister).

## 6. Diagnose aus dem Portal-Status lesen
Gilt für die Endprüfung und für Rücksendungen.

1. Taste 1 drücken, Handy oder Laptop mit dem Hotspot `since-XXXX` verbinden.
2. Portal → **Status** zeigt die wichtigsten Werte (Akku, Firmware, Uhr, letzter Zeit-Sync).
3. Vollständig: `http://192.168.4.1/api/status` im Browser öffnen, oder am Laptop:
   ```sh
   curl http://192.168.4.1/api/status
   ```
   Dasselbe Objekt liefert die App über BLE (`getStatus`). Felder:
   [ble-protocol.md](ble-protocol.md) (Status-Objekt) und
   [update-protocol.md](update-protocol.md) (`update`, `diag`).

| Feld | Normal | Auffällig → Maßnahme |
|---|---|---|
| `fw` | aktuelles Release | älter → Update per OTA, Web-Flasher oder USB |
| `batteryMv` / `batteryPercent` | 3600–4200 mV | `0` = kein Akku erkannt (Stecker, Schalter, Akku defekt); stark abweichend vom Multimeter → Messung prüfen |
| `charging` | `true` am Ladegerät | bleibt `false` am Ladegerät → Kabel, Ladeschaltung; `null` = nicht ermittelbar |
| `rtcOk` | `true` | `false` → RTC nicht erreichbar: I²C-Verdrahtung, Lötstellen ([wiring.md](../hardware/wiring.md)) |
| `rtcLostPower` | `false` | `true` → Knopfzelle (LIR2032) leer, fehlt oder Ladeschaltung am ZS042 falsch umgebaut |
| `lastSync` | Zeitstempel oder `0` | `0` mit NTP an → WLAN-Daten oder Erreichbarkeit prüfen |
| `update.state` / `update.error` | `idle`, `""` | Fehlercode nach [update-protocol.md](update-protocol.md#fehlercodes) |
| `diag.resetReason` | `deepsleep`, `poweron` | wiederholt Brownout, Watchdog oder Absturz → Akku/Stromversorgung prüfen, serielle Ausgabe mitschneiden |
| `diag.bootCount` | steigt langsam | springt schnell hoch → Gerät startet ständig neu (INT-Leitung, Absturz) |
| `diag.rolledBack` | `false` | `true` → letztes OTA-Update ist nicht hochgekommen und wurde zurückgerollt; Version prüfen, ggf. per USB flashen |
| `diag.pendingVerify` | `false` | bleibt `true` → neue Firmware hat noch keinen vollständigen Weckzyklus geschafft |

Die genauen Werte von `resetReason` legt die Firmware fest; bei Unklarheit die serielle Ausgabe
(115200 Baud) mitschneiden.

## 7. Rücksendungen
1. **Eingang erfassen:** Gerätename vom Etikett, Datum, Fehlerbeschreibung des Kunden.
2. **Zuerst diagnostizieren, nicht zurücksetzen.** Status-JSON nach Abschnitt 6 speichern,
   Foto vom Display, ggf. serielle Ausgabe. Ein Werksreset vorher löscht Hinweise.
3. **Akku prüfen:** aufgebläht, heiß oder beschädigt → nicht laden, nicht weiterverwenden,
   fachgerecht entsorgen.
4. **Fehler eingrenzen** anhand der Tabelle oben; Firmware-Fehler mit den Diagnosedaten als
   Issue melden (Vorlage „Fehlerbericht“). Name, Anlass, Datum und WLAN-Daten des Kunden
   dabei **nicht** veröffentlichen.
5. **Reparieren**, dann neu flashen (Variante A oder B mit Löschen) und die komplette
   Endprüfung (Abschnitt 3) wiederholen.
6. **Datenschutz:** Im NVS stehen Kundendaten (Name, Ereignis, WLAN-Zugangsdaten). Geht das
   Gerät an jemand anderen, vorher `erase-flash` bzw. Web-Flasher mit Löschen, nicht nur
   Werksreset per Taste.
7. **Dokumentieren:** Ursache und Maßnahme im Prüfprotokoll beim Gerätenamen eintragen.
   Häufen sich Ursachen (z. B. Knopfzelle, Panel), Design oder Stückliste anpassen.
