import { Component, computed, inject, signal } from '@angular/core';
import { Router } from '@angular/router';
import {
  ZAlert,
  ZBadge,
  ZButton,
  ZDialog,
  ZDisclosure,
  ZPageHeader,
  ZPanel,
  ZSpecItem,
  ZSpecList,
  ZToast,
} from 'zenit-ui';

import { DEFAULT_TZ } from '../core/config/tz';
import { DeviceService } from '../core/device.service';
import { NBSP, formatDuration, formatEpochInTz, formatPercent, formatVolt } from '../core/format';
import { UPDATE_STATE_TEXT, errorMessage, resetReasonText } from '../core/messages';
import {
  DISPLAY_MAX_C,
  DISPLAY_MIN_C,
  UPDATE_MAX_C,
  UPDATE_MIN_C,
} from '../core/protocol/protocol';
import { FirmwareUpdateService } from '../core/update/firmware-update.service';

/** Mindestladung für ein Update laut docs/update-protocol.md */
const MIN_UPDATE_BATTERY = 40;

const CELSIUS = new Intl.NumberFormat('de-DE', { maximumFractionDigits: 2 });

/** 21.25 → "21,25 °C", -5 → "−5 °C" */
export function formatCelsius(c: number): string {
  return `${CELSIUS.format(c).replace('-', '−')}${NBSP}°C`;
}

/** Zustand des Displays nach der Temperatur (ohne Hysterese, die kennt nur das Gerät). */
export function displayTemperature(c: number | null | undefined): 'cold' | 'hot' | 'ok' | null {
  if (c === null || c === undefined) return null;
  if (c < DISPLAY_MIN_C) return 'cold';
  if (c > DISPLAY_MAX_C) return 'hot';
  return 'ok';
}

@Component({
  selector: 'app-status-page',
  imports: [ZAlert, ZBadge, ZButton, ZDisclosure, ZPageHeader, ZPanel, ZSpecList],
  host: { class: 'z-stack' },
  templateUrl: './status-page.html',
})
export class StatusPage {
  protected readonly device = inject(DeviceService);
  private readonly toast = inject(ZToast);
  private readonly dialog = inject(ZDialog);
  private readonly router = inject(Router);
  protected readonly firmware = inject(FirmwareUpdateService);

  protected readonly loading = signal(false);
  protected readonly ending = signal(false);
  protected readonly error = signal('');

  protected readonly items = computed<ZSpecItem[]>(() => {
    const s = this.device.status();
    if (!s) return [];
    const tz = this.device.config()?.tz ?? DEFAULT_TZ;
    const charging = s.charging === null ? 'unbekannt' : s.charging ? 'ja' : 'nein';
    return [
      { term: 'Name', value: s.name, mono: true },
      {
        term: 'Akku',
        value: formatPercent(s.batteryPercent),
        note: formatVolt(s.batteryMv),
        mono: true,
      },
      { term: 'Lädt', value: charging },
      { term: 'RTC', value: s.rtcOk ? 'erreichbar' : 'nicht erreichbar' },
      { term: 'RTC-Stromausfall', value: s.rtcLostPower ? 'ja, Uhrzeit neu stellen' : 'nein' },
      ...this.temperatureItems(),
      { term: 'Gerätezeit', value: formatEpochInTz(s.nowUtc, tz), mono: true },
      {
        term: 'Letzte Synchronisierung',
        value: s.lastSync === 0 ? 'noch nie' : formatEpochInTz(s.lastSync, tz),
        mono: s.lastSync !== 0,
      },
      { term: 'Setup endet in', value: formatDuration(s.setupRemainingS), mono: true },
    ];
  });

  /** cold/hot: das Display zeichnet gerade nicht, das alte Bild bleibt stehen */
  protected readonly displayTemp = computed(() =>
    displayTemperature(this.device.status()?.temperatureC),
  );

  protected readonly stateText = UPDATE_STATE_TEXT;

  private temperatureItems(): ZSpecItem[] {
    const t = this.device.status()?.temperatureC;
    if (t === undefined) return []; // Firmware ohne Temperaturprüfung
    if (t === null)
      return [{ term: 'Temperatur', value: 'unbekannt', note: 'RTC antwortet nicht' }];
    let note = 'Sensor der Uhr (DS3231) im Gehäuse';
    if (t < DISPLAY_MIN_C || t > DISPLAY_MAX_C) {
      note = `Display pausiert außerhalb ${DISPLAY_MIN_C} bis ${DISPLAY_MAX_C}${NBSP}°C`;
    } else if (t < UPDATE_MIN_C || t > UPDATE_MAX_C) {
      note = `Updates nur bei ${UPDATE_MIN_C} bis ${UPDATE_MAX_C}${NBSP}°C`;
    }
    return [{ term: 'Temperatur', value: formatCelsius(t), note, mono: true }];
  }

  /** Die Firmware meldet keinen Update-Status oder lehnt Updates ab */
  protected readonly updatesUnsupported = computed(
    () =>
      this.firmware.unsupported() ||
      (this.device.status() !== null && this.device.status()?.update === undefined),
  );

