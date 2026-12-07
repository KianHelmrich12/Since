// SPDX-License-Identifier: GPL-3.0-or-later
// Firmware-Update: SemVer, SHA-256, Ed25519, Manifest-Prüfung gegen shared/fixtures/update/
#include <unity.h>

#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

#include "since_core.h"

using namespace since;

static const std::string kDir = std::string(SINCE_FIXTURES_DIR) + "/update";

// NUR TEST: öffentlicher Schlüssel aus shared/fixtures/update/test_key.json
static const char* kTestPubHex = "724fdf402932ba1fa755fff221f7cdc54eaa099416287edd49cbd11df0feeaf8";

static std::string readFile(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

static void testKey(uint8_t out[32]) { TEST_ASSERT_TRUE(parseHex(kTestPubHex, out, 32)); }

static UpdateDecision evalFixture(const char* name, const char* running = "0.9.0") {
  uint8_t key[32];
  testKey(key);
  const std::string json = readFile(kDir + "/" + name);
  TEST_ASSERT_FALSE_MESSAGE(json.empty(), name);
  return evaluateManifest(json, running, kUpdateProduct, key);
}

static std::string sha256Hex(const std::string& data) {
  Sha256 h;
  h.update(data.data(), data.size());
  return h.finishHex();
}

// --- SemVer

static int cmp(const char* a, const char* b) {
  SemVer x, y;
  TEST_ASSERT_TRUE_MESSAGE(parseSemVer(a, &x), a);
  TEST_ASSERT_TRUE_MESSAGE(parseSemVer(b, &y), b);
  return compareSemVer(x, y);
}

static void test_semver_parse() {
  SemVer v;
  TEST_ASSERT_TRUE(parseSemVer("1.2.3", &v));
  TEST_ASSERT_EQUAL(1, v.major);
  TEST_ASSERT_EQUAL(2, v.minor);
  TEST_ASSERT_EQUAL(3, v.patch);
  TEST_ASSERT_EQUAL_STRING("", v.pre.c_str());
  TEST_ASSERT_TRUE(parseSemVer("0.9.0-dev+abc1234", &v));
  TEST_ASSERT_EQUAL_STRING("dev", v.pre.c_str());
  TEST_ASSERT_TRUE(parseSemVer("10.20.30-rc.1", &v));
  TEST_ASSERT_EQUAL_STRING("rc.1", v.pre.c_str());
  for (const char* bad : {"", "1", "1.2", "1.2.3.4", "v1.2.3", "01.2.3", "1.2.3-", "1.2.3-a..b",
                          "1.2.3+", "1.2.x", "1.2.3-01", " 1.2.3", "1.2.3 ", "-1.2.3",
                          "1.2.3-ä", "9999999999.0.0"}) {
    TEST_ASSERT_FALSE_MESSAGE(parseSemVer(bad, &v), bad);
  }
}

static void test_semver_compare_table() {
  struct Row {
    const char* a;
    const char* b;
    int expected;
  };
  const Row rows[] = {
      {"1.2.3", "1.2.3", 0},
      {"1.2.4", "1.2.3", 1},
      {"1.3.0", "1.2.9", 1},
      {"2.0.0", "1.99.99", 1},
      {"0.9.0", "0.10.0", -1},  // numerisch, nicht lexikalisch
      {"1.0.0-rc.1", "1.0.0", -1},
      {"1.0.0", "1.0.0-rc.1", 1},
      {"1.0.0-alpha", "1.0.0-alpha.1", -1},
      {"1.0.0-alpha.1", "1.0.0-alpha.beta", -1},
      {"1.0.0-alpha.beta", "1.0.0-beta", -1},
      {"1.0.0-beta", "1.0.0-beta.2", -1},
      {"1.0.0-beta.2", "1.0.0-beta.11", -1},
      {"1.0.0-beta.11", "1.0.0-rc.1", -1},
      {"0.9.0-dev+abc", "0.9.0", -1},
      {"1.2.3+build.5", "1.2.3", 0},  // Build-Metadaten zählen nicht
      {"0.9.1-dev+abc", "0.9.0", 1},
  };
  for (const Row& r : rows) {
    const int c = cmp(r.a, r.b);
    const int sign = c < 0 ? -1 : (c > 0 ? 1 : 0);
    TEST_ASSERT_EQUAL_INT_MESSAGE(r.expected, sign, (std::string(r.a) + " vs " + r.b).c_str());
  }
}

// --- SHA-256 (NIST FIPS 180-4 / CAVS)

static void test_sha256_nist_vectors() {
  TEST_ASSERT_EQUAL_STRING("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
                           sha256Hex("").c_str());
  TEST_ASSERT_EQUAL_STRING("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
                           sha256Hex("abc").c_str());
  TEST_ASSERT_EQUAL_STRING(
      "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
      sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq").c_str());
  TEST_ASSERT_EQUAL_STRING(
      "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1",
      sha256Hex("abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopq"
                "klmnopqrlmnopqrsmnopqrstnopqrstu")
          .c_str());
}

static void test_sha256_million_a_incremental() {
  // 1 000 000 × 'a' in ungeraden Stücken: prüft das Puffern über Blockgrenzen
  Sha256 h;
  const std::string chunk(997, 'a');
  size_t left = 1000000;
  while (left > 0) {
    const size_t n = left < chunk.size() ? left : chunk.size();
    h.update(chunk.data(), n);
    left -= n;
  }
  TEST_ASSERT_EQUAL_STRING("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
                           h.finishHex().c_str());
}

static void test_sha256_byte_by_byte_equals_one_shot() {
  const std::string data = readFile(kDir + "/firmware.bin");
  Sha256 h;
  for (char c : data) h.update(&c, 1);
  TEST_ASSERT_EQUAL_STRING(sha256Hex(data).c_str(), h.finishHex().c_str());
}

// --- Ed25519 (RFC 8032, Abschnitt 7.1, TEST 1)

static void test_ed25519_rfc8032_test1() {
  uint8_t pub[32], sig[64];
  TEST_ASSERT_TRUE(
      parseHex("d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", pub, 32));
  TEST_ASSERT_TRUE(parseHex(
      "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b4"
      "6bd25bf5f0595bbe24655141438e7a100b",
      sig, 64));
  TEST_ASSERT_TRUE(ed25519Verify(sig, pub, nullptr, 0));
  const uint8_t one = 0;
  TEST_ASSERT_FALSE(ed25519Verify(sig, pub, &one, 1));  // anderer Text
  sig[0] ^= 1;
  TEST_ASSERT_FALSE(ed25519Verify(sig, pub, nullptr, 0));
}

// --- Hilfsfunktionen

static void test_hex_and_base64() {
  uint8_t b[4];
  TEST_ASSERT_TRUE(parseHex("00fFa5", b, 3));
  TEST_ASSERT_EQUAL_HEX8(0xff, b[1]);
  TEST_ASSERT_FALSE(parseHex("00f", b, 2));
  TEST_ASSERT_FALSE(parseHex("zz", b, 1));
  size_t n = 0;
  uint8_t out[8];
  TEST_ASSERT_TRUE(decodeBase64("TWFu", out, sizeof(out), &n));
  TEST_ASSERT_EQUAL(3, n);
  TEST_ASSERT_EQUAL_MEMORY("Man", out, 3);
  TEST_ASSERT_TRUE(decodeBase64("TWE=", out, sizeof(out), &n));
  TEST_ASSERT_EQUAL(2, n);
  TEST_ASSERT_TRUE(decodeBase64("TQ==", out, sizeof(out), &n));
  TEST_ASSERT_EQUAL(1, n);
  TEST_ASSERT_FALSE(decodeBase64("TQ=A", out, sizeof(out), &n));
  TEST_ASSERT_FALSE(decodeBase64("T===", out, sizeof(out), &n));
  TEST_ASSERT_FALSE(decodeBase64("TWF", out, sizeof(out), &n));
  TEST_ASSERT_FALSE(decodeBase64("TW!u", out, sizeof(out), &n));
  TEST_ASSERT_FALSE(decodeBase64("TWFuTWFuTWFu", out, sizeof(out), &n));  // zu lang
}

// --- Fixtures

static void test_fixture_valid() {
  const UpdateDecision d = evalFixture("manifest_valid.json");
  TEST_ASSERT_EQUAL_STRING("", d.error.c_str());
  TEST_ASSERT_EQUAL_STRING("1.2.3", d.available.c_str());
  TEST_ASSERT_EQUAL_STRING("Testversion: Fehlerbehebungen", d.manifest.notes.c_str());
  TEST_ASSERT_EQUAL_STRING("0.9.0", d.manifest.minVersion.c_str());
  TEST_ASSERT_TRUE(d.manifest.littlefs.present);
  const std::string fw = readFile(kDir + "/firmware.bin");
  const std::string fs = readFile(kDir + "/littlefs.bin");
  TEST_ASSERT_EQUAL_UINT32(d.manifest.firmware.size, fw.size());
  TEST_ASSERT_EQUAL_UINT32(d.manifest.littlefs.size, fs.size());
  TEST_ASSERT_EQUAL_STRING(d.manifest.firmware.sha256.c_str(), sha256Hex(fw).c_str());
  TEST_ASSERT_EQUAL_STRING(d.manifest.littlefs.sha256.c_str(), sha256Hex(fs).c_str());
}

static void test_fixture_signing_payload() {
  UpdateManifest m;
  TEST_ASSERT_EQUAL_STRING("", parseUpdateManifest(readFile(kDir + "/manifest_valid.json"), &m).c_str());
  TEST_ASSERT_EQUAL_STRING(
      "since-update-v1\nsince-ee04\nstable\n1.2.3\n"
      "6d53db32204be669a2212fcd7f635a4a495a4fd676383a4713cad4f9f90cdd11\n2800\n"
      "deadc71cfd1d369abfb701ad8948303d86d2bb0504f04fe4bf03e0a3df80d13b\n1400\n0.9.0\n",
      updateSigningPayload(m).c_str());
  m.littlefs = UpdateImage();
  m.minVersion.clear();
  TEST_ASSERT_EQUAL_STRING(
      "since-update-v1\nsince-ee04\nstable\n1.2.3\n"
      "6d53db32204be669a2212fcd7f635a4a495a4fd676383a4713cad4f9f90cdd11\n2800\n\n0\n\n",
      updateSigningPayload(m).c_str());
}

static void test_fixture_bad_signature() {
  TEST_ASSERT_EQUAL_STRING("bad_signature", evalFixture("manifest_bad_signature.json").error.c_str());
}

static void test_fixture_tampered_hash() {
  TEST_ASSERT_EQUAL_STRING("bad_signature", evalFixture("manifest_tampered_hash.json").error.c_str());
}

static void test_fixture_unsigned() {
  const UpdateDecision d = evalFixture("manifest_unsigned.json");
  TEST_ASSERT_EQUAL_STRING("bad_signature", d.error.c_str());
  TEST_ASSERT_FALSE(d.manifest.hasSignature);
}

static void test_fixture_wrong_product() {
  TEST_ASSERT_EQUAL_STRING("wrong_product", evalFixture("manifest_wrong_product.json").error.c_str());
}

static void test_wrong_key_rejected() {
  uint8_t key[32];
  testKey(key);
  key[31] ^= 0x01;
  const UpdateDecision d =
      evaluateManifest(readFile(kDir + "/manifest_valid.json"), "0.9.0", kUpdateProduct, key);
  TEST_ASSERT_EQUAL_STRING("bad_signature", d.error.c_str());
}

static void test_up_to_date_and_newer() {
  TEST_ASSERT_EQUAL_STRING("up_to_date", evalFixture("manifest_valid.json", "1.2.3").error.c_str());
  TEST_ASSERT_EQUAL_STRING("up_to_date", evalFixture("manifest_valid.json", "1.3.0").error.c_str());
  const UpdateDecision upToDate = evalFixture("manifest_valid.json", "1.2.3");
  TEST_ASSERT_EQUAL_STRING("", upToDate.available.c_str());
  // Pre-Release derselben Version ist älter → Update
  TEST_ASSERT_EQUAL_STRING("", evalFixture("manifest_valid.json", "1.2.3-rc.1").error.c_str());
  // lokaler Dev-Build
  TEST_ASSERT_EQUAL_STRING("", evalFixture("manifest_valid.json", "1.0.0-dev+abc1234").error.c_str());
}

static void test_too_old_via_min_version() {
  // minVersion 0.9.0 im Fixture
  UpdateDecision d = evalFixture("manifest_valid.json", "0.8.9");
  TEST_ASSERT_EQUAL_STRING("too_old", d.error.c_str());
  TEST_ASSERT_EQUAL_STRING("1.2.3", d.available.c_str());
  TEST_ASSERT_EQUAL_STRING("too_old", evalFixture("manifest_valid.json", "0.9.0-dev+x").error.c_str());
  TEST_ASSERT_EQUAL_STRING("", evalFixture("manifest_valid.json", "0.9.0").error.c_str());
  // nicht lesbare laufende Version gilt als 0.0.0
  TEST_ASSERT_EQUAL_STRING("too_old", evalFixture("manifest_valid.json", "kaputt").error.c_str());
}

static void test_bad_manifests() {
  uint8_t key[32];
  testKey(key);
  const std::string valid = readFile(kDir + "/manifest_valid.json");
  auto replaced = [&](const std::string& from, const std::string& to) {
    std::string s = valid;
    const size_t p = s.find(from);
    TEST_ASSERT_TRUE_MESSAGE(p != std::string::npos, from.c_str());
    s.replace(p, from.size(), to);
    return s;
  };
  const std::string cases[] = {
      "",
      "nicht json",
      "[]",
      "{}",
      replaced("\"schema\": 1", "\"schema\": 2"),
      replaced("\"schema\": 1", "\"schema\": \"1\""),
      replaced("\"version\": \"1.2.3\"", "\"version\": \"1.2\""),
      replaced("\"version\": \"1.2.3\"", "\"version\": 123"),
      replaced("\"product\": \"since-ee04\",", ""),
      replaced("\"minVersion\": \"0.9.0\"", "\"minVersion\": \"neu\""),
      replaced("\"size\": 2800", "\"size\": 0"),
      replaced("\"size\": 2800", "\"size\": -5"),
      replaced("\"size\": 2800", "\"size\": \"2800\""),
      replaced("6d53db32204be669a2212fcd7f635a4a495a4fd676383a4713cad4f9f90cdd11", "6d53"),
      replaced("6d53db32204be669a2212fcd7f635a4a495a4fd676383a4713cad4f9f90cdd11",
               "zz53db32204be669a2212fcd7f635a4a495a4fd676383a4713cad4f9f90cdd11"),
      replaced("https://example.invalid/update/firmware", "http://example.invalid/update/firmware"),
      replaced("\"littlefs\": {", "\"littlefs\": 1, \"x\": {"),
      replaced("\"signature\": \"", "\"signature\": 5, \"y\": \""),
  };
  for (const std::string& c : cases) {
    const UpdateDecision d = evaluateManifest(c, "0.9.0", kUpdateProduct, key);
    TEST_ASSERT_EQUAL_STRING_MESSAGE("bad_manifest", d.error.c_str(), c.c_str());
  }
}

static void test_optional_fields_and_case() {
  uint8_t key[32];
  testKey(key);
  std::string s = readFile(kDir + "/manifest_valid.json");
  // Hash in Großbuchstaben: wird normalisiert, Signatur passt weiterhin
  const std::string lower = "6d53db32204be669a2212fcd7f635a4a495a4fd676383a4713cad4f9f90cdd11";
  std::string upper = lower;
  for (char& c : upper)
    if (c >= 'a' && c <= 'f') c = static_cast<char>(c - 'a' + 'A');
  s.replace(s.find(lower), lower.size(), upper);
  const UpdateDecision d = evaluateManifest(s, "0.9.0", kUpdateProduct, key);
  TEST_ASSERT_EQUAL_STRING("", d.error.c_str());
  TEST_ASSERT_EQUAL_STRING(lower.c_str(), d.manifest.firmware.sha256.c_str());
  // Ohne littlefs/minVersion ist die signierte Nachricht eine andere → bad_signature,
  // aber das Manifest selbst bleibt gültig lesbar.
  UpdateManifest m;
  std::string noFs = readFile(kDir + "/manifest_valid.json");
  const size_t a = noFs.find(",\n  \"littlefs\"");
  const size_t b = noFs.find("},", a) + 1;
  noFs.erase(a, b - a);
  TEST_ASSERT_EQUAL_STRING("", parseUpdateManifest(noFs, &m).c_str());
  TEST_ASSERT_FALSE(m.littlefs.present);
  TEST_ASSERT_EQUAL_STRING("bad_signature",
                           evaluateManifest(noFs, "0.9.0", kUpdateProduct, key).error.c_str());
}

static void test_battery_gate() {
  TEST_ASSERT_TRUE(updateBatteryOk(40, -1));
  TEST_ASSERT_TRUE(updateBatteryOk(100, 0));
  TEST_ASSERT_FALSE(updateBatteryOk(39, -1));
  TEST_ASSERT_FALSE(updateBatteryOk(39, 0));
  TEST_ASSERT_TRUE(updateBatteryOk(5, 1));
}

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_semver_parse);
  RUN_TEST(test_semver_compare_table);
  RUN_TEST(test_sha256_nist_vectors);
  RUN_TEST(test_sha256_million_a_incremental);
  RUN_TEST(test_sha256_byte_by_byte_equals_one_shot);
  RUN_TEST(test_ed25519_rfc8032_test1);
  RUN_TEST(test_hex_and_base64);
  RUN_TEST(test_fixture_valid);
  RUN_TEST(test_fixture_signing_payload);
  RUN_TEST(test_fixture_bad_signature);
  RUN_TEST(test_fixture_tampered_hash);
  RUN_TEST(test_fixture_unsigned);
  RUN_TEST(test_fixture_wrong_product);
  RUN_TEST(test_wrong_key_rejected);
  RUN_TEST(test_up_to_date_and_newer);
  RUN_TEST(test_too_old_via_min_version);
  RUN_TEST(test_bad_manifests);
  RUN_TEST(test_optional_fields_and_case);
  RUN_TEST(test_battery_gate);
  return UNITY_END();
}
