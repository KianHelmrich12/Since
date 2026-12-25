// SPDX-License-Identifier: GPL-3.0-or-later
#include "ota_update.h"

#include "boot_guard.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <Update.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <esp_task_wdt.h>

#include <atomic>
#include <functional>
#include <mutex>

#include "battery.h"
#include "device.h"
#include "hw.h"
#include "update.h"
#include "update_key.h"
#include "version.h"

namespace ota {
namespace {

constexpr uint32_t kTaskStack = 16384;
constexpr unsigned long kWifiTimeoutMs = 15000;
constexpr int32_t kConnectTimeoutMs = 10000;
constexpr uint16_t kReadTimeoutMs = 15000;
constexpr unsigned long kHandshakeTimeoutS = 20;
constexpr unsigned long kStallMs = 20000;     // so lange ohne Daten → network
constexpr size_t kMaxManifestBytes = 8192;
constexpr const char* kNs = "since";
constexpr const char* kKeyLastCheck = "updChk";
constexpr const char* kKeyFsSha = "fsSha";

std::mutex g_mu;
since::UpdateStatus g_status;
bool g_loaded = false;
std::atomic<bool> g_busy{false};
std::atomic<bool> g_restart{false};

struct Job {
  since::Config cfg;
  bool install = false;
};

// --- Zustand

void ensureLoaded() {  // mit g_mu gehalten
  if (g_loaded) return;
  g_loaded = true;
  Preferences p;
  if (p.begin(kNs, true)) {
    g_status.lastCheck = p.getLong64(kKeyLastCheck, 0);
    p.end();
  }
}

void setState(const char* state, int progress = -1) {
  std::lock_guard<std::mutex> lock(g_mu);
  g_status.state = state;
  if (progress >= 0) g_status.progress = progress;
}

void fail(const std::string& code) {
  Serial.printf("ota: failed (%s)\n", code.c_str());
  std::lock_guard<std::mutex> lock(g_mu);
  g_status.state = "failed";
  g_status.error = code;
}

void beginRun(const char* state) {
  std::lock_guard<std::mutex> lock(g_mu);
  ensureLoaded();
  g_status.state = state;
  g_status.progress = 0;
  g_status.error.clear();
}

void storeLastCheck(since::Epoch t) {
  {
    std::lock_guard<std::mutex> lock(g_mu);
    g_status.lastCheck = t;
  }
  Preferences p;
  if (p.begin(kNs, false)) {
    p.putLong64(kKeyLastCheck, t);
    p.end();
  }
}

std::string storedFsSha() {
  Preferences p;
  if (!p.begin(kNs, true)) return "";
  const String v = p.getString(kKeyFsSha, "");
  p.end();
  return v.c_str();
}

void storeFsSha(const std::string& sha) {
  Preferences p;
  if (!p.begin(kNs, false)) return;
  p.putString(kKeyFsSha, sha.c_str());
  p.end();
}

void keepAlive() {
  esp_task_wdt_reset();
  device::hooks().touch();  // Setup-Modus nicht wegen Inaktivität beenden
}

// --- WLAN

bool connectWifi(const since::Config& cfg, bool apActive) {
  if (WiFi.status() == WL_CONNECTED) return true;
  WiFi.persistent(false);
  WiFi.mode(apActive ? WIFI_AP_STA : WIFI_STA);  // AP+STA: Portal bleibt erreichbar
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPassword.c_str());
  const unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < kWifiTimeoutMs) {
    keepAlive();
    delay(100);
  }
  return WiFi.status() == WL_CONNECTED;
}

void releaseWifi(bool apActive) {
  if (apActive) {
    WiFi.disconnect(false, false);  // nur STA trennen, Soft-AP bleibt
    WiFi.mode(WIFI_AP);
  } else {
    WiFi.disconnect(true, true);
    WiFi.mode(WIFI_OFF);
  }
}

// --- HTTPS

using Sink = std::function<bool(const uint8_t*, size_t)>;

