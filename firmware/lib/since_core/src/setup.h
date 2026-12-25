// SPDX-License-Identifier: GPL-3.0-or-later
// Setup-Modus: Gerätename, zufällige Zugangsdaten, WLAN-QR-Code.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace since {

// "since-AB12" aus den letzten beiden MAC-Bytes
std::string deviceName(const uint8_t mac[6]);

// Zufallsquelle: liefert gleichverteilte 32-bit-Werte (Gerät: esp_random()).
using RandomFn = std::function<uint32_t()>;

// 10 Zeichen aus einem Alphabet ohne Verwechsler (kein 0/O, 1/l/I)
std::string randomWifiPassword(const RandomFn& rnd);
// 6 Ziffern, führende Nullen erhalten
std::string randomPasskey(const RandomFn& rnd, uint32_t* numeric = nullptr);

// "WIFI:T:WPA;S:<ssid>;P:<pwd>;;" mit Escaping von \ ; , : "
std::string wifiQrPayload(const std::string& ssid, const std::string& password);

// --- Ende des Setup-Modus
constexpr uint32_t kSetupTimeoutMs = 10UL * 60UL * 1000UL;    // ohne Aktivität
constexpr uint32_t kSetupMaxMs = 30UL * 60UL * 1000UL;        // harte Obergrenze (Akku)
constexpr uint32_t kSetupUpdateMaxMs = 45UL * 60UL * 1000UL;  // dieselbe, solange ein Update läuft

struct SetupProgress {
  bool exitRequested = false;   // „Fertig“ in Portal oder App
  bool updateBusy = false;      // Update-Task läuft: Funk aus oder Schlaf würde ihn abbrechen
  bool restartPending = false;  // Neustart steht an (Update installiert, Werksreset)
  uint32_t idleMs = 0;          // seit der letzten Aktivität
  uint32_t totalMs = 0;         // seit Beginn des Setup-Modus
};

bool setupShouldEnd(const SetupProgress& p);

// Prüft den Code vom Display (Header X-Setup-Code). Nach kMaxFailures falschen Codes bleibt
// er bis zum nächsten Setup-Modus gesperrt, sonst ließen sich 6 Ziffern durchprobieren.
class CodeGuard {
 public:
  static constexpr int kMaxFailures = 10;
  void reset() { failures_ = 0; }
  bool locked() const { return failures_ >= kMaxFailures; }
  // Ein fehlender Code wird abgelehnt, zählt aber nicht als Versuch.
  bool check(const std::string& expected, const std::string& given);

 private:
  int failures_ = 0;
};

}  // namespace since
