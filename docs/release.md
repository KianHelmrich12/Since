# Releases

Wie aus einem Git-Tag ein fertiger Release wird: Firmware, Web-Oberfläche, Android-App,
signiertes Update-Manifest, Web-Flasher. Der Vertrag für Manifest und Signatur steht in
[update-protocol.md](update-protocol.md); dieses Dokument beschreibt Einrichtung und Bedienung.

Schritte, die nur der Repo-Owner auf GitHub erledigen kann, sind mit **MANUELL** markiert.

## Überblick
```
git tag v1.2.3 && git push origin v1.2.3
  └─ .github/workflows/release.yml
       prepare   Tag prüfen (SemVer), CHANGELOG-Abschnitt, Signierschlüssel ↔ öffentlicher Schlüssel
       firmware  pio test -e native · Firmware + LittleFS mit SINCE_VERSION · Emulator-Test
       app       ng test · ng build · APK (Release-Keystore oder Debug-Schlüssel)
       publish   SHA256SUMS · Manifest signieren und prüfen · app/latest.json · GitHub Release
       pages     GitHub Pages: Web-Flasher, update/stable.json + Binaries, app/latest.json
```
Die Versionsnummer hat genau eine Quelle: das Tag `vX.Y.Z`. Die Pipeline gibt sie als
`SINCE_VERSION` an Firmware, App und Manifest weiter.

## Einmalige Einrichtung

### 1. Signierschlüssel für Updates – MANUELL
Das Gerät installiert nur Manifeste, die mit diesem Schlüssel signiert sind.
```sh
pip install cryptography
python3 tools/release/keygen.py
```
Die Ausgabe enthält zwei Werte. Unter *Settings → Secrets and variables → Actions* eintragen:

| Wo | Name | Wert |
|---|---|---|
| Secrets | `UPDATE_SIGNING_KEY` | geheimer Seed (Base64) |
| Variables | `SINCE_UPDATE_PUBKEY_HEX` | öffentlicher Schlüssel (64 Hex-Zeichen) |

- Den geheimen Seed zusätzlich offline sichern (Passwortmanager). Er gehört **nie** ins Repo,
  in ein Issue oder in einen Chat. `keygen.py` speichert nichts.
- Der öffentliche Schlüssel darf auch als Secret gleichen Namens angelegt werden; eine Variable
  ist übersichtlicher, weil sie in den Logs lesbar bleibt.
- Die Pipeline prüft bei jedem Release, dass beide zusammenpassen, und bricht sonst ab.
- Mit dem öffentlichen Schlüssel wird die Firmware gebaut
  (`PLATFORMIO_BUILD_FLAGS=-DSINCE_UPDATE_PUBKEY_HEX="…"`, siehe `firmware/include/update_key.h`).

Optionale Variablen:

| Variable | Wirkung |
|---|---|
| `SINCE_UPDATE_MIN_VERSION` | `minVersion` im Manifest; ältere Geräte bekommen kein OTA (`too_old`) |
| `SINCE_PAGES_URL` | Basis-URL der Pages-Seite, falls eine eigene Domain genutzt wird (Standard: `https://<owner>.github.io/<repo>`) |

### 2. GitHub Pages – MANUELL
1. *Settings → Pages → Build and deployment → Source:* **GitHub Actions**.
2. *Settings → Environments → github-pages → Deployment branches and tags:* eine Regel
   **Tag** `v*` hinzufügen. Ohne diese Regel lehnt GitHub das Deployment vom Tag ab
   („Tag … is not allowed to deploy to github-pages due to environment protection rules“).

### 3. Android-Release-Keystore (optional) – MANUELL
Ohne Keystore wird das APK mit einem Debug-Schlüssel signiert, der bei jedem Lauf neu entsteht.
Die Release-Notes enthalten dann einen Hinweis, und eine installierte App lässt sich nicht
einfach überinstallieren. Für echte Releases deshalb einmalig einen Keystore anlegen:
```sh
keytool -genkeypair -v -keystore since-release.jks -alias since \
        -keyalg RSA -keysize 4096 -validity 10000
python3 -c "import base64,sys; print(base64.b64encode(open(sys.argv[1],'rb').read()).decode())" since-release.jks
```
Secrets unter *Settings → Secrets and variables → Actions → Secrets*:

