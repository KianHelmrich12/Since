# Stromverbrauch

Ziel: **< 50 µA** im Deep Sleep (gesamtes Gerät, am Akku gemessen).

> Status: **MANUELL PRÜFEN – noch nicht gemessen.** Ergebnisse unten eintragen.

## Was im Schlaf noch Strom zieht
| Verbraucher | Zustand im Schlaf | Erwartung |
|---|---|---|
| ESP32-S3 Deep Sleep, RTC-Peripherie an (ext1 + Pull-up) | an | ~10–20 µA |
| VCC_3V3 (Panel, Onboard-Flash, DS3231-VCC) | **aus** (GPIO43 LOW, 100k Pull-down) | ~0 |
| Akku-Teiler | **aus** (ADC_EN LOW) | ~0 |
| PMIC SY6974B + Schutzschaltung des Akkus | an | Datenblatt/Messung |
| DS3231 | aus der LIR2032 versorgt | belastet den LiPo nicht |
| E-Paper | Hibernate, Bild bleibt stehen | ~0 |

## Hochrechnung mit dem Emulator
`python3 firmware/tools/sim.py --config shared/fixtures/config/valid/full.json --until-empty`
spielt die echten Weckzyklen (`since::runCycle`) im Zeitraffer durch. Die Werte sind **Annahmen**,
bis unten echte Messwerte stehen.

| Annahme | Wert |
|---|---|
| Ruhestrom | 20 µA (`--sleep-ua`) |
| Wach ohne Zeichnen | 0,3 s × 40 mA |
| Vollbild-Refresh | 4,5 s × 35 mA (`--draw-ms`, `--draw-ma`) |
| Selbstentladung LiPo | 2 %/Monat |

Ergebnis für Layout „Standard“, Modus „auto“, 2000 mAh (Stand dieses Commits):

| | mAh/Tag |
|---|---|
| Schlaf | 0,48 |
| Aufwachen + Zeichnen (2 Zyklen/Tag, ~1 Refresh/Tag) | 0,05 |
| Selbstentladung | 1,33 |
| **Summe** | **1,86** → etwa **1050 Tage** bis „Bitte laden“ |

Den Verbrauch bestimmen also der Ruhestrom und die Selbstentladung, nicht das Display. Jedes
µA Ruhestrom kostet etwa 0,024 mAh/Tag. Mit `showTime` (stündlich) steigt der aktive Anteil auf
etwa 1 mAh/Tag.

### Teil-Refresh

Seit dem Teil-Refresh (`since_core/refresh.h`, `src/display.cpp`) zeichnet das Gerät kleine
Textänderungen nur im geänderten Bereich neu. Die Regeln (Ghosting-Schutz) stehen in
`refresh.h`: voll beim Einschalten, nach Taste 2, bei Setup/„Bitte laden“, bei Wechsel der
Bildschirmart, nach 12 Teil-Refreshes, wenn der letzte Voll-Refresh 23–24 h alt ist und bevorzugt
im ersten Zeichnen nach 02:00. Ein zusätzlicher Refresh ohne Textänderung findet nie statt.

| Annahme | Wert |
|---|---|
| Voll-Refresh | 4,5 s × 35 mA = 158 mAs (`--draw-ms`, `--draw-ma`, unverändert) |
| Teil-Refresh | 1,2 s × 35 mA = 42 mAs (`--partial-ms`, `--partial-ma`) |
| Teil-Refresh enthält | Panel-Init, altes Bild rendern und als alt + neu schreiben (2 × 48 KB SPI), neues Bild im Fenster schreiben, schnelle Wellenform |
| Zustand (gezeigtes Modell, Zähler) | RTC-Slow-Memory (≤ 1 KB), kein Flash-Schreiben |
| Ruhestrom | unverändert: das RTC-Slow-Memory ist für `RTC_DATA_ATTR` ohnehin versorgt |

GxEPD2 1.6.9 nennt für dieses Panel (Treiber `GxEPD2_750_GDEY075T7`) als Wartezeiten 1,2 s für
den Voll-Refresh (schnelle Wellenform, `useFastFullUpdate`) und 0,45 s für den Teil-Refresh.
Die Tabelle rechnet bewusst vorsichtig mit 4,5 s bzw. 1,2 s, bis echte Messwerte unten stehen
(**MANUELL PRÜFEN**, docs/abnahme.md „Teil-Refresh“).

Ergebnis `python3 firmware/tools/sim.py --config … --until-empty --quiet`, 2000 mAh
(„vorher“ = `--no-partial`, entspricht dem Stand vor dem Teil-Refresh):

