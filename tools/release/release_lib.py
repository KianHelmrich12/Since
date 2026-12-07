# SPDX-License-Identifier: GPL-3.0-or-later
"""Gemeinsame Logik der Release-Werkzeuge (docs/update-protocol.md, docs/release.md).

Nur Standardbibliothek plus `cryptography` (Ed25519).
"""
import base64
import binascii
import hashlib
import json
import os
import re

PRODUCT = "since-ee04"
SCHEMA = 1
SIGNING_DOMAIN = "since-update-v1"
CHANNELS = ("stable", "beta")

# SemVer 2.0.0 (semver.org), ohne führende Nullen
SEMVER = re.compile(
    r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)"
    r"(?:-((?:0|[1-9]\d*|\d*[a-zA-Z-][0-9a-zA-Z-]*)(?:\.(?:0|[1-9]\d*|\d*[a-zA-Z-][0-9a-zA-Z-]*))*))?"
    r"(?:\+([0-9a-zA-Z-]+(?:\.[0-9a-zA-Z-]+)*))?$"
)
SHA256_HEX = re.compile(r"^[0-9a-f]{64}$")


class ReleaseError(Exception):
    """Fehler mit einem Code aus docs/update-protocol.md (bad_manifest, bad_signature, …)."""

    def __init__(self, code, message):
        super().__init__("%s: %s" % (code, message))
        self.code = code


# ---------------------------------------------------------------- Versionen

def parse_version(text):
    """'1.2.3-rc.1+b5' → (1, 2, 3, ['rc', '1']). Wirft ValueError bei Nicht-SemVer."""
    m = SEMVER.match(text or "")
    if not m:
        raise ValueError("keine SemVer-Version: %r" % text)
    pre = m.group(4).split(".") if m.group(4) else []
    return int(m.group(1)), int(m.group(2)), int(m.group(3)), pre


def is_release_version(text):
    """X.Y.Z oder X.Y.Z-pre, ohne Build-Metadaten – das, was ein Tag/Manifest tragen darf."""
    return bool(SEMVER.match(text or "")) and "+" not in text


def _pre_key(pre):
    # Ohne Pre-Release ist größer als mit (SemVer §11).
    if not pre:
        return (1,)
    parts = []
    for p in pre:
        parts.append((0, int(p), "") if p.isdigit() else (1, 0, p))
    return (0, parts)


def compare_versions(a, b):
    """-1, 0 oder 1 nach SemVer-Präzedenz (Build-Metadaten zählen nicht)."""
    pa, pb = parse_version(a), parse_version(b)
    ka = (pa[:3], _pre_key(pa[3]))
    kb = (pb[:3], _pre_key(pb[3]))
    return (ka > kb) - (ka < kb)


def version_code(text):
    """Android-versionCode = MAJOR·10000 + MINOR·100 + PATCH (MINOR/PATCH < 100)."""
    major, minor, patch, _ = parse_version(text)
    if minor > 99 or patch > 99:
        raise ValueError("MINOR und PATCH müssen < 100 sein (versionCode): %s" % text)
    code = major * 10000 + minor * 100 + patch
    if code < 1:
        raise ValueError("versionCode muss ≥ 1 sein: %s" % text)
    return code


# ---------------------------------------------------------------- Schlüssel

def _ed25519():
    from cryptography.hazmat.primitives.asymmetric import ed25519

    return ed25519


def _raw_public(public_key):
    from cryptography.hazmat.primitives import serialization

    return public_key.public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)


def seed_from_b64(text):
    """Base64 des 32-Byte-Seeds (Format des Secrets UPDATE_SIGNING_KEY)."""
    try:
        seed = base64.b64decode((text or "").strip(), validate=True)
    except (binascii.Error, ValueError):
        raise ValueError("Signierschlüssel ist kein gültiges Base64")
    if len(seed) != 32:
        raise ValueError("Signierschlüssel muss 32 Byte lang sein (ist %d)" % len(seed))
    return seed


def private_key(seed):
    return _ed25519().Ed25519PrivateKey.from_private_bytes(seed)


def public_key_hex(seed):
    return _raw_public(private_key(seed).public_key()).hex()


def load_public_key(hex_text):
    try:
        raw = bytes.fromhex((hex_text or "").strip())
    except ValueError:
        raise ValueError("öffentlicher Schlüssel ist kein Hex")
    if len(raw) != 32:
        raise ValueError("öffentlicher Schlüssel muss 32 Byte (64 Hex-Zeichen) lang sein")
    return _ed25519().Ed25519PublicKey.from_public_bytes(raw)


def load_seed(args_seed_hex=None, args_key_file=None, env="UPDATE_SIGNING_KEY"):
    """Seed aus --seed-hex, --key-file (Base64 oder JSON mit seed_hex) oder der Umgebung."""
    if args_seed_hex:
        seed = bytes.fromhex(args_seed_hex)
        if len(seed) != 32:
            raise ValueError("--seed-hex muss 32 Byte lang sein")
        return seed
    if args_key_file:
        with open(args_key_file, "r", encoding="utf-8") as f:
            text = f.read().strip()
        if text.startswith("{"):
            return load_seed(args_seed_hex=json.loads(text)["seed_hex"])
        return seed_from_b64(text)
    value = os.environ.get(env, "")
    if not value.strip():
        raise ValueError("kein Signierschlüssel: Umgebungsvariable %s ist leer" % env)
    return seed_from_b64(value)


