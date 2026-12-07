# SPDX-License-Identifier: GPL-3.0-or-later
# Automatischer Test des Geräte-Emulators (läuft in der CI nach `pio run -e ee04`):
#  1. Alle Gerätefonts enthalten die nötigen Zeichen (Umlaute, ß, ·, », «, ASCII).
#  2. Durchlauf: Einschalten → Taste 1 → Config + Uhrzeit per API → Fertig → Display zeigt
#     den Namen; Zeitraffer bis zum Geburtstag; Taste 3; Knopfzelle raus.
#  3. Englische Anzeige (Config "language": "en"): Kopfzeile, Banner und Glyphen.
#  4. Boot-Wächter: status.diag, Absturz, Absturzschleife mit Pause, Update mit Bestätigung,
#     fehlerhaftes Update mit Rollback (gleiche Logik wie src/boot_guard.cpp).
#  4. Temperatur: bei −5 °C kein Neuzeichnen, stündlicher neuer Versuch, Hysterese bis 2 °C,
#     bei 20 °C wird gezeichnet; status.temperatureC (since_core/temperature.h).
#  5. Teil-Refresh: zwei Tage mit Uhrzeit-Anzeige (stündlich neu) → überwiegend Teil-Refreshes,
#     mindestens alle 24 h ein Voll-Refresh, nie veraltete Pixel außerhalb des Fensters.
import json
import os
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import emulator  # noqa: E402

REQUIRED = ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"
            ".,:;!?()-/+&'\"%»«·äöüÄÖÜß")

failures = []


def check(cond, msg):
    print(("ok    " if cond else "FAIL  ") + msg)
    if not cond:
        failures.append(msg)


def white_ratio(dev):
    buf = emulator.ctypes.string_at(dev.lib.emu_framebuffer(), dev.lib.emu_framebuffer_size())
    ones = sum(bin(b).count("1") for b in buf)
    return ones / (len(buf) * 8)


def boot_guard_checks(dev):
    frames = dev.frame
    count = dev.diag()["bootCount"]
    r = dev.crash()
    d = dev.diag()
    check(d["resetReason"] == "panic" and d["bootCount"] == count + 1 and r["drawn"]
          and dev.frame == frames + 1, "Absturz: Neustart mit Neuzeichnen, diag %s" % d)
    check(d["failStreak"] == 0 and not d["pendingVerify"], "abgeschlossener Zyklus beendet die Absturzserie")

    world = dev.world
    r = dev.crash(5)
    d = dev.diag()
    check(not r["drawn"] and d["failStreak"] == 3 and "Absturzschleife" in r["log"],
          "Absturzschleife: Pause nach dem 3. Absturz in Folge")
    check(abs(dev.next_wake - (world + 3600)) < 2, "Pause dauert 1 h")
    dev.advance(3600 + 5)
    d = dev.diag()
    check(d["resetReason"] == "deepsleep" and d["failStreak"] == 0,
          "nach der Pause neuer Versuch, Serie beendet: %s" % d)

    r = dev.install(False)
    d = dev.diag()
    check(r["drawn"] and d["slot"] == "app1" and not d["pendingVerify"] and not d["rolledBack"]
          and "bestätigt" in r["log"], "Update bestätigt sich nach dem ersten Zyklus: %s" % d)
    good = d["image"]

    count = d["bootCount"]
    r = dev.install(True)
    d = dev.diag()
    check(d["rolledBack"] and not d["pendingVerify"] and d["slot"] == "app1" and d["image"] == good,
          "fehlerhaftes Update: Rollback auf die Vorversion: %s" % d)
    check(r["log"].count("Absturz (fehlerhafte Firmware)") == 3 and "Rollback" in r["log"],
          "Rollback nach 3 unbestätigten Starts")
    check(d["bootCount"] == count + 5, "Startzähler zählt alle Starts (%d)" % (d["bootCount"] - count))
    check(r["drawn"], "Vorversion zeichnet nach dem Rollback")
    dev.advance(86400)
    d = dev.diag()
    check(d["rolledBack"] and d["resetReason"] == "deepsleep", "rolledBack bleibt bis zum nächsten Update")
    r = dev.install(False)
    check(not dev.diag()["rolledBack"], "nächstes Update löscht rolledBack")
    r = dev.wake("power_on")
    d = dev.diag()
    check(d["bootCount"] == 1 and d["resetReason"] == "poweron", "Stromverlust setzt den Startzähler zurück")


