// SPDX-License-Identifier: GPL-3.0-or-later
// Gemeinsame Geräte-API für Webportal (HTTP) und BLE (RPC). Die Hardware-Zugriffe
// stecken hinter DeviceHooks, damit die Logik auf dem Host testbar bleibt.
#pragma once

#include <string>

#include "civil.h"
#include "config.h"

namespace since {

constexpr int kBleProtocolVersion = 1;

// Zustand des Firmware-Updates (docs/update-protocol.md)
struct UpdateStatus {
  std::string state = "idle";  // idle|checking|downloading|verifying|installing|done|failed
  int progress = 0;            // 0..100
  std::string available;       // neuere Version laut Manifest, sonst leer
  std::string notes;           // Release-Notes zur verfügbaren Version
  std::string error;           // Fehlercode bei state=failed
  Epoch lastCheck = 0;
};

// Diagnose für Support und Feldtests
struct DiagStatus {
  std::string resetReason;  // poweron|deepsleep|brownout|panic|watchdog|software|other
  int bootCount = 0;        // Starts seit dem letzten Stromverlust
  bool rolledBack = false;  // nach fehlgeschlagenem Update auf die Vorversion zurückgekehrt
  bool pendingVerify = false;  // neue Firmware läuft, aber noch nicht bestätigt
};

struct DeviceStatus {
  std::string fw;
  std::string name;
  int batteryMv = 0;
  int batteryPercent = 0;
  int charging = -1;  // -1 unbekannt, 0/1
  bool rtcOk = false;
  bool rtcLostPower = false;
  Epoch nowUtc = 0;
  Epoch lastSync = 0;
  int setupRemainingS = 0;
  UpdateStatus update;
  DiagStatus diag;
  // DS3231-Temperatur in °C (0,25 °C Auflösung); JSON null, wenn temperatureKnown = false
  bool temperatureKnown = false;
  float temperatureC = 0.0f;
};

class DeviceHooks {
 public:
  virtual ~DeviceHooks() = default;
  virtual Config loadConfig() = 0;
  virtual bool saveConfig(const Config& c) = 0;
  virtual bool setTime(Epoch utc) = 0;  // RTC stellen, Lost-Power-Flag löschen
  virtual DeviceStatus status() = 0;
  virtual void requestRedraw() = 0;
  virtual void requestExitSetup() = 0;
  virtual void touch() {}  // Aktivität (verlängert Setup-Timeout)
  // Firmware-Update (docs/update-protocol.md). Rückgabe: Fehlercode, leer = gestartet.
  // Beide laufen asynchron; das Ergebnis steht danach in status().update.
  virtual std::string checkUpdate() { return "unsupported"; }
  virtual std::string startUpdate() { return "unsupported"; }
};

struct ApiResponse {
  bool ok = true;
  std::string error;  // Fehlercode (siehe docs/ble-protocol.md)
  std::string body;   // JSON: data bei ok, sonst {"error":…,"issues":[…]}
  int httpStatus() const;
};

std::string statusJson(const DeviceStatus& s);

// op: getInfo, getConfig, setConfig, setTime, getStatus, redraw, exitSetup,
//     updateCheck, updateStart
// params: JSON-Objekt (bei setConfig das Config-Objekt, bei setTime {"epoch":…})
ApiResponse callApi(DeviceHooks& dev, const std::string& op, const std::string& paramsJson);

// BLE-RPC: {"id":…,"op":…, …} → {"id":…,"ok":…,…}
std::string handleRpc(DeviceHooks& dev, const std::string& request);

}  // namespace since