# ---------------------------------------------------------------- Manifest

def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 16), b""):
            h.update(chunk)
    return h.hexdigest()


def signing_payload(manifest):
    """Signierter Text exakt nach docs/update-protocol.md, Abschnitt „Signatur“."""
    fw = manifest["firmware"]
    fs = manifest.get("littlefs")
    lines = [
        SIGNING_DOMAIN,
        manifest["product"],
        manifest["channel"],
        manifest["version"],
        fw["sha256"],
        str(int(fw["size"])),
        fs["sha256"] if fs else "",
        str(int(fs["size"])) if fs else "0",
        manifest.get("minVersion") or "",
    ]
    return "".join(line + "\n" for line in lines).encode("utf-8")


def sign_manifest(manifest, seed):
    """Gibt eine Kopie mit `signature` als letztem Feld zurück."""
    out = {k: v for k, v in manifest.items() if k != "signature"}
    sig = private_key(seed).sign(signing_payload(out))
    out["signature"] = base64.b64encode(sig).decode("ascii")
    return out


def file_entry(url, path):
    return {"url": url, "size": os.path.getsize(path), "sha256": sha256_file(path)}


def build_manifest(version, channel, released, firmware, littlefs=None, min_version=None, notes="",
                   product=PRODUCT):
    """Unsigniertes Manifest in der Feldreihenfolge des Vertrags."""
    m = {
        "schema": SCHEMA,
        "product": product,
        "channel": channel,
        "version": version,
        "released": released,
    }
    if min_version:
        m["minVersion"] = min_version
    m["notes"] = notes or ""
    m["firmware"] = firmware
    if littlefs:
        m["littlefs"] = littlefs
    return m


def dump_json(obj):
    """Ausgabeformat aller erzeugten JSON-Dateien: 2 Leerzeichen, UTF-8, abschließender Zeilenumbruch."""
    return json.dumps(obj, indent=2, ensure_ascii=False) + "\n"


def _check_file_entry(name, entry):
    if not isinstance(entry, dict):
        raise ReleaseError("bad_manifest", "%s fehlt oder ist kein Objekt" % name)
    if not isinstance(entry.get("url"), str) or not entry["url"]:
        raise ReleaseError("bad_manifest", "%s.url fehlt" % name)
    size = entry.get("size")
    if not isinstance(size, int) or isinstance(size, bool) or size <= 0:
        raise ReleaseError("bad_manifest", "%s.size muss eine positive Ganzzahl sein" % name)
    if not isinstance(entry.get("sha256"), str) or not SHA256_HEX.match(entry["sha256"]):
        raise ReleaseError("bad_manifest", "%s.sha256 muss 64 Hex-Zeichen (klein) sein" % name)


def verify_manifest(manifest, public_key, product=PRODUCT):
    """Prüft wie das Gerät: Aufbau → Signatur → Produkt. Wirft ReleaseError mit Fehlercode."""
    if not isinstance(manifest, dict):
        raise ReleaseError("bad_manifest", "kein JSON-Objekt")
    if manifest.get("schema") != SCHEMA:
        raise ReleaseError("bad_manifest", "schema muss %d sein" % SCHEMA)
    for key in ("product", "channel", "version"):
        if not isinstance(manifest.get(key), str) or not manifest[key]:
            raise ReleaseError("bad_manifest", "%s fehlt" % key)
    if not is_release_version(manifest["version"]):
        raise ReleaseError("bad_manifest", "version ist keine SemVer-Version: %r" % manifest["version"])
    if "minVersion" in manifest and not is_release_version(manifest["minVersion"]):
        raise ReleaseError("bad_manifest", "minVersion ist keine SemVer-Version")
    if "notes" in manifest and not isinstance(manifest["notes"], str):
        raise ReleaseError("bad_manifest", "notes muss Text sein")
    _check_file_entry("firmware", manifest.get("firmware"))
    if "littlefs" in manifest:
        _check_file_entry("littlefs", manifest["littlefs"])

    sig_text = manifest.get("signature")
    if not isinstance(sig_text, str) or not sig_text:
        raise ReleaseError("bad_signature", "Signatur fehlt")
    try:
        sig = base64.b64decode(sig_text, validate=True)
    except (binascii.Error, ValueError):
        raise ReleaseError("bad_signature", "Signatur ist kein Base64")
    if len(sig) != 64:
        raise ReleaseError("bad_signature", "Signatur muss 64 Byte lang sein")
    from cryptography.exceptions import InvalidSignature

    try:
        public_key.verify(sig, signing_payload(manifest))
    except InvalidSignature:
        raise ReleaseError("bad_signature", "Signatur passt nicht zum Inhalt oder Schlüssel")

    if manifest["product"] != product:
        raise ReleaseError("wrong_product", "Produkt %r statt %r" % (manifest["product"], product))


def verify_file(name, entry, path):
    size = os.path.getsize(path)
    if size != entry["size"]:
        raise ReleaseError("size_mismatch", "%s: %d Byte statt %d" % (name, size, entry["size"]))
    digest = sha256_file(path)
    if digest != entry["sha256"]:
        raise ReleaseError("hash_mismatch", "%s: SHA-256 %s statt %s" % (name, digest, entry["sha256"]))
