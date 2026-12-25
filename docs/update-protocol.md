# since – Update-Protokoll (Version 1)

Verbindlicher Vertrag für alles, was mit Firmware-Updates zu tun hat:

| Teil | Wo |
|---|---|
| Release-Pipeline (baut und signiert) | `.github/workflows/release.yml`, `tools/release/` |
| Firmware (prüft und installiert) | `firmware/src/ota_update.*`, Logik in `since_core/update.*` |
| Portal und App (lösen aus, zeigen an) | `firmware/web/`, `app/` |

Test-Vektoren: `shared/fixtures/update/`. Sie sind mit einem **reinen Test-Schlüssel** signiert, siehe `test_key.json`, und gelten **nie** für echte Releases.

## Ablauf
```
git tag v1.2.3 → CI baut firmware.bin, littlefs.bin, APK → signiert Manifest (Ed25519)
             → GitHub Release (Assets) + GitHub Pages (Manifest, Binaries, Web-Flasher)
Gerät (mit WLAN) → lädt Manifest → prüft Signatur, Produkt, Version → lädt Binaries
             → prüft Größe und SHA-256 → schreibt in die inaktive OTA-Partition → Neustart
             → neue Firmware bestätigt sich nach einem erfolgreichen Zyklus, sonst Rollback
```

## URLs
- **Manifest:** `https://kianhelmrich12.github.io/Since/update/<channel>.json`. Der Kanal ist `stable`; `beta` ist vorgesehen, aber noch nicht genutzt.
- **Binaries:** liegen ebenfalls auf GitHub Pages, ohne Umleitung: `…/update/firmware-<version>.bin` und `…/update/littlefs-<version>.bin`. Zusätzlich hängen sie als Assets am GitHub Release.
- **App-Version:** `https://kianhelmrich12.github.io/Since/app/latest.json`, siehe unten.

Die Basis-URL steht in der Firmware als Build-Konstante (`SINCE_UPDATE_BASE_URL`), damit Forks eigene Kanäle betreiben können.

## Manifest
```json
{
  "schema": 1,
  "product": "since-ee04",
  "channel": "stable",
  "version": "1.2.3",
  "released": "2026-12-07T10:00:00Z",
  "minVersion": "0.9.0",
  "notes": "Kurztext für Portal und App",
  "firmware": { "url": "https://…/firmware-1.2.3.bin", "size": 1439600, "sha256": "<64 hex>" },
  "littlefs": { "url": "https://…/littlefs-1.2.3.bin", "size": 3538944, "sha256": "<64 hex>" },
  "signature": "<base64, 64 Byte Ed25519>"
}
```
- **`product`** muss exakt `since-ee04` sein, sonst wird abgelehnt. Das schützt vor falscher Hardware.
- **`version`** ist SemVer `MAJOR.MINOR.PATCH` mit optionalem `-pre`-Suffix. Installiert wird nur, wenn die Manifest-Version **größer** ist als die laufende. Eine Version mit Pre-Release-Suffix ist kleiner als dieselbe Version ohne Suffix (SemVer-Regeln).
- **`minVersion`:** Ist die laufende Firmware älter, ist kein OTA möglich. Status `failed`, Fehler `too_old`; das Gerät muss per USB oder Web-Flasher aktualisiert werden.
- **`littlefs`** ist optional. Fehlt das Feld, wird nur die Firmware aktualisiert.

### Signatur
Ed25519 nach RFC 8032 über diesen UTF-8-Text (jede Zeile mit `\n` abgeschlossen, Zahlen dezimal, Hash in Kleinbuchstaben):
```
since-update-v1
<product>
<channel>
<version>
<firmware.sha256>
<firmware.size>
<littlefs.sha256 oder leer>
<littlefs.size oder 0>
<minVersion oder leer>
```
- **Öffentlicher Schlüssel:** steht in der Firmware (`firmware/include/update_key.h`, 32 Byte). Der private Schlüssel liegt nur als GitHub-Secret `UPDATE_SIGNING_KEY` vor (Base64 des 32-Byte-Seeds).
- **Unsignierte Manifeste** werden immer abgelehnt (`bad_signature`), ebenso falsch signierte.
- **URLs und `notes`** sind nicht signiert. Sie beeinflussen nur, *woher* geladen wird; was installiert wird, sichern Größe und SHA-256 der signierten Zeilen ab.

## Gerät
- **Wann prüft es?**
  - Automatisch mit dem wöchentlichen NTP-Sync, wenn `autoUpdate` an ist und WLAN konfiguriert ist (Config v2).
  - Manuell im Portal oder in der App über `updateCheck`. Im Setup-Modus läuft dafür AP+STA, damit Portal und Internet gleichzeitig gehen.
- **Akku:** Ein Update startet nur bei Akku ≥ 40 % oder angeschlossenem USB, sonst `failed`/`low_battery`.
- **Temperatur:** Ein Update startet nur bei 0–45 °C am DS3231-Sensor (`status.temperatureC`), sonst `failed`/`temperature`. Geprüft wird nach dem Akku. Ohne Messwert (RTC fehlt) gibt es keine Sperre. Die Grenzen liegen innerhalb des Display-Bereichs (0–50 °C), damit die neue Firmware gleich nach dem Neustart zeichnen und sich bestätigen kann. Logik: `since::updateTemperatureOk`.
- **Reihenfolge:** Manifest → Firmware in die inaktive App-Partition schreiben (SHA-256 und Größe prüfen) → LittleFS, wenn das Feld vorhanden ist und sich der Hash von dem im NVS gespeicherten unterscheidet → Boot-Partition umschalten → Neustart.
- **Rollback:** Nach dem Neustart gilt die neue Firmware als „unbestätigt“ (`diag.pendingVerify`). Sie bestätigt sich nach dem ersten vollständigen Weckzyklus: Display gezeichnet, Alarm gesetzt. Bleibt die Bestätigung nach 3 Starts aus, schaltet das Gerät auf die vorherige Partition zurück (`diag.rolledBack = true`).

