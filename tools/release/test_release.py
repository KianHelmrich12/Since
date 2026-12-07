# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests der Release-Werkzeuge: python3 -m unittest discover -s tools/release"""
import base64
import contextlib
import io
import json
import os
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
FIX = os.path.join(ROOT, "shared", "fixtures", "update")
sys.path.insert(0, HERE)

import changelog_notes  # noqa: E402
import keygen  # noqa: E402
import make_app_latest  # noqa: E402
import make_flasher  # noqa: E402
import make_manifest  # noqa: E402
import release_lib as rl  # noqa: E402
import verify_manifest  # noqa: E402
import version_info  # noqa: E402

with open(os.path.join(FIX, "test_key.json"), encoding="utf-8") as _f:
    TEST_KEY = json.load(_f)
SEED = bytes.fromhex(TEST_KEY["seed_hex"])
PUB = TEST_KEY["public_key_hex"]


def fixture_bytes(name):
    with open(os.path.join(FIX, name), "rb") as f:
        return f.read()


def run_quiet(fn, argv):
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = fn(argv)
    return code, out.getvalue(), err.getvalue()


class KeyTest(unittest.TestCase):
    def test_test_seed_matches_public_key(self):
        self.assertEqual(rl.public_key_hex(SEED), PUB)
        self.assertEqual(base64.b64encode(bytes.fromhex(PUB)).decode(), TEST_KEY["public_key_b64"])

    def test_seed_from_b64(self):
        self.assertEqual(rl.seed_from_b64(base64.b64encode(SEED).decode() + "\n"), SEED)
        with self.assertRaises(ValueError):
            rl.seed_from_b64(base64.b64encode(b"x" * 31).decode())
        with self.assertRaises(ValueError):
            rl.seed_from_b64("kein base64!")

    def test_keygen_public_from_env(self):
        old = os.environ.get("UPDATE_SIGNING_KEY")
        os.environ["UPDATE_SIGNING_KEY"] = base64.b64encode(SEED).decode()
        try:
            code, out, _ = run_quiet(keygen.main, ["--public"])
        finally:
            if old is None:
                del os.environ["UPDATE_SIGNING_KEY"]
            else:
                os.environ["UPDATE_SIGNING_KEY"] = old
        self.assertEqual(code, 0)
        self.assertEqual(out.strip(), PUB)

    def test_keygen_new_key_is_consistent(self):
        code, out, _ = run_quiet(keygen.main, [])
        self.assertEqual(code, 0)
        lines = [line.strip() for line in out.splitlines() if line.startswith("  ")]
        secret, public = lines
        self.assertEqual(rl.public_key_hex(rl.seed_from_b64(secret)), public)
        self.assertNotEqual(public, PUB)