def temperature_checks(dev):
    dev.temperature = -5.0
    frames = dev.frame
    world = dev.world
    r = dev.wake("key1")  # Taste 2: Neuzeichnen erzwingen
    check(not r["drawn"] and r["temperatureBlocked"] and dev.frame == frames,
          "−5 °C: kein Neuzeichnen, altes Bild bleibt")
    check("Temperatur" in r["log"], "Protokoll nennt die Temperatur: " + r["log"])
    check(abs(dev.next_wake - (world + 3600)) < 2, "−5 °C: neuer Versuch in 1 h")
    dev.advance(3600 + 5)
    r = dev.awake_state
    check(not r["drawn"] and r["temperatureBlocked"] and dev.frame == frames
          and abs(dev.next_wake - (world + 7200)) < 2, "−5 °C: auch nach 1 h nicht gezeichnet, wieder 1 h")
    dev.temperature = 1.0
    dev.advance(3600)
    r = dev.awake_state
    check(not r["drawn"] and r["temperatureBlocked"] and dev.frame == frames,
          "1 °C: Hysterese hält die Sperre (erst ab 2 °C)")
    dev.temperature = 20.0
    dev.advance(3600)
    r = dev.awake_state
    check(r["drawn"] and not r["temperatureBlocked"] and dev.frame == frames + 1,
          "20 °C: zeichnet beim nächsten Aufwachen (vorgemerktes Neuzeichnen)")
    check(dev.next_wake - dev.world > 3600, "20 °C: wieder normaler Weckplan")
    shot(dev, "08-nach-frost")


def refresh_checks(so):
    """Teil-Refresh im Normalbetrieb (since::decideRefresh + render::layout wie auf dem Gerät)."""
    import datetime as dt
    state = os.path.join(tempfile.mkdtemp(), "nvs.json")
    dev = emulator.Device(so, state, speed=0)
    # 09:40 lokal (MEZ/MESZ egal): Einrichten vor dem ersten stündlichen Wechsel um :15
    now = dt.datetime.fromtimestamp(dev.world, dt.timezone.utc)
    dev.world = dt.datetime(now.year, now.month, now.day, 7, 40, tzinfo=dt.timezone.utc).timestamp() + 86400
    dev.wake("power_on")
    check(dev.refreshes[-1][1] == "full", "Einschalten: Voll-Refresh (%s)" % dev.refreshes[-1][2])
    dev.wake("key0")
    check(dev.refreshes[-1][1] == "full", "Setup-Screen: Voll-Refresh")
    resp = dev.api("setConfig", json.dumps({"name": "Mila", "occasion": "seit deiner Geburt",
                                             "event": "2023-03-12T08:15", "showTime": True}))
    check(resp["http"] == 200, "Config mit Uhrzeit-Anzeige gespeichert")
    dev.api("setTime", json.dumps({"epoch": int(dev.world)}))
    dev.api("exitSetup")
    dev.advance(5)
    check(dev.refreshes[-1][1] == "full", "nach dem Setup: Voll-Refresh (%s)" % dev.refreshes[-1][2])

    start = dev.world
    first = len(dev.refreshes)
    dev.advance(2 * 86400)
    rs = dev.refreshes[first:]
    day = [r for r in rs if r[0] < start + 86400]
    fulls = [r for r in day if r[1] == "full"]
    partials = [r for r in day if r[1] == "partial"]
    check(len(day) >= 23 and len(partials) >= 2 * len(fulls),
          "ein Tag Normalbetrieb: überwiegend Teil-Refreshes (%d Teil, %d voll)" % (len(partials), len(fulls)))
    times = [start] + [r[0] for r in rs if r[1] == "full"] + [dev.world]
    gap = max(b - a for a, b in zip(times, times[1:]))
    check(gap <= 86400, "mindestens alle 24 h ein Voll-Refresh (größte Lücke %.1f h)" % (gap / 3600))
    reasons = sorted({r[2] for r in rs if r[1] == "full"})
    check("nightly" in reasons, "täglicher Voll-Refresh bevorzugt nach 02:00 (Gründe: %s)" % ", ".join(reasons))
    run = longest = 0
    for r in rs:
        run = run + 1 if r[1] == "partial" else 0
        longest = max(longest, run)
    check(longest <= 12, "höchstens 12 Teil-Refreshes in Folge (%d)" % longest)
    rects = [r[3] for r in rs if r[1] == "partial"]
    check(all(x % 8 == 0 and w % 8 == 0 and 0 < w and 0 < h and y + h <= 480 and x + w <= 800
              for x, y, w, h in rects), "Teilfenster auf das 8-px-Raster ausgerichtet")
    check(max(w * h for x, y, w, h in rects) < 800 * 480 // 2,
          "Teilfenster deckt nur geänderte Zeilen ab (größtes %d px²)" % max(w * h for x, y, w, h in rects))
    check(dev.refresh_stats.get("mismatches") == 0,
          "keine veralteten Pixel außerhalb der Teilfenster (%s)" % dev.refresh_stats)
    shot(dev, "09-teil-refresh")
    r = dev.wake("key1")
    check(dev.refreshes[-1][1] == "full" and dev.refreshes[-1][2] == "forced", "Taste 2: Voll-Refresh")


