import { Component, effect, inject, untracked } from '@angular/core';
import { Router, RouterLink, RouterLinkActive, RouterOutlet } from '@angular/router';
import {
  ZAppHeader,
  ZBadge,
  ZBrand,
  ZHeaderEnd,
  ZHeaderLink,
  ZSkipLink,
  ZToast,
  ZToastOutlet,
} from 'zenit-ui';

import { DeviceService } from './core/device.service';
import { AppUpdateService } from './core/update/app-update.service';
import { FirmwareUpdateService } from './core/update/firmware-update.service';

interface NavLink {
  route: string;
  name: string;
  needsDevice: boolean;
}

@Component({
  imports: [
    RouterOutlet,
    RouterLink,
    RouterLinkActive,
    ZAppHeader,
    ZBadge,
    ZBrand,
    ZHeaderEnd,
    ZHeaderLink,
    ZSkipLink,
    ZToastOutlet,
  ],
  selector: 'app-root',
  templateUrl: './app.html',
})
export class App {
  protected readonly device = inject(DeviceService);
  private readonly router = inject(Router);
  private readonly toast = inject(ZToast);
  private readonly firmware = inject(FirmwareUpdateService);
  private readonly appUpdate = inject(AppUpdateService);

  protected readonly links: readonly NavLink[] = [
    { route: '/geraet', name: 'Gerät', needsDevice: false },
    { route: '/einstellungen', name: 'Einstellungen', needsDevice: true },
    { route: '/uhrzeit', name: 'Uhrzeit', needsDevice: true },
    { route: '/status', name: 'Status', needsDevice: true },
  ];

  constructor() {
    // Bricht die Verbindung ab (Setup-Timeout, außer Reichweite), zurück zur Gerätesuche.
    effect(() => {
      if (!this.device.lostConnection()) return;
      // Nur lostConnection auslösen lassen; Toast und Update-Zustand nicht verfolgen.
      untracked(() => {
        if (this.firmware.restartExpected()) {
          // Nach einem installierten Update startet das Gerät neu; das ist kein Fehler.
          this.firmware.restartExpected.set(false);
          this.toast.success(
            'Das Gerät startet mit der neuen Firmware neu. Starte danach den Setup-Modus mit KEY0, um dich wieder zu verbinden.',
            { title: 'Update installiert', duration: 10000 },
          );
        } else {
          this.toast.warning(
            'Verbindung zum Gerät getrennt. Starte den Setup-Modus und verbinde neu.',
          );
        }
        void this.router.navigateByUrl('/geraet');
      });
    });
    void this.hinweisAufNeueApp();
  }

  /** Zeigt einmal je Start einen Hinweis, wenn es eine neuere App gibt. Offline: nichts. */
  private async hinweisAufNeueApp(): Promise<void> {
    const latest = await this.appUpdate.checkOnce();
    if (!latest) return;
    this.toast.info(
      `Version ${latest.versionName} steht als APK bereit. Installiert wird erst nach deiner Bestätigung.`,
      {
        title: 'Neue App-Version verfügbar',
        actionLabel: 'Herunterladen',
        action: () => this.appUpdate.openDownload(latest),
        duration: 0,
      },
    );
  }
}
