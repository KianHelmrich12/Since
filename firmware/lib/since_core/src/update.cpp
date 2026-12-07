// SPDX-License-Identifier: GPL-3.0-or-later
#include "update.h"

#include <ArduinoJson.h>

#include <cstring>

#include "third_party/monocypher/monocypher-ed25519.h"

namespace since {
namespace {

bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isIdentChar(char c) {
  return isDigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-';
}

// Numerischer SemVer-Teil: nur Ziffern, keine führende Null (außer "0"), ohne Überlauf
bool parseNumber(const std::string& s, long* out) {
  if (s.empty() || s.size() > 9) return false;
  if (s.size() > 1 && s[0] == '0') return false;
  long v = 0;
  for (char c : s) {
    if (!isDigit(c)) return false;
    v = v * 10 + (c - '0');
  }
  *out = v;
  return true;
}

// Punkt-getrennte Bezeichner (Pre-Release oder Build)
bool validIdentifiers(const std::string& s, bool noLeadingZeros) {
  if (s.empty()) return false;
  size_t start = 0;
  while (start <= s.size()) {
    size_t end = s.find('.', start);
    if (end == std::string::npos) end = s.size();
    const std::string id = s.substr(start, end - start);
    if (id.empty()) return false;
    bool numeric = true;
    for (char c : id) {
      if (!isIdentChar(c)) return false;
      if (!isDigit(c)) numeric = false;
    }
    if (noLeadingZeros && numeric && id.size() > 1 && id[0] == '0') return false;
    start = end + 1;
  }
  return true;
}

bool allDigits(const std::string& s) {
  for (char c : s)
    if (!isDigit(c)) return false;
  return !s.empty();
}

int comparePre(const std::string& a, const std::string& b) {
  if (a.empty() || b.empty()) {
    if (a.empty() && b.empty()) return 0;
    return a.empty() ? 1 : -1;  // ohne Pre-Release ist größer
  }
  size_t ia = 0, ib = 0;
  while (true) {
    const bool endA = ia > a.size(), endB = ib > b.size();
    if (endA || endB) return endA == endB ? 0 : (endA ? -1 : 1);
    size_t ea = a.find('.', ia), eb = b.find('.', ib);
    if (ea == std::string::npos) ea = a.size();
    if (eb == std::string::npos) eb = b.size();
    const std::string x = a.substr(ia, ea - ia), y = b.substr(ib, eb - ib);
    const bool nx = allDigits(x), ny = allDigits(y);
    int c = 0;
    if (nx && ny) {
      c = x.size() != y.size() ? (x.size() < y.size() ? -1 : 1) : x.compare(y);
    } else if (nx != ny) {
      c = nx ? -1 : 1;  // numerische Bezeichner sind kleiner
    } else {
      c = x.compare(y);
    }
    if (c != 0) return c < 0 ? -1 : 1;
    ia = ea + 1;
    ib = eb + 1;
  }
}

constexpr uint32_t kK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

int base64Value(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}

bool readString(JsonVariantConst v, std::string* out, bool required) {
  if (v.isNull()) return !required;
  if (!v.is<const char*>()) return false;
  *out = v.as<const char*>();
  return !required || !out->empty();
}

bool readImage(JsonVariantConst v, UpdateImage* img) {
  if (!v.is<JsonObjectConst>()) return false;
  if (!readString(v["url"], &img->url, true)) return false;
  if (img->url.rfind("https://", 0) != 0) return false;  // Gerät lädt nur über TLS
  JsonVariantConst size = v["size"];
  if (!size.is<uint32_t>() || size.as<uint32_t>() == 0) return false;
  img->size = size.as<uint32_t>();
  if (!readString(v["sha256"], &img->sha256, true) || img->sha256.size() != 64) return false;
  for (char& c : img->sha256) {
    if (hexValue(c) < 0) return false;
    if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
  }
  img->present = true;
  return true;
}

bool validVersion(const std::string& s) {
  SemVer v;
  return parseSemVer(s, &v);
}

SemVer versionOrZero(const std::string& s) {
  SemVer v;
  if (!parseSemVer(s, &v)) v = SemVer();
  return v;
}

}  // namespace

bool parseSemVer(const std::string& s, SemVer* out) {
  std::string core = s;
  const size_t plus = core.find('+');
  if (plus != std::string::npos) {
    if (!validIdentifiers(core.substr(plus + 1), false)) return false;
    core.resize(plus);
  }
  std::string pre;
  const size_t dash = core.find('-');
  if (dash != std::string::npos) {
    pre = core.substr(dash + 1);
    if (!validIdentifiers(pre, true)) return false;
    core.resize(dash);
  }
  const size_t d1 = core.find('.');
  if (d1 == std::string::npos) return false;
  const size_t d2 = core.find('.', d1 + 1);
  if (d2 == std::string::npos || core.find('.', d2 + 1) != std::string::npos) return false;
  SemVer v;
  if (!parseNumber(core.substr(0, d1), &v.major) ||
      !parseNumber(core.substr(d1 + 1, d2 - d1 - 1), &v.minor) ||
      !parseNumber(core.substr(d2 + 1), &v.patch))
    return false;
  v.pre = pre;
  *out = v;
  return true;
}

int compareSemVer(const SemVer& a, const SemVer& b) {
  if (a.major != b.major) return a.major < b.major ? -1 : 1;
  if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
  if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
  return comparePre(a.pre, b.pre);
}

// --- SHA-256

void Sha256::reset() {
  static const uint32_t kInit[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  std::memcpy(h_, kInit, sizeof(h_));
  bufLen_ = 0;
  total_ = 0;
}

void Sha256::block(const uint8_t* p) {
  uint32_t w[64];
  for (int i = 0; i < 16; ++i) {
    w[i] = (uint32_t(p[4 * i]) << 24) | (uint32_t(p[4 * i + 1]) << 16) |
           (uint32_t(p[4 * i + 2]) << 8) | uint32_t(p[4 * i + 3]);
  }
  for (int i = 16; i < 64; ++i) {
    const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
    const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
    w[i] = w[i - 16] + s0 + w[i - 7] + s1;
  }
  uint32_t a = h_[0], b = h_[1], c = h_[2], d = h_[3], e = h_[4], f = h_[5], g = h_[6], h = h_[7];
  for (int i = 0; i < 64; ++i) {
    const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
    const uint32_t ch = (e & f) ^ (~e & g);
    const uint32_t t1 = h + S1 + ch + kK[i] + w[i];
    const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
    const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
    const uint32_t t2 = S0 + maj;
    h = g;
    g = f;
    f = e;
    e = d + t1;
    d = c;
    c = b;
    b = a;
    a = t1 + t2;
  }
  h_[0] += a;
  h_[1] += b;
  h_[2] += c;
  h_[3] += d;
  h_[4] += e;
  h_[5] += f;
  h_[6] += g;
  h_[7] += h;
}

void Sha256::update(const void* data, size_t len) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  total_ += len;
  if (bufLen_ > 0) {
    const size_t n = len < 64 - bufLen_ ? len : 64 - bufLen_;
    std::memcpy(buf_ + bufLen_, p, n);
    bufLen_ += n;
    p += n;
    len -= n;
    if (bufLen_ < 64) return;
    block(buf_);
    bufLen_ = 0;
  }
  while (len >= 64) {
    block(p);
    p += 64;
    len -= 64;
  }
  if (len > 0) {
    std::memcpy(buf_, p, len);
    bufLen_ = len;
  }
}

void Sha256::finish(uint8_t out[32]) {
  const uint64_t bits = total_ * 8;
  const uint8_t pad = 0x80;
  update(&pad, 1);
  const uint8_t zero = 0;
  while (bufLen_ != 56) update(&zero, 1);
  uint8_t len[8];
  for (int i = 0; i < 8; ++i) len[i] = static_cast<uint8_t>(bits >> (56 - 8 * i));
  update(len, 8);
  for (int i = 0; i < 8; ++i) {
    out[4 * i] = static_cast<uint8_t>(h_[i] >> 24);
    out[4 * i + 1] = static_cast<uint8_t>(h_[i] >> 16);
    out[4 * i + 2] = static_cast<uint8_t>(h_[i] >> 8);
    out[4 * i + 3] = static_cast<uint8_t>(h_[i]);
  }
  reset();
}

std::string Sha256::finishHex() {
  uint8_t d[32];
  finish(d);
  return toHex(d, sizeof(d));
}

std::string toHex(const uint8_t* data, size_t len) {
  static const char kDigits[] = "0123456789abcdef";
  std::string s;
  s.reserve(len * 2);
  for (size_t i = 0; i < len; ++i) {
    s += kDigits[data[i] >> 4];
    s += kDigits[data[i] & 0x0f];
  }
  return s;
}

bool parseHex(const std::string& hex, uint8_t* out, size_t len) {
  if (hex.size() != len * 2) return false;
  for (size_t i = 0; i < len; ++i) {
    const int hi = hexValue(hex[2 * i]), lo = hexValue(hex[2 * i + 1]);
    if (hi < 0 || lo < 0) return false;
    out[i] = static_cast<uint8_t>((hi << 4) | lo);
  }
  return true;
}

bool decodeBase64(const std::string& in, uint8_t* out, size_t maxLen, size_t* outLen) {
  if (in.empty() || in.size() % 4 != 0) return false;
  size_t n = 0;
  for (size_t i = 0; i < in.size(); i += 4) {
    const bool last = i + 4 == in.size();
    int v[4];
    int pad = 0;
    for (int j = 0; j < 4; ++j) {
      const char c = in[i + j];
      if (c == '=' && last && j >= 2) {
        v[j] = 0;
        ++pad;
        continue;
      }
      if (pad > 0) return false;  // '=' nur am Ende
      v[j] = base64Value(c);
      if (v[j] < 0) return false;
    }
    const uint32_t triple = (uint32_t(v[0]) << 18) | (uint32_t(v[1]) << 12) |
                            (uint32_t(v[2]) << 6) | uint32_t(v[3]);
    const int bytes = 3 - pad;
    for (int j = 0; j < bytes; ++j) {
      if (n >= maxLen) return false;
      out[n++] = static_cast<uint8_t>(triple >> (16 - 8 * j));
    }
  }
  *outLen = n;
  return true;
}

// --- Manifest

std::string parseUpdateManifest(const std::string& json, UpdateManifest* out) {
  JsonDocument doc;
  if (deserializeJson(doc, json) != DeserializationError::Ok || !doc.is<JsonObjectConst>())
    return "bad_manifest";
  JsonObjectConst o = doc.as<JsonObjectConst>();
  UpdateManifest m;
  if (!o["schema"].is<int>()) return "bad_manifest";
  m.schema = o["schema"].as<int>();
  if (m.schema != kUpdateManifestSchema) return "bad_manifest";
  if (!readString(o["product"], &m.product, true) || !readString(o["channel"], &m.channel, true) ||
      !readString(o["version"], &m.version, true) || !validVersion(m.version) ||
      !readString(o["released"], &m.released, false) ||
      !readString(o["minVersion"], &m.minVersion, false) ||
      !readString(o["notes"], &m.notes, false))
    return "bad_manifest";
  if (!m.minVersion.empty() && !validVersion(m.minVersion)) return "bad_manifest";
  if (!readImage(o["firmware"], &m.firmware)) return "bad_manifest";
  if (!o["littlefs"].isNull() && !readImage(o["littlefs"], &m.littlefs)) return "bad_manifest";
  JsonVariantConst sig = o["signature"];
  if (sig.is<const char*>()) {
    size_t n = 0;
    m.hasSignature = decodeBase64(sig.as<const char*>(), m.signature, sizeof(m.signature), &n) &&
                     n == sizeof(m.signature);
  } else if (!sig.isNull()) {
    return "bad_manifest";
  }
  *out = m;
  return "";
}

std::string updateSigningPayload(const UpdateManifest& m) {
  std::string p = "since-update-v1\n";
  p += m.product + "\n";
  p += m.channel + "\n";
  p += m.version + "\n";
  p += m.firmware.sha256 + "\n";
  p += std::to_string(m.firmware.size) + "\n";
  p += (m.littlefs.present ? m.littlefs.sha256 : std::string()) + "\n";
  p += std::to_string(m.littlefs.present ? m.littlefs.size : 0) + "\n";
  p += m.minVersion + "\n";
  return p;
}

bool ed25519Verify(const uint8_t signature[64], const uint8_t publicKey[32], const uint8_t* msg,
                   size_t len) {
  return crypto_ed25519_check(signature, publicKey, msg, len) == 0;
}

bool verifyUpdateManifest(const UpdateManifest& m, const uint8_t publicKey[32]) {
  if (!m.hasSignature) return false;
  const std::string payload = updateSigningPayload(m);
  return ed25519Verify(m.signature, publicKey, reinterpret_cast<const uint8_t*>(payload.data()),
                       payload.size());
}

UpdateDecision evaluateManifest(const std::string& json, const std::string& runningVersion,
                                const std::string& product, const uint8_t publicKey[32]) {
  UpdateDecision d;
  d.error = parseUpdateManifest(json, &d.manifest);
  if (!d.error.empty()) return d;
  if (!verifyUpdateManifest(d.manifest, publicKey)) {
    d.error = "bad_signature";
    return d;
  }
  if (d.manifest.product != product) {
    d.error = "wrong_product";
    return d;
  }
  const SemVer running = versionOrZero(runningVersion);
  SemVer offered;
  parseSemVer(d.manifest.version, &offered);  // in parseUpdateManifest geprüft
  if (compareSemVer(offered, running) <= 0) {
    d.error = "up_to_date";
    return d;
  }
  d.available = d.manifest.version;
  if (!d.manifest.minVersion.empty()) {
    SemVer min;
    parseSemVer(d.manifest.minVersion, &min);
    if (compareSemVer(running, min) < 0) d.error = "too_old";
  }
  return d;
}

bool updateBatteryOk(int batteryPercent, int usb) {
  return usb == 1 || batteryPercent >= kUpdateMinBatteryPercent;
}

bool updateTemperatureOk(bool temperatureKnown, float celsius) {
  return !temperatureKnown ||
         (celsius >= kUpdateMinTemperatureC && celsius <= kUpdateMaxTemperatureC);
}

}  // namespace since