SHOT_DIR = os.environ.get("EMU_SCREENSHOT_DIR")


def shot(dev, name):
    """Speichert das aktuelle Display (echtes Firmware-Rendering) für den Review in der CI."""
    if not SHOT_DIR or not dev.png:
        return
    os.makedirs(SHOT_DIR, exist_ok=True)
    with open(os.path.join(SHOT_DIR, name + ".png"), "wb") as f:
        f.write(dev.png)


def english_checks(dev):
    """Gleicher Ablauf mit englischer Anzeige: Sprache per Portal-API, echtes Rendering."""
    r = dev.wake("key0")
    check(r["setup"], "Taste 1 startet den Setup-Modus (englische Anzeige)")
    check(r["screen"]["title"] == "Einrichtung", "Setup-Bildschirm bis zum Speichern deutsch")
    resp = dev.api("setConfig", json.dumps({"language": "fr"}))
    check(resp["http"] == 400 and "language" in resp["body"], "unbekannte Sprache wird abgelehnt")
    # Ereignis rund 3 Jahre, 2 Monate und 14 Tage zurück: alle drei Einheiten sichtbar
    import datetime as dt
    today = dt.datetime.fromtimestamp(dev.world, dt.timezone.utc).date()
    month = today.month - 2
    year = today.year - 3 - (1 if month < 1 else 0)
    month = month + 12 if month < 1 else month
    event = dt.date(year, month, min(today.day, 28)) - dt.timedelta(days=14)
    resp = dev.api("setConfig", json.dumps({"language": "en", "layout": "standard",
                                             "occasion": "since you were born",
                                             "event": event.isoformat() + "T08:15"}))
    check(resp["http"] == 200 and json.loads(resp["body"])["language"] == "en",
          "Sprache Englisch per Portal-API gespeichert")
    dev.api("setTime", json.dumps({"epoch": int(dev.world)}))
    dev.api("exitSetup")
    dev.advance(5)
    s = dev.awake_state["screen"]
    check(s["kind"] in ("standard", "milestone"), "englische Anzeige im Standard-Layout: " + s["kind"])
    check("years" in s["headline"] and "·" in s["headline"],
          "englische Kopfzeile mit „years“ und Trennpunkten: " + s["headline"])
    check(s["line1"].startswith("since ") and event.strftime("%b") in s["line1"],
          "englische Datumszeile: " + s["line1"])
    check("days" in s["line2"] and "weeks" in s["line2"], "englische Gesamttage: " + s["line2"])
    texts = "".join(s.get(k, "") for k in ("title", "subtitle", "headline", "line1", "line2", "banner"))
    missing = dev.lib.emu_missing_glyphs(texts.encode()).decode()
    check(missing == "", "Fonts enthalten alle Zeichen der englischen Anzeige"
          + ("" if not missing else ":\n" + missing))
    ratio = white_ratio(dev)
    check(0.80 < ratio < 0.995, "englisches Bild enthält Text (Weißanteil %.3f)" % ratio)
    shot(dev, "07-english")
    # zurück auf Deutsch für die folgenden Prüfungen
    dev.wake("key0")
    resp = dev.api("setConfig", json.dumps({"language": "de"}))
    check(resp["http"] == 200, "Sprache zurück auf Deutsch")
    dev.api("exitSetup")
    dev.advance(5)
    check("Jahre" in dev.awake_state["screen"]["headline"],
          "deutsche Kopfzeile: " + dev.awake_state["screen"]["headline"])