class ManifestTest(unittest.TestCase):
    def test_signing_payload_layout(self):
        m = json.loads(fixture_bytes("manifest_valid.json"))
        self.assertEqual(
            rl.signing_payload(m).decode(),
            "since-update-v1\nsince-ee04\nstable\n1.2.3\n%s\n2800\n%s\n1400\n0.9.0\n"
            % (m["firmware"]["sha256"], m["littlefs"]["sha256"]))
        del m["littlefs"], m["minVersion"]
        self.assertTrue(rl.signing_payload(m).decode().endswith("\n2800\n\n0\n\n"))

    def test_reproduces_valid_fixture_byte_for_byte(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = os.path.join(tmp, "stable.json")
            run_quiet(make_manifest.main, [
                "--version", "1.2.3", "--channel", "stable", "--min-version", "0.9.0",
                "--notes", "Testversion: Fehlerbehebungen", "--released", "2026-12-07T10:00:00Z",
                "--base-url", "https://example.invalid/update/",
                "--firmware", os.path.join(FIX, "firmware.bin"),
                "--littlefs", os.path.join(FIX, "littlefs.bin"),
                "--key-file", os.path.join(FIX, "test_key.json"), "--pubkey-hex", PUB,
                "--out", out])
            with open(out, "rb") as f:
                self.assertEqual(f.read(), fixture_bytes("manifest_valid.json"))

    def test_reproduces_wrong_product_signature(self):
        signed = rl.sign_manifest(json.loads(fixture_bytes("manifest_wrong_product.json")), SEED)
        self.assertEqual(rl.dump_json(signed).encode(), fixture_bytes("manifest_wrong_product.json"))

    def test_rejects_mismatched_pubkey(self):
        with self.assertRaises(SystemExit):
            with contextlib.redirect_stderr(io.StringIO()):
                make_manifest.main([
                    "--version", "1.2.3", "--base-url", "https://x.invalid/update",
                    "--firmware", os.path.join(FIX, "firmware.bin"), "--seed-hex", TEST_KEY["seed_hex"],
                    "--pubkey-hex", "00" * 32])

    def test_rejects_bad_version_and_min_version(self):
        for extra in (["--version", "1.2"], ["--version", "1.2.3+build"],
                      ["--version", "1.2.3", "--min-version", "2.0.0"]):
            with self.assertRaises(SystemExit):
                with contextlib.redirect_stderr(io.StringIO()):
                    make_manifest.main(extra + [
                        "--base-url", "https://x.invalid/update",
                        "--firmware", os.path.join(FIX, "firmware.bin"), "--seed-hex", TEST_KEY["seed_hex"]])

    def test_without_littlefs_and_min_version(self):
        m = rl.build_manifest("1.0.0", "stable", "2026-01-01T00:00:00Z",
                              rl.file_entry("https://x.invalid/firmware-1.0.0.bin",
                                            os.path.join(FIX, "firmware.bin")))
        signed = rl.sign_manifest(m, SEED)
        self.assertNotIn("littlefs", signed)
        self.assertNotIn("minVersion", signed)
        self.assertEqual(list(signed)[-1], "signature")
        rl.verify_manifest(signed, rl.load_public_key(PUB))


class VerifyTest(unittest.TestCase):
    EXPECT = {
        "manifest_valid.json": None,
        "manifest_bad_signature.json": "bad_signature",
        "manifest_tampered_hash.json": "bad_signature",
        "manifest_wrong_product.json": "wrong_product",
        "manifest_unsigned.json": "bad_signature",
    }

    def files(self):
        return {"firmware": os.path.join(FIX, "firmware.bin"), "littlefs": os.path.join(FIX, "littlefs.bin")}

    def test_fixtures(self):
        names = sorted(n for n in os.listdir(FIX) if n.startswith("manifest_"))
        self.assertEqual(names, sorted(self.EXPECT), "neue Fixture ohne Erwartung im Test")
        for name, code in self.EXPECT.items():
            with self.subTest(name=name):
                raw = fixture_bytes(name)
                if code is None:
                    verify_manifest.check(raw, PUB, files=self.files(), expect_version="1.2.3")
                else:
                    with self.assertRaises(rl.ReleaseError) as cm:
                        verify_manifest.check(raw, PUB, files=self.files())
                    self.assertEqual(cm.exception.code, code)

    def test_cli(self):
        code, out, _ = run_quiet(verify_manifest.main, [
            os.path.join(FIX, "manifest_valid.json"), "--pubkey-hex", PUB, "--dir", FIX])
        self.assertEqual(code, 1)  # --dir sucht firmware-1.2.3.bin, das gibt es dort nicht
        code, out, _ = run_quiet(verify_manifest.main, [
            os.path.join(FIX, "manifest_valid.json"), "--pubkey-hex", PUB,
            "--firmware", self.files()["firmware"], "--littlefs", self.files()["littlefs"]])
        self.assertEqual(code, 0, out)
        self.assertIn("OK since-ee04 stable 1.2.3", out)
        for name, expected in self.EXPECT.items():
            if expected:
                code, _, err = run_quiet(verify_manifest.main, [os.path.join(FIX, name), "--pubkey-hex", PUB])
                self.assertEqual(code, 1, name)
                self.assertIn(expected, err)

    def test_cli_dir_lookup(self):
        with tempfile.TemporaryDirectory() as tmp:
            shutil.copy(os.path.join(FIX, "firmware.bin"), os.path.join(tmp, "firmware-1.2.3.bin"))
            shutil.copy(os.path.join(FIX, "littlefs.bin"), os.path.join(tmp, "littlefs-1.2.3.bin"))
            code, out, err = run_quiet(verify_manifest.main, [
                os.path.join(FIX, "manifest_valid.json"), "--pubkey-hex", PUB, "--dir", tmp])
            self.assertEqual(code, 0, err)

    def test_wrong_key_rejected(self):
        other = rl.public_key_hex(b"\x01" * 32)
        with self.assertRaises(rl.ReleaseError) as cm:
            verify_manifest.check(fixture_bytes("manifest_valid.json"), other)
        self.assertEqual(cm.exception.code, "bad_signature")

    def test_file_mismatches(self):
        with tempfile.TemporaryDirectory() as tmp:
            short = os.path.join(tmp, "short.bin")
            with open(short, "wb") as f:
                f.write(fixture_bytes("firmware.bin")[:-1])
            same_size = os.path.join(tmp, "same.bin")
            with open(same_size, "wb") as f:
                f.write(b"x" * 2800)
            for path, code in ((short, "size_mismatch"), (same_size, "hash_mismatch")):
                with self.assertRaises(rl.ReleaseError) as cm:
                    verify_manifest.check(fixture_bytes("manifest_valid.json"), PUB, files={"firmware": path})
                self.assertEqual(cm.exception.code, code)

    def test_bad_manifest(self):
        valid = json.loads(fixture_bytes("manifest_valid.json"))
        broken = [b"{nope", b"[]"]
        for key, value in (("schema", 2), ("version", "1.2"), ("firmware", None),
                           ("minVersion", "x"), ("notes", 5)):
            m = dict(valid)
            m[key] = value
            broken.append(json.dumps(m).encode())
        m = json.loads(json.dumps(valid))
        m["firmware"]["sha256"] = m["firmware"]["sha256"].upper()
        broken.append(json.dumps(m).encode())
        m = json.loads(json.dumps(valid))
        m["firmware"]["size"] = "2800"
        broken.append(json.dumps(m).encode())
        for raw in broken:
            with self.subTest(raw=raw[:60]):
                with self.assertRaises(rl.ReleaseError) as cm:
                    verify_manifest.check(raw, PUB)
                self.assertEqual(cm.exception.code, "bad_manifest")


class VersionTest(unittest.TestCase):
    def test_compare(self):
        ordered = ["0.9.0", "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta",
                   "1.0.0-beta.2", "1.0.0-beta.11", "1.0.0-rc.1", "1.0.0", "1.0.1", "1.10.0", "2.0.0"]
        for a, b in zip(ordered, ordered[1:]):
            self.assertEqual(rl.compare_versions(a, b), -1, (a, b))
            self.assertEqual(rl.compare_versions(b, a), 1, (a, b))
        self.assertEqual(rl.compare_versions("1.2.3+a", "1.2.3+b"), 0)

    def test_version_code(self):
        self.assertEqual(rl.version_code("1.2.3"), 10203)
        self.assertEqual(rl.version_code("0.9.0"), 900)
        self.assertEqual(rl.version_code("12.99.99-rc.1"), 129999)
        for bad in ("1.100.0", "1.0.100", "0.0.0"):
            with self.assertRaises(ValueError):
                rl.version_code(bad)

    def test_version_info(self):
        self.assertEqual(version_info.info("v1.2.3"),
                         {"version": "1.2.3", "version_code": "10203", "prerelease": "false"})
        self.assertEqual(version_info.info("v1.3.0-rc.1")["prerelease"], "true")
        for bad in ("v1.2", "1.2.3+sha", "v01.2.3", "vx", "v1.2.3-"):
            with self.assertRaises(ValueError, msg=bad):
                version_info.info(bad)

    def test_firmware_version_script_agrees(self):
        # firmware/tools/version.py hat eine eigene Kopie des SemVer-Musters (PlatformIO-Skript).
        sys.path.insert(0, os.path.join(ROOT, "firmware", "tools"))
        try:
            import version as fw_version
        finally:
            sys.path.pop(0)
        self.assertEqual(fw_version.SEMVER.pattern, rl.SEMVER.pattern)
        old = os.environ.get("SINCE_VERSION")
        try:
            os.environ["SINCE_VERSION"] = "v1.2.3"
            self.assertEqual(fw_version.resolve(ROOT), "1.2.3")
            os.environ["SINCE_VERSION"] = "1.2"
            with self.assertRaises(SystemExit):
                fw_version.resolve(ROOT)
            del os.environ["SINCE_VERSION"]
            self.assertTrue(rl.SEMVER.match(fw_version.resolve(ROOT)))
        finally:
            if old is None:
                os.environ.pop("SINCE_VERSION", None)
            else:
                os.environ["SINCE_VERSION"] = old


CHANGELOG = """# Changelog

## [Unreleased]
### Added
- Neues Zeug

## [1.2.3] – 2026-12-07
Kurzer Einleitungssatz.

### Added
- Automatische Updates über **WLAN**, siehe [Doku](docs/update-protocol.md).
  Zweite Zeile des Punkts.
  - Unterpunkt, der im Kurztext fehlt
- `autoUpdate` in der Config.

### Fixed
- Absturz beim Start.

## [1.2.2] – 2026-11-30
- Alt.

[1.2.3]: https://example.invalid/compare
"""


class ChangelogTest(unittest.TestCase):
    def test_extract(self):
        section = changelog_notes.extract(CHANGELOG, "1.2.3")
        self.assertTrue(section.startswith("Kurzer Einleitungssatz."))
        self.assertTrue(section.endswith("- Absturz beim Start."))
        self.assertNotIn("1.2.2", section)
        self.assertEqual(changelog_notes.extract(CHANGELOG, "v1.2.2".lstrip("v")), "- Alt.")
        self.assertIsNone(changelog_notes.extract(CHANGELOG, "9.9.9"))
        self.assertEqual(changelog_notes.extract(CHANGELOG, "Unreleased"), "### Added\n- Neues Zeug")

    def test_short(self):
        section = changelog_notes.extract(CHANGELOG, "1.2.3")
        self.assertEqual(changelog_notes.short(section),
                         "Automatische Updates über WLAN, siehe Doku. Zweite Zeile des Punkts; "
                         "autoUpdate in der Config; Absturz beim Start")
        s = changelog_notes.short(section, 30)
        self.assertLessEqual(len(s), 30)
        self.assertTrue(s.endswith("…"))
        self.assertEqual(changelog_notes.short("Nur ein Satz."), "Nur ein Satz.")

    def test_real_changelog_has_released_section(self):
        with open(os.path.join(ROOT, "CHANGELOG.md"), encoding="utf-8") as f:
            text = f.read()
        self.assertTrue(changelog_notes.extract(text, "0.9.0"))

    def test_cli_missing_section(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "CHANGELOG.md")
            with open(path, "w", encoding="utf-8") as f:
                f.write(CHANGELOG)
            code, _, err = run_quiet(changelog_notes.main, ["9.9.9", "--changelog", path])
            self.assertEqual(code, 1)
            code, out, _ = run_quiet(changelog_notes.main,
                                     ["9.9.9", "--changelog", path, "--fallback-unreleased", "--format", "short"])
            self.assertEqual((code, out), (0, "Neues Zeug\n"))


class AppLatestTest(unittest.TestCase):
    def test_build(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = os.path.join(tmp, "app", "latest.json")
            code, _, err = run_quiet(make_app_latest.main, [
                "--version", "1.2.3", "--apk", os.path.join(FIX, "firmware.bin"),
                "--repo", "KianHelmrich12/Since", "--notes", "Neu: Updates", "--out", out])
            self.assertEqual(code, 0, err)
            with open(out, encoding="utf-8") as f:
                data = json.load(f)
        self.assertEqual(list(data), ["versionName", "versionCode", "apkUrl", "sha256", "notes"])
        self.assertEqual(data["versionCode"], 10203)
        self.assertEqual(data["apkUrl"],
                         "https://github.com/KianHelmrich12/Since/releases/download/v1.2.3/since-1.2.3.apk")
        self.assertEqual(data["sha256"], rl.sha256_file(os.path.join(FIX, "firmware.bin")))

    def test_rejects_bad_version(self):
        code, _, _ = run_quiet(make_app_latest.main, [
            "--version", "1.200.0", "--apk", os.path.join(FIX, "firmware.bin"), "--apk-url", "https://x"])
        self.assertEqual(code, 1)


def partition_table(entries):
    import struct
    out = b""
    for ptype, subtype, offset, size, label in entries:
        out += struct.pack("<HBBII16sI", 0x50AA, ptype, subtype, offset, size, label.encode(), 0)
    return out + b"\xeb\xeb" + b"\xff" * 30


# default_16MB.csv, so wie sie im Build als partitions.bin landet
DEFAULT_16MB = [(1, 0x02, 0x9000, 0x5000, "nvs"), (1, 0x00, 0xE000, 0x2000, "otadata"),
                (0, 0x10, 0x10000, 0x640000, "app0"), (0, 0x11, 0x650000, 0x640000, "app1"),
                (1, 0x82, 0xC90000, 0x360000, "spiffs"), (1, 0x03, 0xFF0000, 0x10000, "coredump")]


class FlasherTest(unittest.TestCase):
    def test_build_site(self):
        with tempfile.TemporaryDirectory() as tmp:
            parts = os.path.join(tmp, "partitions.bin")
            with open(parts, "wb") as f:
                f.write(partition_table(DEFAULT_16MB))
            site = os.path.join(tmp, "site")
            code, out, err = run_quiet(make_flasher.main, [
                "--version", "1.2.3", "--site", site, "--factory", os.path.join(FIX, "firmware.bin"),
                "--littlefs", os.path.join(FIX, "littlefs.bin"), "--partitions", parts,
                "--release-url", "https://example.invalid/r/v1.2.3"])
            self.assertEqual(code, 0, err)
            with open(os.path.join(site, "manifest.json"), encoding="utf-8") as f:
                m = json.load(f)
            self.assertEqual(m["version"], "1.2.3")
            self.assertEqual(m["builds"][0]["parts"], [
                {"path": "flasher/firmware.factory-1.2.3.bin", "offset": 0},
                {"path": "update/littlefs-1.2.3.bin", "offset": 0xC90000}])
            for part in m["builds"][0]["parts"]:
                self.assertTrue(os.path.isfile(os.path.join(site, part["path"])))
            with open(os.path.join(site, "index.html"), encoding="utf-8") as f:
                html = f.read()
            self.assertNotIn("__", html)
            self.assertIn("0xC90000", html)
            self.assertIn("https://example.invalid/r/v1.2.3", html)

    def test_template_offset_matches_default_table(self):
        # Die Vorlage nennt den Offset nur zur Dokumentation; er soll trotzdem stimmen.
        with open(os.path.join(make_flasher.TEMPLATE_DIR, "manifest.json"), encoding="utf-8") as f:
            m = json.load(f)
        fs = make_flasher.filesystem_partition(make_flasher.parse_partitions(partition_table(DEFAULT_16MB)))
        self.assertEqual(m["builds"][0]["parts"][1]["offset"], fs["offset"])

    def test_littlefs_too_large(self):
        with tempfile.TemporaryDirectory() as tmp:
            parts = os.path.join(tmp, "partitions.bin")
            with open(parts, "wb") as f:
                f.write(partition_table([(1, 0x82, 0x9000, 1000, "spiffs")]))
            with self.assertRaises(ValueError):
                make_flasher.build("1.2.3", tmp, os.path.join(FIX, "firmware.bin"),
                                   os.path.join(FIX, "littlefs.bin"), parts)


if __name__ == "__main__":
    unittest.main()
