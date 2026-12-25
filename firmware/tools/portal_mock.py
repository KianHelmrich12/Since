# SPDX-License-Identifier: GPL-3.0-or-later
# Mini-Mock der Geräte-API für die Entwicklung der Portal-UI ohne Hardware.
#   python3 tools/portal_mock.py [port]   →  http://localhost:8080/
# Validiert nur grob; maßgeblich ist since_core (pio test -e native).
# Firmware-Update: simuliert Prüfen/Download/Neustart. MOCK_UPDATE=<fehlercode> (z. B.
# bad_signature, no_wifi, low_battery) lässt Prüfen bzw. Installieren damit scheitern,
# MOCK_UPDATE=none meldet „aktuell“.
import json
import os
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

WEB = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "web")
STATE = {
    "config": {
        "schemaVersion": 3, "name": "Mila", "occasion": "seit deiner Geburt",
        "event": "2023-03-12T08:15", "tz": "CET-1CEST,M3.5.0,M10.5.0/3", "layout": "standard",
        "showTime": False, "language": "de", "update": {"mode": "auto", "intervalMinutes": 60},
        "wifi": {"ssid": "", "passwordSet": False}, "ntp": False, "portalSecure": True,
        "autoUpdate": True,
    },
    "offset": 0,
    "fw": "0.9.0",
    "update": {"state": "idle", "progress": 0, "available": None, "notes": "", "error": "",
               "lastCheck": 0},
    "job": None,  # (art, Startzeit)
}
MOCK_UPDATE = os.environ.get("MOCK_UPDATE", "")
NEW_FW = "1.2.3"
INSTALL_ERRORS = ("low_battery", "temperature", "hash_mismatch", "size_mismatch", "flash_error", "network")


def update_status():
    """Schreitet den simulierten Update-Job anhand der Zeit fort (wie der OTA-Task)."""
    u, job = STATE["update"], STATE["job"]
    if not job:
        return u
    kind, t0 = job
    dt = time.time() - t0
    if kind == "check" and dt >= 1.5:
        STATE["job"] = None
        u["lastCheck"] = int(time.time()) + STATE["offset"]
        if MOCK_UPDATE and MOCK_UPDATE not in INSTALL_ERRORS and MOCK_UPDATE != "none":
            u.update(state="failed", error=MOCK_UPDATE, available=None, notes="")
        elif MOCK_UPDATE == "none" or STATE["fw"] == NEW_FW:
            u.update(state="idle", error="", available=None, notes="")
        else:
            u.update(state="idle", error="", available=NEW_FW,
                     notes="Fehlerbehebungen und schnellere Einrichtung")
    elif kind == "install":
        if dt < 1:
            u.update(state="checking", progress=0)
        elif STATE["fw"] == NEW_FW or MOCK_UPDATE == "none":
            STATE["job"] = None
            u.update(state="failed", error="up_to_date", available=None, notes="")
        elif MOCK_UPDATE in INSTALL_ERRORS and dt >= 3:
            STATE["job"] = None
            u.update(state="failed", error=MOCK_UPDATE)
        elif dt < 7:
            u.update(state="downloading", progress=min(99, int((dt - 1) / 6 * 99)))
        elif dt < 8:
            u.update(state="verifying", progress=99)
        elif dt < 9:
            u.update(state="installing", progress=99)
        elif dt < 12:
            u.update(state="done", progress=100)
        else:  # „Neustart“: neue Version läuft
            STATE["job"] = None
            STATE["fw"] = NEW_FW
            u.update(state="idle", progress=0, available=None, notes="", error="")
    return u
TYPES = {".html": "text/html; charset=utf-8", ".css": "text/css", ".js": "application/javascript"}