def main():
    so = emulator.build()
    state = os.path.join(tempfile.mkdtemp(), "nvs.json")
    dev = emulator.Device(so, state, speed=0)
    dev.lib.emu_missing_glyphs.argtypes = [emulator.ctypes.c_char_p]
    dev.lib.emu_missing_glyphs.restype = emulator.ctypes.c_char_p

    missing = dev.lib.emu_missing_glyphs(REQUIRED.encode()).decode()
    check(missing == "", "Fonts enthalten alle Pflichtzeichen" + ("" if not missing else ":\n" + missing))

    check(dev.awake_state["screen"]["kind"] == "welcome", "Einschalten zeigt den Willkommens-Screen")
    shot(dev, "01-willkommen")
    d = dev.diag()
    check(d["resetReason"] == "poweron" and d["bootCount"] == 1 and not d["pendingVerify"]
          and not d["rolledBack"], "diag nach dem Einschalten: %s" % d)
    r = dev.wake("key0")
    check(r["setup"] and r["screen"]["kind"] == "setup", "Taste 1 startet den Setup-Modus")
    shot(dev, "02-einrichtung")
    info = json.loads(dev.lib.emu_setup_info())

    resp = dev.api("setConfig", json.dumps({"name": "Jörg", "occasion": "seit deiner Geburt",
                                             "event": "2023-03-12T08:15"}))
    check(resp["http"] == 200, "Config per Portal-API gespeichert")
    resp = dev.api("setConfig", json.dumps({"wifi": {"ssid": "x", "password": "kurz"}}))
    check(resp["http"] == 400 and "wifi.password" in resp["body"], "ungültige Config wird abgelehnt")
    resp = dev.api("setTime", json.dumps({"epoch": int(dev.world)}))
    check(resp["http"] == 200, "Uhrzeit gesetzt")
    rpc = json.loads(dev.rpc(json.dumps({"id": 1, "op": "getInfo"})))
    check(rpc["ok"] and rpc["data"]["proto"] == 1, "BLE-RPC antwortet")
    check(dev.api("factoryReset", "{}", "000000")["http"] == 403, "Werksreset ohne Code verweigert")
    st = json.loads(dev.api("getStatus")["body"])
    check(st["diag"]["resetReason"] == "deepsleep" and st["diag"]["bootCount"] == 2,
          "status.diag über die API: %s" % st["diag"])
    check(st.get("temperatureC") == 20, "status.temperatureC über die API: %s" % st.get("temperatureC"))
    dev.temperature = None
    st = json.loads(dev.api("getStatus")["body"])
    check("temperatureC" in st and st["temperatureC"] is None, "ohne Messwert: temperatureC = null")
    dev.temperature = 20.0
    resp = dev.api("updateCheck", "{}")
    check(resp["http"] != 200 and "unsupported" in resp["body"], "updateCheck im Emulator: unsupported")
    dev.api("exitSetup")
    dev.advance(5)
    s = dev.awake_state
    check(not s["setup"] and s["screen"]["title"] == "Jörg", "Nach „Fertig“ zeigt das Display den Namen")
    check("·" in s["screen"]["headline"], "Kopfzeile enthält Trennpunkte: " + s["screen"]["headline"])
    shot(dev, "03-standard")
    ratio = white_ratio(dev)
    check(0.80 < ratio < 0.995, "Bild enthält Text (Weißanteil %.3f)" % ratio)

    # Zeitraffer bis zum nächsten 12.03. 10:00 MEZ → Geburtstags-Banner
    import datetime as dt
    now = dt.datetime.fromtimestamp(dev.world, dt.timezone.utc)
    year = now.year if (now.month, now.day) < (3, 12) else now.year + 1
    target = dt.datetime(year, 3, 12, 9, 0, tzinfo=dt.timezone.utc).timestamp()
    frames = dev.frame
    dev.advance(target - dev.world)
    s = dev.awake_state
    check("Geburtstag" in s["screen"]["banner"], "Geburtstags-Banner am 12.03.: " + s["screen"]["banner"])
    shot(dev, "04-geburtstag")
    days = (target - now.timestamp()) / 86400
    check(dev.frame - frames <= days * 2 + 3, "höchstens ~1–2 Neuzeichnungen pro Tag (%d in %.0f Tagen)"
          % (dev.frame - frames, days))

    r = dev.wake("key2")
    check(r["screen"]["kind"] == "minimal", "Taste 3 wechselt auf Minimal")
    shot(dev, "05-minimal")
    dev.lib.emu_rtc_lose_power()
    r = dev.wake("power_on")
    check(r["screen"]["kind"] == "settime", "Knopfzelle raus → „Uhrzeit einstellen“")
    shot(dev, "06-uhrzeit-einstellen")

    english_checks(dev)
    boot_guard_checks(dev)
    temperature_checks(dev)
    check(dev.refresh_stats.get("mismatches") == 0,
          "Durchlauf: keine veralteten Pixel nach Teil-Refreshes (%s)" % dev.refresh_stats)

    refresh_checks(so)

    print("\n%d Fehler" % len(failures))
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