  protected readonly firmwareItems = computed<ZSpecItem[]>(() => {
    const s = this.device.status();
    const u = this.firmware.update();
    if (!s) return [];
    const tz = this.device.config()?.tz ?? DEFAULT_TZ;
    const items: ZSpecItem[] = [{ term: 'Installiert', value: s.fw, mono: true }];
    if (!u || this.updatesUnsupported()) return items;
    let verfuegbar: ZSpecItem;
    if (u.available) verfuegbar = { term: 'Verfügbar', value: u.available, mono: true };
    else if (u.lastCheck === 0) verfuegbar = { term: 'Verfügbar', value: 'noch nicht gesucht' };
    else verfuegbar = { term: 'Verfügbar', value: 'keine neuere Version' };
    items.push(verfuegbar, { term: 'Zustand', value: UPDATE_STATE_TEXT[u.state] ?? u.state });
    items.push({
      term: 'Zuletzt gesucht',
      value: u.lastCheck === 0 ? 'noch nie' : formatEpochInTz(u.lastCheck, tz),
      mono: u.lastCheck !== 0,
    });
    return items;
  });

  protected readonly diagItems = computed<ZSpecItem[]>(() => {
    const d = this.firmware.diag();
    if (!d) return [];
    return [
      { term: 'Letzter Neustart', value: resetReasonText(d.resetReason), note: d.resetReason },
      { term: 'Starts', value: String(d.bootCount), note: 'seit dem letzten Stromverlust' },
      {
        term: 'Zurückgesetzt',
        value: d.rolledBack ? 'ja, letztes Update zurückgenommen' : 'nein',
      },
      {
        term: 'Unbestätigt',
        value: d.pendingVerify ? 'ja, neue Firmware wartet auf den ersten Zyklus' : 'nein',
      },
    ];
  });

  protected readonly diagSummary = computed(() => {
    const d = this.firmware.diag();
    if (!d) return '';
    const parts = [resetReasonText(d.resetReason), `${d.bootCount} Starts`];
    if (d.rolledBack) parts.push('Update zurückgenommen');
    if (d.pendingVerify) parts.push('unbestätigt');
    return parts.join(', ');
  });

  /** Fortschritt 0–100 für den Balken, null = kein Balken */
  protected readonly progress = computed(() => {
    const u = this.firmware.update();
    if (!u) return null;
    if (u.state === 'downloading') return Math.max(0, Math.min(100, Math.round(u.progress)));
    if (u.state === 'verifying' || u.state === 'installing') return 100;
    if (u.state === 'checking') return 0;
    return null;
  });

  constructor() {
    void this.refresh();
  }

  protected async refresh(): Promise<void> {
    this.loading.set(true);
    this.error.set('');
    try {
      this.firmware.resume(await this.device.loadStatus());
    } catch (err) {
      this.error.set(errorMessage(err));
    } finally {
      this.loading.set(false);
    }
  }

  protected async neuZeichnen(): Promise<void> {
    try {
      await this.device.redraw();
      this.toast.info('Das Display zeichnet neu, sobald du das Setup beendest.');
    } catch (err) {
      this.error.set(errorMessage(err));
    }
  }

  protected nachUpdatesSuchen(): void {
    void this.firmware.check();
  }

  protected updateInstallieren(): void {
    const s = this.device.status();
    const version = this.firmware.update()?.available ?? 'die neue Version';
    const akku = s
      ? ` Der Akku steht gerade bei ${formatPercent(s.batteryPercent)}${s.charging ? ' und lädt' : ''}.`
      : '';
    this.dialog
      .confirm({
        title: `Update auf ${version} installieren?`,
        body:
          'Das Gerät lädt die Firmware über sein WLAN herunter, prüft sie und startet danach neu. ' +
          `Dafür braucht es ein eingerichtetes WLAN mit Internet, mindestens ${formatPercent(MIN_UPDATE_BATTERY)} Akku oder angeschlossenes USB ` +
          `und eine Temperatur von ${UPDATE_MIN_C} bis ${UPDATE_MAX_C}${NBSP}°C.` +
          akku +
          ' Beim Neustart bricht die Bluetooth-Verbindung ab. Schlägt das Update fehl, läuft die bisherige Firmware weiter.',
        confirmLabel: 'Update installieren',
        cancelLabel: 'Abbrechen',
      })
      .subscribe((ok) => {
        if (ok) void this.firmware.install();
      });
  }

  protected setupBeenden(): void {
    this.dialog
      .confirm({
        title: 'Setup beenden?',
        body: 'Das Gerät schaltet Bluetooth und Hotspot aus und zeichnet das Display neu. Für weitere Änderungen startest du den Setup-Modus wieder mit KEY0.',
        confirmLabel: 'Setup beenden',
        cancelLabel: 'Abbrechen',
      })
      .subscribe((ok) => {
        if (ok) void this.beenden();
      });
  }

  private async beenden(): Promise<void> {
    this.ending.set(true);
    try {
      await this.device.exitSetup();
      this.toast.success('Setup beendet. Das Display zeichnet jetzt neu.');
      await this.router.navigateByUrl('/geraet');
    } catch (err) {
      this.error.set(errorMessage(err));
    } finally {
      this.ending.set(false);
    }
  }
}