// Lädt url und reicht die Daten an sink weiter. expected > 0: genau so viele Bytes.
// Fehlercode: "" | network | size_mismatch | flash_error (sink lehnt ab) | too_large
std::string fetch(const std::string& url, size_t expected, size_t maxBytes, const Sink& sink) {
  NetworkClientSecure client;
  client.useBuiltinCACertBundle();  // CA-Bundle des Arduino-Cores, nie setInsecure()
  client.setHandshakeTimeout(kHandshakeTimeoutS);
  HTTPClient http;
  http.setConnectTimeout(kConnectTimeoutMs);
  http.setTimeout(kReadTimeoutMs);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setReuse(false);
  http.setUserAgent("since/" SINCE_FW_VERSION);
  if (!http.begin(client, url.c_str())) return "network";
  keepAlive();
  const int code = http.GET();
  keepAlive();
  if (code != HTTP_CODE_OK) {
    Serial.printf("ota: GET %s -> %d\n", url.c_str(), code);
    http.end();
    return "network";
  }
  const int len = http.getSize();  // -1 = unbekannt (chunked)
  if (len >= 0 && expected > 0 && static_cast<size_t>(len) != expected) {
    http.end();
    return "size_mismatch";
  }
  if (len >= 0 && static_cast<size_t>(len) > maxBytes) {
    http.end();
    return "too_large";
  }
  NetworkClient* stream = http.getStreamPtr();
  uint8_t buf[2048];
  size_t got = 0;
  unsigned long last = millis();
  std::string err;
  while (err.empty() && (http.connected() || stream->available() > 0)) {
    if (len >= 0 && got == static_cast<size_t>(len)) break;
    const int avail = stream->available();
    if (avail <= 0) {
      if (millis() - last > kStallMs) {
        err = "network";
        break;
      }
      keepAlive();
      delay(5);
      continue;
    }
    const size_t want = static_cast<size_t>(avail) < sizeof(buf) ? static_cast<size_t>(avail) : sizeof(buf);
    const int n = stream->read(buf, want);
    if (n <= 0) continue;
    got += static_cast<size_t>(n);
    if (got > maxBytes) err = expected > 0 ? "size_mismatch" : "too_large";
    else if (!sink(buf, static_cast<size_t>(n))) err = "flash_error";
    last = millis();
    keepAlive();
  }
  http.end();
  if (!err.empty()) return err;
  if (len >= 0 && got < static_cast<size_t>(len)) return "network";  // Verbindung abgerissen
  if (expected > 0 && got != expected) return "size_mismatch";
  return "";
}

std::string manifestUrl() {
  return std::string(SINCE_UPDATE_BASE_URL) + "/" + SINCE_UPDATE_CHANNEL + ".json";
}

// Lädt und bewertet das Manifest; aktualisiert available/notes/lastCheck.
since::UpdateDecision checkManifest() {
  since::UpdateDecision d;
  std::string json;
  const std::string err = fetch(manifestUrl(), 0, kMaxManifestBytes, [&json](const uint8_t* p, size_t n) {
    json.append(reinterpret_cast<const char*>(p), n);
    return true;
  });
  if (!err.empty()) {
    d.error = err == "too_large" ? "bad_manifest" : "network";
    return d;
  }
  d = since::evaluateManifest(json, SINCE_FW_VERSION, since::kUpdateProduct,
                              update_key::kPublicKey.bytes);
  storeLastCheck(hw::rtcNow());
  {
    std::lock_guard<std::mutex> lock(g_mu);
    g_status.available = d.available;
    g_status.notes = d.available.empty() ? "" : d.manifest.notes;
  }
  Serial.printf("ota: manifest %s (running %s) -> %s\n", d.manifest.version.c_str(), SINCE_FW_VERSION,
                d.error.empty() ? "update" : d.error.c_str());
  return d;
}

// Schreibt ein Image in die Partition (U_FLASH oder U_SPIFFS) und prüft Größe + SHA-256
// vor Update.end(). done/total: Fortschritt über alle Images.
std::string writeImage(const since::UpdateImage& img, int command, size_t* done, size_t total) {
  if (!Update.begin(img.size, command)) {
    Serial.printf("ota: Update.begin: %s\n", Update.errorString());
    return "flash_error";
  }
  setState("downloading");
  since::Sha256 sha;
  const std::string err = fetch(img.url, img.size, img.size, [&](const uint8_t* p, size_t n) {
    sha.update(p, n);
    if (Update.write(const_cast<uint8_t*>(p), n) != n) return false;
    *done += n;
    setState("downloading", static_cast<int>(static_cast<uint64_t>(*done) * 99 / total));
    return true;
  });
  if (!err.empty()) {
    if (err == "flash_error") Serial.printf("ota: Update.write: %s\n", Update.errorString());
    Update.abort();
    return err;
  }
  setState("verifying");
  if (sha.finishHex() != img.sha256) {
    Update.abort();
    return "hash_mismatch";
  }
  setState("installing");
  // Für U_FLASH schaltet Update.end() auch die Boot-Partition um.
  if (!Update.end()) {
    Serial.printf("ota: Update.end: %s\n", Update.errorString());
    return "flash_error";
  }
  return "";
}