| Secret | Inhalt |
|---|---|
| `ANDROID_KEYSTORE_BASE64` | Base64 der `.jks`-Datei (Ausgabe oben) |
| `ANDROID_KEYSTORE_PASSWORD` | Keystore-Passwort |
| `ANDROID_KEY_ALIAS` | `since` (oder der gewählte Alias) |
| `ANDROID_KEY_PASSWORD` | Schlüssel-Passwort |

Die `.jks`-Datei außerhalb des Repos aufbewahren und sichern. **Geht sie verloren, können
Nutzer die App nicht mehr aktualisieren, nur neu installieren.**

Lokal signierte Release-Builds lesen dieselben Werte aus `app/android/local.properties`
(nicht im Repo): `since.keystore.file`, `since.keystore.password`, `since.key.alias`,
`since.key.password`.

## Release erstellen
1. `CHANGELOG.md`: den Inhalt von `## [Unreleased]` unter eine neue Überschrift
   `## [1.2.3] – JJJJ-MM-TT` verschieben. Ohne diesen Abschnitt bricht die Pipeline ab.
   Die Stichpunkte der obersten Ebene ergeben den Kurztext für Manifest und App
   (höchstens 280 Zeichen), der ganze Abschnitt den Text des GitHub Release.
2. Optional `app/package.json` → `"version": "1.2.3"` (die Pipeline setzt sie ohnehin;
   lokal ist das die Fallback-Version der App).
3. Committen und auf den Default-Branch bringen.
4. Taggen und pushen – **MANUELL**:
   ```sh
   git tag -a v1.2.3 -m "since 1.2.3"
   git push origin v1.2.3
   ```
