// SPDX-License-Identifier: GPL-3.0-or-later
// Firmware-Update über das Gerät (docs/update-protocol.md): updateCheck/updateStart auslösen
// und den Fortschritt per getStatus abfragen, solange das Gerät beschäftigt ist.

import { Injectable, InjectionToken, computed, effect, inject, signal } from '@angular/core';

import { DeviceService } from '../device.service';
import { errorMessage, updateErrorMessage } from '../messages';
import { DeviceError, DeviceStatus, isUpdateBusy } from '../protocol/protocol';

/** Abstand der getStatus-Abfragen während eines Updates in ms */
export const FIRMWARE_POLL_MS = new InjectionToken<number>('FIRMWARE_POLL_MS', {
  providedIn: 'root',
  factory: () => 1000,
});

export type UpdateAction = 'check' | 'install';

@Injectable({ providedIn: 'root' })
export class FirmwareUpdateService {
  private readonly device = inject(DeviceService);
  private readonly pollMs = inject(FIRMWARE_POLL_MS);
  private timer: ReturnType<typeof setTimeout> | undefined;

  /** `status.update`; null, solange kein Status gelesen ist oder die Firmware keinen meldet */
  readonly update = computed(() => this.device.status()?.update ?? null);
  readonly diag = computed(() => this.device.status()?.diag ?? null);

  /** Die Aktion, deren Anfrage gerade unterwegs ist */
  readonly pending = signal<UpdateAction | null>(null);
  /** true, solange die App den Fortschritt abfragt */
  readonly polling = signal(false);
  /** Das Gerät (oder der Emulator) kann keine Updates */
  readonly unsupported = signal(false);
  /** Fehler einer Anfrage (sofortige Ablehnung oder abgebrochene Abfrage) */
  private readonly requestError = signal('');
  /** Ein Update ist fertig; der folgende Verbindungsabbruch ist der Neustart */
  readonly restartExpected = signal(false);

  readonly busy = computed(() => this.pending() !== null || isUpdateBusy(this.update()?.state));

  /** Fehlertext für die Anzeige: Anfragefehler oder `update.error` bei state = failed */
  readonly error = computed(() => {
    const req = this.requestError();
    if (req) return req;
    const u = this.update();
    return u?.state === 'failed' ? updateErrorMessage(u.error) : '';
  });

  constructor() {
    effect(() => {
      // Verbindung weg: Abfrage beenden, Zustand des alten Geräts vergessen.
      if (!this.device.connected()) {
        this.stopPolling();
        this.unsupported.set(false);
        this.requestError.set('');
      }
    });
  }

  check(): Promise<void> {
    return this.run('check');
  }

  install(): Promise<void> {
    return this.run('install');
  }

  /** Beginnt die Abfrage, falls das Gerät gerade beschäftigt ist (z. B. beim Öffnen der Seite). */
  resume(status: DeviceStatus | null = this.device.status()): void {
    this.follow(status);
  }

  stopPolling(): void {
    clearTimeout(this.timer);
    this.timer = undefined;
    this.polling.set(false);
  }

  private async run(action: UpdateAction): Promise<void> {
    if (this.pending()) return;
    this.pending.set(action);
    this.requestError.set('');
    if (action === 'install') this.restartExpected.set(false);
    try {
      const s = await this.device.requestUpdate(action === 'check' ? 'updateCheck' : 'updateStart');
      this.unsupported.set(false);
      this.follow(s);
    } catch (err) {
      if (err instanceof DeviceError && (err.code === 'unsupported' || err.code === 'unknown_op')) {
        this.unsupported.set(true);
      } else {
        this.requestError.set(errorMessage(err));
      }
    } finally {
      this.pending.set(null);
    }
  }

  /** Wertet einen Status aus: weiter abfragen, fertig oder fehlgeschlagen. */
  private follow(status: DeviceStatus | null): void {
    const state = status?.update?.state;
    if (state === 'done') this.restartExpected.set(true);
    if (isUpdateBusy(state) && this.device.connected()) {
      this.polling.set(true);
      clearTimeout(this.timer);
      this.timer = setTimeout(() => void this.poll(), this.pollMs);
    } else {
      this.stopPolling();
    }
  }

  private async poll(): Promise<void> {
    this.timer = undefined;
    if (!this.device.connected()) {
      this.stopPolling();
      return;
    }
    try {
      this.follow(await this.device.loadStatus());
    } catch (err) {
      this.stopPolling();
      // Ein Abbruch nach "done" ist der erwartete Neustart, kein Fehler.
      if (this.device.connected()) this.requestError.set(errorMessage(err));
    }
  }
}