def validate(c):
    issues = []
    if not isinstance(c.get("language", "de"), str):
        issues.append({"field": "language", "code": "wrong_type"})
    elif c.get("language", "de") not in ("de", "en"):
        issues.append({"field": "language", "code": "invalid"})
    if len(c.get("name", "")) > 32:
        issues.append({"field": "name", "code": "too_long"})
    pw = c.get("wifi", {}).get("password")
    if pw is not None and pw != "" and not 8 <= len(pw) <= 63:
        issues.append({"field": "wifi.password", "code": "length"})
    if c.get("ntp") and not c.get("wifi", {}).get("ssid"):
        issues.append({"field": "ntp", "code": "requires_wifi"})
    u = c.get("update", {})
    if u.get("mode") == "interval" and not 10 <= int(u.get("intervalMinutes", 0)) <= 1440:
        issues.append({"field": "update.intervalMinutes", "code": "out_of_range"})
    return issues


class Handler(BaseHTTPRequestHandler):
    def _json(self, code, obj):
        body = json.dumps(obj).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _status(self):
        return {
            "fw": STATE["fw"], "name": "since-AB12", "batteryMv": 3912, "batteryPercent": 66,
            "charging": None, "rtcOk": True, "rtcLostPower": False,
            "nowUtc": int(time.time()) + STATE["offset"], "lastSync": 0, "setupRemainingS": 540,
            "temperatureC": 21.25,
            "update": dict(update_status()),
            "diag": {"resetReason": "poweron", "bootCount": 1, "rolledBack": False,
                     "pendingVerify": False},
        }

    def _update(self, kind):
        update_status()
        if STATE["job"] or STATE["update"]["state"] == "done":
            return self._json(409, {"error": "busy"})
        if kind == "install" and MOCK_UPDATE == "low_battery":
            STATE["update"].update(state="failed", error="low_battery", progress=0)
            return self._json(400, {"error": "low_battery"})
        if MOCK_UPDATE == "no_wifi":
            STATE["update"].update(state="failed", error="no_wifi", progress=0)
            return self._json(503, {"error": "no_wifi"})
        STATE["job"] = (kind, time.time())
        STATE["update"].update(state="checking", progress=0, error="")
        return self._json(200, self._status())

    def do_GET(self):
        if self.path == "/api/config":
            return self._json(200, STATE["config"])
        if self.path == "/api/status":
            return self._json(200, self._status())
        path = "/index.html" if self.path in ("/", "") else self.path.split("?")[0]
        f = os.path.join(WEB, os.path.basename(path))
        if not os.path.isfile(f):
            return self._json(404, {"error": "unknown_op"})
        data = open(f, "rb").read()
        self.send_response(200)
        self.send_header("Content-Type", TYPES.get(os.path.splitext(f)[1], "text/plain"))
        self.end_headers()
        self.wfile.write(data)

    def do_POST(self):
        n = int(self.headers.get("Content-Length", 0))
        raw = self.rfile.read(n)
        try:
            body = json.loads(raw or b"{}")
        except ValueError:
            return self._json(400, {"error": "invalid_json"})
        if self.path == "/api/config":
            merged = json.loads(json.dumps(STATE["config"]))
            for k, v in body.items():
                if isinstance(v, dict):
                    merged.setdefault(k, {}).update(v)
                else:
                    merged[k] = v
            issues = validate(merged)
            if issues:
                return self._json(400, {"error": "invalid", "issues": issues})
            pw = merged["wifi"].pop("password", None)
            if pw is not None:
                merged["wifi"]["passwordSet"] = pw != ""
            STATE["config"] = merged
            return self._json(200, merged)
        if self.path == "/api/time":
            STATE["offset"] = int(body.get("epoch", time.time())) - int(time.time())
            return self._json(200, {"epoch": body.get("epoch")})
        if self.path == "/api/update/check":
            return self._update("check")
        if self.path.startswith(("/api/factory-reset", "/api/ota", "/api/update/start")):
            # Wie das Gerät: Code vom Display nötig (im Mock: 123456)
            if self.headers.get("X-Setup-Code") != "123456":
                return self._json(403, {"error": "unauthorized"})
            if self.path == "/api/update/start":
                return self._update("install")
            return self._json(200, {})
        if self.path in ("/api/exit", "/api/redraw"):
            return self._json(200, {})
        return self._json(404, {"error": "unknown_op"})

    def log_message(self, *args):
        pass


if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
    print("Portal-Mock: http://localhost:%d/" % port)
    ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()
