// SPDX-License-Identifier: GPL-3.0-or-later
#include "cycle.h"

#include "schedule.h"
#include "tz.h"

namespace since {
namespace {

// Temperatur außerhalb des Display-Bereichs: nicht zeichnen, das alte Bild bleibt stehen.
// Ein erzwungenes Neuzeichnen geht nicht verloren: Fingerprint 0 erzwingt es beim ersten
// Zyklus im erlaubten Bereich. Stündlich erneut prüfen.
void applyTemperatureBlock(const CycleInputs& in, CycleResult* r) {
  r->draw = false;
  r->fingerprint = in.forceRedraw ? 0 : in.lastFingerprint;
  const Epoch retry = in.nowUtc + kDisplayTempRetryS;
  if (r->nextWakeUtc > retry) r->nextWakeUtc = retry;
}

}  // namespace

CycleResult runCycle(const CycleInputs& in) {
  CycleResult r;
  // Akku in der Kälte korrigiert (temperature.h), sonst unverändert
  const int batteryMv = batteryCompensatedMv(in.batteryMv, in.temperature);
  r.level = in.brownout ? BatteryLevel::kCritical : batteryLevel(batteryMv, in.previousLevel);
  const bool critical = r.level == BatteryLevel::kCritical;
  const bool lostPower = in.rtcLostPower || in.nowUtc == 0;

  r.fingerprint = in.lastFingerprint;
  // Bei Brownout nicht zeichnen: das Panel würde den Akku weiter belasten.
  if (!in.brownout) {
    ScreenInputs si;
    si.config = in.config;
    si.nowUtc = in.nowUtc;
    si.batteryMv = batteryMv;
    si.battery = r.level;
    si.rtcLostPower = lostPower;
    r.model = buildScreen(si);
    const uint32_t fp = screenFingerprint(r.model);
    r.draw = in.forceRedraw || fp != in.lastFingerprint;
    if (r.draw) r.fingerprint = fp;
  }

  // --- Teil-Refresh (refresh.h): FULL oder PARTIAL? ---------------------------------------
  r.refreshState = in.refresh;
  if (r.draw) {
    TimeZone tz;
    if (!TimeZone::parse(in.config.tz, &tz)) tz = TimeZone::utc();
    const DateTime local = tz.toLocal(in.nowUtc);
    RefreshInputs ri;
    ri.state = in.refresh;
    ri.next = r.model;
    ri.nowUtc = in.nowUtc;
    ri.localSecondOfDay = local.hour * 3600 + local.minute * 60 + local.second;
    ri.battery = r.level;
    ri.force = in.forceRedraw;
    ri.allowPartial = partialRefreshAllowed(in.temperature);  // Kälte: nur Voll-Refresh
    ri.layout = in.layout;
    r.refresh = decideRefresh(ri);
    r.refreshState = afterRefresh(in.refresh, r.model, r.refresh.mode, in.nowUtc);
  }
  // --- Ende Teil-Refresh

  // Ohne gültige Uhrzeit kein sinnvoller Alarm: nur Tasten bzw. täglicher Timer.
  r.nextWakeUtc = lostPower ? in.nowUtc + kMaxSleepS : nextWakeUtc(in.config, in.nowUtc, critical);

  // --- Temperatur: Display nur im Betriebsbereich ansteuern (temperature.h)
  r.temperatureBlocked = displayTemperatureBlocked(in.temperature, in.temperatureBlocked);
  if (r.temperatureBlocked) applyTemperatureBlock(in, &r);
  // --- Ende Temperatur
  return r;
}

}  // namespace since
