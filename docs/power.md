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
