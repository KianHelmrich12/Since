// SPDX-License-Identifier: GPL-3.0-or-later
// Hinweis auf eine neuere App-Version (docs/update-protocol.md, Abschnitt "App-Version"):
// liest app/latest.json und vergleicht versionCode mit der installierten App. Die APK wird
// nie still installiert, die App zeigt nur einen Link. Offline oder bei Fehlern: nichts.

import { Injectable, InjectionToken, inject, signal } from '@angular/core';
import { App } from '@capacitor/app';
import { Capacitor } from '@capacitor/core';

import { version as PACKAGE_VERSION } from '../../../../package.json';
import { versionCode } from './version';

/** Adresse von latest.json; Forks überschreiben sie mit einem eigenen Provider. */
export const DEFAULT_APP_LATEST_URL = 'https://kianhelmrich12.github.io/Since/app/latest.json';

export const APP_LATEST_URL = new InjectionToken<string>('APP_LATEST_URL', {
  providedIn: 'root',
  factory: () => DEFAULT_APP_LATEST_URL,
});

/** Version der App laut package.json zur Build-Zeit (im Browser die einzige Quelle). */
export const BUILD_APP_VERSION: string = PACKAGE_VERSION;

export interface AppLatest {
  versionName: string;
  versionCode: number;
  apkUrl: string;
  sha256: string;
  notes: string;
}

export interface InstalledApp {
  versionName: string;
  versionCode: number | null;
}

/** Prüft latest.json; null, wenn ein Feld fehlt oder der Link nicht https ist. */
export function parseAppLatest(json: unknown): AppLatest | null {
  if (typeof json !== 'object' || json === null || Array.isArray(json)) return null;
  const o = json as Record<string, unknown>;
  const name = o['versionName'];
  const code = o['versionCode'];
  const url = o['apkUrl'];
  if (typeof name !== 'string' || typeof url !== 'string') return null;
  if (typeof code !== 'number' || !Number.isInteger(code) || code <= 0) return null;
  if (!/^https:\/\/[^\s]+$/.test(url)) return null;
  return {
    versionName: name,
    versionCode: code,
    apkUrl: url,
    sha256: typeof o['sha256'] === 'string' ? o['sha256'] : '',
    notes: typeof o['notes'] === 'string' ? o['notes'] : '',
  };
}

/** true, wenn latest.json eine neuere Version als die installierte nennt. */
export function isNewerApp(latest: AppLatest, installed: InstalledApp): boolean {
  const own = installed.versionCode ?? versionCode(installed.versionName);
  return own !== null && latest.versionCode > own;
}

/** Version der laufenden App: nativ vom App-Plugin, im Browser aus package.json. */
export async function installedApp(): Promise<InstalledApp> {
  if (Capacitor.isNativePlatform()) {
    const info = await App.getInfo();
    const build = Number.parseInt(info.build, 10);
    return {
      versionName: info.version,
      versionCode: Number.isInteger(build) && build > 0 ? build : versionCode(info.version),
    };
  }
  return { versionName: BUILD_APP_VERSION, versionCode: versionCode(BUILD_APP_VERSION) };
}

const FETCH_TIMEOUT_MS = 8000;

@Injectable({ providedIn: 'root' })
export class AppUpdateService {
  private readonly url = inject(APP_LATEST_URL);

  /** Neuere Version, falls eine gefunden wurde */
  readonly available = signal<AppLatest | null>(null);
  private checked = false;

  /** Für Tests ersetzbar */
  fetchFn: typeof fetch = (...a) => fetch(...a);
  installed: () => Promise<InstalledApp> = installedApp;

  /** Prüft einmal je App-Start. Wirft nie; liefert die neuere Version oder null. */
  async checkOnce(): Promise<AppLatest | null> {
    if (this.checked) return this.available();
    this.checked = true;
    return this.check();
  }

  async check(): Promise<AppLatest | null> {
    const abort = new AbortController();
    const timer = setTimeout(() => abort.abort(), FETCH_TIMEOUT_MS);
    try {
      const [res, own] = await Promise.all([
        this.fetchFn(this.url, { cache: 'no-store', signal: abort.signal }),
        this.installed(),
      ]);
      if (!res.ok) return null;
      const latest = parseAppLatest(await res.json());
      const newer = latest && isNewerApp(latest, own) ? latest : null;
      this.available.set(newer);
      return newer;
    } catch {
      return null; // offline, Zeitüberschreitung, kaputtes JSON: still bleiben
    } finally {
      clearTimeout(timer);
    }
  }

  /** Öffnet den Download im Browser des Systems; installiert wird von Hand. */
  openDownload(latest: AppLatest): void {
    if (Capacitor.isNativePlatform()) {
      // Capacitor öffnet Adressen außerhalb der App im Systembrowser.
      globalThis.location.href = latest.apkUrl;
    } else {
      globalThis.open?.(latest.apkUrl, '_blank', 'noopener');
    }
  }
}