## API (Portal und BLE, gleiche Logik in `since_core/api.cpp`)
| HTTP | BLE-`op` | Wirkung |
|---|---|---|
| `POST /api/update/check` | `updateCheck` | Manifest laden und prüfen; das Ergebnis steht in `status.update` |
| `POST /api/update/start` | `updateStart` | Update installieren (über HTTP nur mit `X-Setup-Code`) |
| `GET /api/status` | `getStatus` | enthält `update` und `diag` |

Beide Aufrufe kehren sofort zurück. Den Fortschritt fragt man über `getStatus` ab.

### `status.update`
```json
{ "state": "downloading", "progress": 42, "available": "1.2.3", "notes": "…", "error": "", "lastCheck": 1795000000 }
```
- **`state`:** `idle` · `checking` · `downloading` · `verifying` · `installing` · `done` (Neustart folgt) · `failed`.
- **`available`:** `null`, wenn die laufende Version aktuell ist.

### `status.diag`
```json
{ "resetReason": "deepsleep", "bootCount": 12, "rolledBack": false, "pendingVerify": false }
```

### Fehlercodes
| Code | Bedeutung |
|---|---|
| `no_wifi` | kein WLAN konfiguriert oder nicht erreichbar |
| `network` | Download fehlgeschlagen |
| `bad_manifest` | Manifest unvollständig oder kein gültiges JSON |
| `bad_signature` | Signatur fehlt oder ist falsch |
| `wrong_product` | Manifest gehört zu einem anderen Gerät |
| `too_old` | laufende Firmware ist älter als `minVersion` |
| `up_to_date` | keine neuere Version vorhanden (nur bei `updateStart`) |
| `hash_mismatch` | SHA-256 stimmt nicht |
| `size_mismatch` | Dateigröße stimmt nicht |
| `flash_error` | Schreiben in den Flash fehlgeschlagen |
| `low_battery` | Akku zu schwach für ein Update |
| `temperature` | Gerät zu kalt oder zu warm für ein Update (erlaubt 0–45 °C) |
| `busy` | es läuft bereits ein Update |
| `unsupported` | Gerät oder Emulator kann keine Updates |

## App-Version (`app/latest.json`)
```json
{ "versionName": "1.2.3", "versionCode": 10203, "apkUrl": "https://github.com/KianHelmrich12/Since/releases/download/v1.2.3/since-1.2.3.apk", "sha256": "<64 hex>", "notes": "…" }
```
`versionCode` = MAJOR·10000 + MINOR·100 + PATCH. Ist die Version neuer als die installierte, zeigt die App einen Hinweis mit Download-Link an. Die APK wird nicht still installiert.

## Versionsnummer
Es gibt genau eine Quelle: das Git-Tag `vX.Y.Z`. Die CI übergibt sie als `SINCE_VERSION` an Firmware-Build (`SINCE_FW_VERSION`), App (`package.json`/`versionName`) und Manifest. Lokale Builds ohne Tag heißen `X.Y.Z-dev+<commit>`.

## Firmware-Seite: Umsetzungshinweise
Wo der Vertrag auf dem EE04 nicht wörtlich umsetzbar ist:
- **USB erkennen:** Der Ladezustand des PMIC ist auf dem EE04 an keinem GPIO angeschlossen (`charging = -1`). Ein Update startet deshalb nur bei Akku ≥ 40 %. Ohne Akku (Spannung unter `kBatteryAbsentMv`) läuft das Gerät zwangsläufig über USB, das gilt als „USB angeschlossen“.
- **Boot-Partition:** `Update.end()` schaltet bei der Firmware die Boot-Partition sofort um. Muss danach noch LittleFS geschrieben werden, stellt die Firmware sofort wieder die laufende Partition ein und schaltet erst um, wenn LittleFS geprüft und geschrieben ist. Fällt der Strom dazwischen aus, startet die alte Firmware und lädt beim nächsten Mal beide Images erneut. Im Ergebnis gilt die Reihenfolge des Vertrags: Umgeschaltet bleibt nur, wenn alle Images geprüft und geschrieben sind.
- **LittleFS-Hash:** Der im NVS gemerkte Hash wird vor jedem Schreiben gelöscht, auch beim manuellen Upload von `littlefs.bin`. So lädt das nächste Update ein abgebrochenes oder ersetztes Image neu.
- **Setup-Ende:** Solange ein Update läuft, wartet der Setup-Modus mit „Fertig“ und den Timeouts, höchstens bis 45 min nach seinem Beginn.
- **`updateCheck`:** Ist die Version aktuell, endet der Lauf mit `idle` und `available = null`. Ist ein Update vorhanden, aber `too_old`, endet er mit `failed`/`too_old`, und `available` ist gesetzt.