| Config | Refreshes/Tag | aktiv mAh/Tag | Summe mAh/Tag | „Bitte laden“ nach |
|---|---|---|---|---|
| `full.json` (Standard, ohne Uhrzeit), vorher | 1,0 voll | 0,051 | 1,864 | 1052 Tagen |
| `full.json` (Standard, ohne Uhrzeit), mit Teil-Refresh | 1,0 voll (14 Teil in ~2,9 Jahren) | 0,051 | 1,864 | 1052 Tagen |
| `full.json` + `showTime` (stündlich), vorher | 24 voll | 1,134 | 2,947 | 665 Tagen |
| `full.json` + `showTime` (stündlich), mit Teil-Refresh | 2 voll + 22 Teil | 0,428 | 2,241 | **875 Tagen** |

Bei einem Zeichnen pro Tag ist jedes Zeichnen ein Voll-Refresh (24-h-Regel), der Verbrauch
bleibt gleich. Mit Uhrzeit-Anzeige spart der Teil-Refresh etwa 0,7 mAh/Tag (+32 % Laufzeit);
dann bestimmen Ruhestrom und Selbstentladung wieder den Verbrauch.

## Messung
1. Strommessgerät mit µA-Bereich (oder einen Power-Profiler wie Nordic PPK2) **in Reihe zum Akku** schalten: Akku → Messgerät → JST-Stecker.
2. USB abziehen (sonst versorgt der Laderegler).
3. Gerät starten. Es zeichnet und geht schlafen, die serielle Ausgabe meldet „sleep until …“.
4. 30 s warten und den Ruhestrom ablesen. Zusätzlich die Ladung eines Weck-Zyklus messen (Display-Refresh) in mAs.
5. Hochrechnen: `Laufzeit [h] = 2000 mAh / (I_sleep + Q_wake × Wakes/h / 3600)`.

## Ergebnisse
| Datum | Firmware | Zustand | Strom | Messgerät | Notiz |
|---|---|---|---|---|---|
| | | Deep Sleep | | | |
| | | Refresh (Peak / Dauer) | | | |

## Fehlerfälle
Was die Firmware tut, damit Abstürze, Unterspannung und fehlerhafte Updates den Akku nicht leeren
(Logik in `since_core/boot.*`, Anbindung in `src/boot_guard.*`, getestet in `test/test_boot`
und `tools/emulator_check.py`).

| Fall | Erkennung | Reaktion |
|---|---|---|
| Hänger (WLAN, Display, I²C) | Task-Watchdog, 60 s | Panic → Neustart, zählt als Absturz |
| Einzelner Absturz (Panic, Watchdog) | Reset-Grund | normaler Neustart mit Neuzeichnen |
| Absturzschleife | 3 Abstürze in Folge ohne abgeschlossenen Zyklus | **1 h Deep Sleep** vor jedem weiteren Versuch; Tasten wecken weiterhin (eine klemmende Taste wird ausgenommen) |
| Klemmende Taste | seit dem Aufwachen durchgehend gedrückt, auch 5 s nach Ende des Zyklus | Die Taste weckt nicht mehr, das Gerät prüft stündlich, ob sie wieder frei ist (`since_core/wake.*`). Vorher weckte sie sofort wieder und leerte den Akku |
| Unterspannung (Brownout) | Reset-Grund `brownout` | zählt zur Absturzserie, aber keine Pause: der Zyklus zeichnet nicht, kein NTP, Schlaf im Takt „Akku kritisch“ |
| Neue Firmware stürzt ab | 3 Starts ohne Bestätigung | Rollback auf die vorherige OTA-Partition (`diag.rolledBack`) |
| Neue Firmware stürzt schon vor `setup()` ab | ESP-IDF-Bootloader (`PENDING_VERIFY`) | Bootloader schaltet beim nächsten Start selbst zurück |
| Rollback fällig, aber keine Vorversion | anderer Slot leer oder ungültig | Firmware bleibt, `diag.pendingVerify` bleibt `true`, die Pause bei Absturzschleifen greift |

Eine Absturzserie endet mit dem ersten abgeschlossenen Weckzyklus oder durch Trennen des Akkus.
Neue Firmware bekommt ihre 3 Starts ohne Pause, damit der Rollback schnell greift.

**Strombedarf im schlimmsten Fall:** Ohne Pause hielte eine Absturzschleife das Gerät dauerhaft
wach (~40 mA, mit WLAN mehr); ein 2000-mAh-Akku wäre nach etwa 2 Tagen leer. Mit Pause bleibt
ein Startversuch pro Stunde von höchstens 60 s (Watchdog), im Mittel also unter 0,7 mA. Kurze
Abstürze kosten nur einige mAs pro Stunde.

**Flash-Schreibzugriffe:** Der Boot-Wächter schreibt den NVS nur bei Zustandswechseln (Update
installiert, bestätigt, Rollback, Beginn und Ende einer Absturzserie), nie im Normalbetrieb. Der
Startzähler für `diag.bootCount` liegt im RTC-Speicher. Am Ruhestrom ändert sich nichts.
