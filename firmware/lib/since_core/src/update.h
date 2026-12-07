// SPDX-License-Identifier: GPL-3.0-or-later
// Firmware-Update: SemVer, Manifest prüfen, Signatur (Ed25519), SHA-256.
// Vertrag: docs/update-protocol.md. Hardwarefrei – Download und Flashen in src/ota_update.cpp.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace since {

constexpr const char* kUpdateProduct = "since-ee04";
constexpr int kUpdateManifestSchema = 1;
constexpr int kUpdateMinBatteryPercent = 40;

// --- SemVer: MAJOR.MINOR.PATCH[-pre][+build]; build wird beim Vergleich ignoriert.
struct SemVer {
  long major = 0;
  long minor = 0;
  long patch = 0;
  std::string pre;  // ohne '-', leer = Release
};

bool parseSemVer(const std::string& s, SemVer* out);
// <0: a < b, 0: gleich, >0: a > b (SemVer-2.0-Präzedenz, Pre-Release < Release)
int compareSemVer(const SemVer& a, const SemVer& b);

// --- SHA-256 (FIPS 180-4), inkrementell
class Sha256 {
 public:
  Sha256() { reset(); }
  void reset();
  void update(const void* data, size_t len);
  void finish(uint8_t out[32]);
  std::string finishHex();  // 64 Zeichen, Kleinbuchstaben

 private:
  void block(const uint8_t* p);
  uint32_t h_[8];
  uint8_t buf_[64];
  size_t bufLen_ = 0;
  uint64_t total_ = 0;
};

std::string toHex(const uint8_t* data, size_t len);
// Genau 2*len Hex-Zeichen (Groß/klein egal) → Bytes
bool parseHex(const std::string& hex, uint8_t* out, size_t len);
// Standard-Base64 mit Padding; out muss maxLen groß sein
bool decodeBase64(const std::string& in, uint8_t* out, size_t maxLen, size_t* outLen);

// --- Manifest
struct UpdateImage {
  bool present = false;
  std::string url;
  uint32_t size = 0;
  std::string sha256;  // 64 Hex, normalisiert auf Kleinbuchstaben
};

struct UpdateManifest {
  int schema = 0;
  std::string product;
  std::string channel;
  std::string version;
  std::string released;
  std::string minVersion;  // leer = keine Untergrenze
  std::string notes;
  UpdateImage firmware;
  UpdateImage littlefs;   // optional
  bool hasSignature = false;
  uint8_t signature[64] = {0};
};

// Liest und prüft die Felder. Fehlercode: "" oder "bad_manifest"; eine fehlende oder
// nicht dekodierbare Signatur ist kein Parse-Fehler (hasSignature=false → bad_signature).
std::string parseUpdateManifest(const std::string& json, UpdateManifest* out);

// Exakter UTF-8-Text, über den signiert wird
std::string updateSigningPayload(const UpdateManifest& m);

// Ed25519 (RFC 8032)
bool ed25519Verify(const uint8_t signature[64], const uint8_t publicKey[32], const uint8_t* msg,
                   size_t len);
bool verifyUpdateManifest(const UpdateManifest& m, const uint8_t publicKey[32]);

struct UpdateDecision {
  // "" = neuere Version installierbar; sonst bad_manifest | bad_signature | wrong_product |
  // too_old | up_to_date
  std::string error;
  std::string available;  // Manifest-Version, wenn neuer als die laufende (auch bei too_old)
  UpdateManifest manifest;
};

// Reine Entscheidung: Parsen → Signatur → Produkt → Version → minVersion.
// Eine nicht lesbare laufende Version gilt als 0.0.0.
UpdateDecision evaluateManifest(const std::string& json, const std::string& runningVersion,
                                const std::string& product, const uint8_t publicKey[32]);

// Akku-Schwelle für den Start eines Updates. usb: -1 unbekannt, 0 nein, 1 ja.
bool updateBatteryOk(int batteryPercent, int usb);

// Temperatur-Schwelle für den Start eines Updates (Fehlercode "temperature"): nur bei
// 0…45 °C, damit Flash-Schreiben und die höhere Last (WLAN) den Akku nicht in der Kälte bzw.
// Hitze belasten. Unbekannte Temperatur (keine RTC) sperrt nicht.
constexpr float kUpdateMinTemperatureC = 0.0f;
constexpr float kUpdateMaxTemperatureC = 45.0f;
bool updateTemperatureOk(bool temperatureKnown, float celsius);

}  // namespace since
