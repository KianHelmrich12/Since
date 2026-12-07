# Update-Test-Vektoren

**Nur für Tests.** Signiert mit dem Schlüssel aus `test_key.json`, der aus einem öffentlich
bekannten Seed abgeleitet ist. Echte Releases verwenden einen geheimen Schlüssel
(GitHub-Secret `UPDATE_SIGNING_KEY`), siehe `docs/update-protocol.md`.

| Datei | Erwartung |
|---|---|
| `manifest_valid.json` | gültig: Signatur, Produkt, Hashes passen zu `firmware.bin`/`littlefs.bin` |
| `manifest_bad_signature.json` | `bad_signature` (Version nachträglich geändert) |
| `manifest_tampered_hash.json` | `bad_signature` (Hash geändert, Signatur passt nicht) |
| `manifest_wrong_product.json` | `wrong_product` (korrekt signiert, falsches Produkt) |
| `manifest_unsigned.json` | `bad_signature` (Signatur fehlt) |
