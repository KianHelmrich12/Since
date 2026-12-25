# Sicherheitsrichtlinie

*English summary: please report vulnerabilities privately via GitHub Security Advisories
("Report a vulnerability" on the Security tab), never as a public issue. Only the latest
release is supported. Reports in English or German are welcome.*

## Unterstützte Versionen
| Version | Sicherheitskorrekturen |
|---|---|
| neuestes Release (`vX.Y.Z` auf GitHub Releases) | ja |
| ältere Releases | nein, bitte aktualisieren (OTA, Web-Flasher oder USB) |
| Entwicklungsstände (`X.Y.Z-dev+<commit>`) | nein |

Korrekturen erscheinen als neues Release. Geräte mit WLAN und `autoUpdate` holen es beim
wöchentlichen Sync selbst; alle anderen über Portal, App-Hinweis, Web-Flasher oder USB.

## Eine Schwachstelle melden
Bitte **nicht** als öffentliches Issue, Pull Request oder Diskussion.

1. Im Repository unter **Security → Report a vulnerability** einen privaten Bericht anlegen
   (GitHub Private Vulnerability Reporting).
2. Hilfreich sind: betroffene Version (`fw` aus dem Portal-Status), Bereich (Firmware, Portal,
   BLE, App, Update-Pipeline), Schritte zum Nachstellen, erwartete und tatsächliche Wirkung.
3. Bitte keine echten WLAN-Passwörter oder Schlüssel mitschicken.

Ablauf:
- Eingangsbestätigung innerhalb von 7 Tagen.
- Einschätzung und Plan innerhalb von 30 Tagen. since ist ein Freizeitprojekt; wir melden uns,
  wenn es länger dauert.
- Veröffentlichung koordiniert: erst das korrigierte Release, dann das Advisory, auf Wunsch mit
  Nennung der meldenden Person.

## Umfang
Im Umfang:
- **Firmware-Updates:** Prüfung von Manifest-Signatur (Ed25519), Produkt, Version, Größe und
  SHA-256, Rollback. Vertrag: [docs/update-protocol.md](docs/update-protocol.md).
- **Release-Pipeline:** alles, was dazu führen könnte, dass ein fremdes oder verändertes
  Manifest gültig signiert wird.
- **Webportal (Hotspot):** WPA2-Hotspot mit zufälligem Passwort vom Display (`portalSecure`),
  Firmware-Update und Werksreset nur mit dem sechsstelligen Code vom Display (`X-Setup-Code`,
  nach 10 falschen Codes gesperrt bis zum nächsten Setup-Modus),
  Eingabevalidierung der API.
- **Bluetooth LE:** Kopplung per LE Secure Connections mit Passkey vom Display; Zugriff nur
  verschlüsselt und authentifiziert; nach 5 fehlgeschlagenen Kopplungen ist BLE bis zum
  nächsten Setup-Modus aus; Werksreset und Update gehen nicht über BLE.
  Vertrag: [docs/ble-protocol.md](docs/ble-protocol.md).
- **Android-App:** Umgang mit Gerätedaten und dem Update-Hinweis (`app/latest.json`).
- **Repository:** versehentlich eingecheckte Secrets.

Bewusst außerhalb des Bedrohungsmodells:
- **Physischer Zugriff.** Wer das Gerät in der Hand hat, kann Taste 1 drücken, per USB neu
  flashen und den Flash auslesen (Secure Boot und Flash-Verschlüsselung des ESP32-S3 sind nicht
  aktiviert). Die Anwesenheit am Display ist der Vertrauensanker von Portal und BLE.
- Funk außerhalb des Setup-Modus: Im Normalbetrieb sind WLAN-Hotspot und BLE aus. Der
  Setup-Modus endet nach 10 min ohne Aktivität, spätestens nach 30 min (während eines
  Updates nach 45 min).
- Die Test-Schlüssel und -Vektoren in `shared/fixtures/update/` sind absichtlich öffentlich und
  gelten nie für echte Releases.

## Keine Secrets im Repository
- WLAN-Zugangsdaten liegen nur im NVS des Geräts. Die API gibt das Passwort nie zurück
  (`wifi.passwordSet`).
- Der private Update-Schlüssel liegt nur als GitHub-Secret vor, nie im Repo, in Logs oder
  Artefakten.
- `.gitignore` schließt `secrets.h`, `.env` und `*.local` aus. Fixtures enthalten nur Beispieldaten.

## Update-Signaturschlüssel
Die Firmware installiert nur Manifeste, die mit dem Release-Schlüssel signiert sind
(Ed25519, Details in [docs/update-protocol.md](docs/update-protocol.md)).

| Teil | Wo |
|---|---|
| Öffentlicher Schlüssel (32 Byte) | `firmware/include/update_key.h`, in jede Firmware einkompiliert |
| Privater Schlüssel (Base64 des 32-Byte-Seeds) | nur GitHub-Secret `UPDATE_SIGNING_KEY`, nur im Release-Workflow genutzt |
| Test-Schlüssel | `shared/fixtures/update/test_key.json`, öffentlich, nur für Tests |

Umgang:
- Erzeugt wird der Schlüssel offline auf einem vertrauenswürdigen Rechner. Die Schritte stehen
  in der Release-Anleitung (`docs/release.md`).
- Das Secret sollte an eine geschützte GitHub-Umgebung (Environment) mit Freigabe gebunden sein,
  damit nur Tag-Releases signieren können.
- Eine verschlüsselte Offline-Sicherung des Seeds beim Maintainer. Ohne den Schlüssel sind keine
  OTA-Updates mehr möglich; Geräte lassen sich dann nur noch per USB oder Web-Flasher
  aktualisieren.

Rotation (planmäßig oder nach Verdacht auf Kompromittierung):
1. Neues Schlüsselpaar offline erzeugen.
2. Firmware-Release bauen, das den **neuen** öffentlichen Schlüssel in `update_key.h` enthält,
   und dessen Manifest noch mit dem **alten** Schlüssel signieren. Nur so nehmen Geräte im Feld
   das Release per OTA an.
3. Danach `UPDATE_SIGNING_KEY` auf den neuen Seed umstellen; alle weiteren Releases sind mit
   dem neuen Schlüssel signiert. Den alten Seed vernichten.
4. Geräte, die das Übergangs-Release verpasst haben, vertrauen weiter nur dem alten Schlüssel
   und brauchen ein Update per USB oder Web-Flasher. Das Advisory und die Release-Notes sagen das.

Bei einer Kompromittierung zusätzlich: Advisory veröffentlichen und das Übergangs-Release so
schnell wie möglich ausliefern. Bis dahin kann, wer den alten Schlüssel hat, gültige Manifeste
signieren. Geräte holen das Manifest allerdings nur von der einkompilierten Update-URL
(`SINCE_UPDATE_BASE_URL`, GitHub Pages); ein Angreifer bräuchte zusätzlich Kontrolle über diese
Adresse oder die Verbindung.