5. Unter *Actions → Release* den Lauf verfolgen. Danach prüfen, siehe
   [Release lokal prüfen](#release-lokal-prüfen).

**Pre-Releases** (`v1.3.0-rc.1`) werden gebaut und als GitHub-Pre-Release veröffentlicht,
aber **nicht** nach GitHub Pages deployt: Geräte und App sehen sie nicht.

**Regeln für Versionen:** SemVer `X.Y.Z` oder `X.Y.Z-pre`, keine Build-Metadaten (`+…`),
MINOR und PATCH kleiner als 100 (wegen `versionCode = MAJOR·10000 + MINOR·100 + PATCH`).

## Was die Pipeline veröffentlicht
**GitHub Release `v1.2.3`:** `firmware.bin`, `firmware.factory.bin`, `littlefs.bin`,
`since-1.2.3.apk`, `manifest.json` (signiert), `SHA256SUMS`.

**GitHub Pages** (die ganze Seite wird bei jedem Release ersetzt):
```
/index.html                         Web-Flasher (docs/flasher/)
/manifest.json                      esp-web-tools-Manifest
/flasher/firmware.factory-1.2.3.bin Bootloader + Partitionstabelle + App (Offset 0)
/update/stable.json                 signiertes Update-Manifest
/update/firmware-1.2.3.bin          OTA-Firmware
/update/littlefs-1.2.3.bin          Web-Oberfläche (OTA und Web-Flasher)
/app/latest.json                    Update-Hinweis der App
```
Den LittleFS-Offset für den Web-Flasher liest `tools/release/make_flasher.py` aus der
gebauten Partitionstabelle.

## Probelauf
Auf jedem Pull-Request, der Firmware, App, Release-Werkzeuge oder diesen Workflow ändert,
und manuell über *Actions → Release → Run workflow* läuft die ganze Pipeline als Probelauf:
- Version `<app/package.json>-dryrun.<Laufnummer>` (manuell auch frei wählbar),
- signiert mit dem **öffentlichen Test-Schlüssel** aus `shared/fixtures/update/test_key.json`,
- benutzt keine Secrets, veröffentlicht nichts,
- legt alles als Workflow-Artefakt `release-dry-run` ab (`dist/`, `site/`, `notes/`).

## Versionsnummern lokal
| Teil | Quelle |
|---|---|
| Firmware | `firmware/tools/version.py`: `SINCE_VERSION`, sonst `git describe` → `1.2.3` auf dem Tag, `1.2.3-dev+<sha>` danach, `0.0.0-dev+<sha>` ohne Tag; `.dirty` bei ungespeicherten Änderungen |
| App | `SINCE_VERSION`, sonst `app/package.json` |
| Native Tests, Emulator | Fallback `0.0.0-dev` aus `firmware/include/version.h` |

```sh
cd firmware
python3 tools/version.py                      # zeigt die Version, die gebaut würde
SINCE_VERSION=1.2.3 pio run -e ee04           # Build mit fester Version
```

## Release lokal prüfen
```sh
pip install cryptography
# Manifest von GitHub Pages laden, Signatur prüfen, Binaries laden und Hash/Größe prüfen
python3 tools/release/verify_manifest.py \
    https://kianhelmrich12.github.io/Since/update/stable.json \
    --pubkey-hex <SINCE_UPDATE_PUBKEY_HEX> --download --expect-version 1.2.3
# Release-Assets prüfen (im Download-Ordner)
sha256sum -c SHA256SUMS
python3 tools/release/verify_manifest.py manifest.json --pubkey-hex <…> \
    --firmware firmware.bin --littlefs littlefs.bin
```
`verify_manifest.py` prüft wie das Gerät (Aufbau → Signatur → Produkt → Größe → SHA-256) und
meldet bei Fehlern dieselben Codes (`bad_signature`, `wrong_product`, `hash_mismatch`, …).

Die Werkzeuge testen: `python3 -m unittest discover -s tools/release`.

## Schlüssel wechseln
Nur nötig, wenn der geheime Seed verloren oder kompromittiert ist.

**Wichtig:** Geräte kennen nur den öffentlichen Schlüssel, mit dem ihre Firmware gebaut wurde.
Nach einem Wechsel lehnen sie jedes neue Manifest ab (`bad_signature`) und müssen **einmal per
USB oder Web-Flasher** aktualisiert werden. Danach gehen OTA-Updates wieder.

1. **MANUELL:** `python3 tools/release/keygen.py`, Secret `UPDATE_SIGNING_KEY` und Variable
   `SINCE_UPDATE_PUBKEY_HEX` ersetzen.
2. Release mit neuer Version erstellen und in `CHANGELOG.md` deutlich vermerken, dass ein
   manuelles Update per Web-Flasher nötig ist.
3. Bei einem kompromittierten Schlüssel zusätzlich: Release-Notes und README warnen, Geräte
   nicht mehr automatisch aktualisieren lassen, bis sie neu geflasht sind.

## Fehlerbehebung
| Meldung | Ursache und Abhilfe |
|---|---|
| `Secret UPDATE_SIGNING_KEY fehlt` | Einrichtung Schritt 1. Secrets stehen in Forks und auf Pull-Requests aus Forks nicht zur Verfügung. |
| `UPDATE_SIGNING_KEY passt nicht zu SINCE_UPDATE_PUBKEY_HEX` | Secret und Variable stammen aus verschiedenen `keygen.py`-Läufen. Beide neu setzen (siehe „Schlüssel wechseln“). |
| `… ist keine Release-Version` | Tag ist kein SemVer (`v1.2`, `v1.2.3+build`, `v1.100.0`). Tag löschen (`git push --delete origin vX`) und korrekt neu setzen. |
| `kein Abschnitt "## [1.2.3]"` | CHANGELOG-Abschnitt fehlt oder ist anders geschrieben. Nachtragen, Tag auf den neuen Commit verschieben. |
| `Tag … is not allowed to deploy to github-pages` | Einrichtung Schritt 2.2 (Tag-Regel `v*`). Danach den fehlgeschlagenen Job neu starten. |
| `Version … steht nicht in firmware.bin` | `firmware/tools/version.py` ist nicht in `extra_scripts` von `[env:ee04]` eingetragen. |
| `firmware.bin enthält den TEST-Schlüssel` | Der Release-Build hat den öffentlichen Test-Schlüssel übernommen; `PLATFORMIO_BUILD_FLAGS` und `update_key.h` prüfen. |
| APK mit Debug-Schlüssel | Einrichtung Schritt 3; alle vier Android-Secrets müssen gesetzt sein. |
| Release existiert schon | Ein erneuter Lauf für dasselbe Tag aktualisiert die Assets des Release. |
| Gerät meldet `bad_signature` | Firmware mit anderem öffentlichem Schlüssel gebaut (z. B. lokaler Build ohne `SINCE_UPDATE_PUBKEY_HEX`). Per Web-Flasher die Release-Firmware installieren. |