void install(const since::UpdateManifest& m) {
  const bool needFs = m.littlefs.present && storedFsSha() != m.littlefs.sha256;
  const size_t total = m.firmware.size + (needFs ? m.littlefs.size : 0);
  size_t done = 0;
  std::string err = writeImage(m.firmware, U_FLASH, &done, total);
  if (!err.empty()) return fail(err);
  if (needFs) {
    // Update.end() hat schon auf die neue Firmware umgeschaltet. Zurück, bis LittleFS fertig
    // ist: Fällt jetzt der Strom aus, startet die alte Firmware und holt beim nächsten Mal
    // beides erneut. Die neue hielte sich für aktuell und ließe die Web-UI kaputt.
    const esp_partition_t* updated = esp_ota_get_boot_partition();
    if (updated == nullptr ||
        esp_ota_set_boot_partition(esp_ota_get_running_partition()) != ESP_OK) {
      return fail("flash_error");
    }
    forgetFsImage();
    LittleFS.end();  // Portal liefert währenddessen keine Dateien mehr; Neustart folgt
    err = writeImage(m.littlefs, U_SPIFFS, &done, total);
    if (!err.empty()) return fail(err);
    storeFsSha(m.littlefs.sha256);
    if (esp_ota_set_boot_partition(updated) != ESP_OK) return fail("flash_error");
  }
  // Neues Image als unbestätigt markieren: bestätigt sich erst nach einem vollständigen
  // Weckzyklus, sonst Rollback nach 3 Starts (boot_guard, docs/update-protocol.md).
  if (!bootGuardMarkPendingAfterInstall()) {
    Serial.println("ota: boot guard konnte das Image nicht markieren (Sicherheitsnetz greift)");
  }
  Serial.printf("ota: %s installed, restart\n", m.version.c_str());
  setState("done", 100);
  g_restart = true;
}

void run(const Job& job) {
  if (update_key::kIsTestKey) Serial.println("ota: WARNUNG - TEST-Schluessel eingebaut, nicht fuer Releases!");
  const bool apActive = (WiFi.getMode() & WIFI_MODE_AP) != 0;
  if (!connectWifi(job.cfg, apActive)) {
    releaseWifi(apActive);
    return fail("no_wifi");
  }
  const since::UpdateDecision d = checkManifest();
  if (!job.install) {
    if (d.error.empty() || d.error == "up_to_date") setState("idle");
    else fail(d.error);
  } else if (!d.error.empty()) {
    fail(d.error);
  } else {
    install(d.manifest);
  }
  releaseWifi(apActive);
}

void task(void* arg) {
  Job* job = static_cast<Job*>(arg);
  esp_task_wdt_add(nullptr);
  run(*job);
  delete job;
  esp_task_wdt_delete(nullptr);
  g_busy = false;
  vTaskDelete(nullptr);
}

bool batteryOk(int batteryMv) {
  // Ohne Akku läuft das Gerät zwangsläufig über USB. Ladezustand selbst ist nicht messbar.
  const int usb = batteryMv < since::kBatteryAbsentMv ? 1 : -1;
  const int pct = usb == 1 ? 0 : since::batteryPercent(batteryMv);
  return since::updateBatteryOk(pct, usb);
}

// Temperatur-Schwelle (since::updateTemperatureOk); ohne lesbare RTC kein Hindernis.
bool temperatureOk() {
  float c = 0.0f;
  const bool known = hw::rtcTemperature(&c);
  return since::updateTemperatureOk(known, c);
}

std::string startJob(const since::Config& cfg, bool installNow, int batteryMv) {
  if (g_restart) return "busy";        // Neustart steht bevor
  if (g_busy.exchange(true)) return "busy";  // Portal und BLE können gleichzeitig fragen
  // Auch beim Installieren wird das Manifest zuerst frisch geladen und geprüft.
  beginRun("checking");
  std::string err;
  if (cfg.wifiSsid.empty()) err = "no_wifi";
  else if (installNow && !batteryOk(batteryMv)) err = "low_battery";
  else if (installNow && !temperatureOk()) err = "temperature";
  if (!err.empty()) {
    fail(err);
    g_busy = false;
    return err;
  }
  Job* job = new Job{cfg, installNow};
  if (xTaskCreate(task, "ota", kTaskStack, job, 1, nullptr) != pdPASS) {
    delete job;
    g_busy = false;
    fail("busy");
    return "busy";
  }
  return "";
}

}  // namespace

std::string startCheck(const since::Config& cfg) { return startJob(cfg, false, 0); }

std::string startInstall(const since::Config& cfg, int batteryMv) {
  return startJob(cfg, true, batteryMv);
}

bool runAutomatic(const since::Config& cfg, int batteryMv) {
  if (cfg.wifiSsid.empty() || g_busy.exchange(true)) return false;
  beginRun("checking");
  if (!batteryOk(batteryMv)) {
    fail("low_battery");
    g_busy = false;
    return false;
  }
  if (!temperatureOk()) {
    fail("temperature");
    g_busy = false;
    return false;
  }
  run(Job{cfg, true});  // im aufrufenden Task; füttert dessen Watchdog
  g_busy = false;
  return g_restart;
}

since::UpdateStatus status() {
  std::lock_guard<std::mutex> lock(g_mu);
  ensureLoaded();
  return g_status;
}

bool busy() { return g_busy; }
void forgetFsImage() { storeFsSha(""); }
bool restartRequested() { return g_restart; }

}  // namespace ota
