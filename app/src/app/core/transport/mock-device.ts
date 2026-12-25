// SPDX-License-Identifier: GPL-3.0-or-later
// Simuliertes since-Gerät für Browser-Entwicklung und Tests. Verhält sich wie die Firmware
// laut docs/ble-protocol.md und docs/update-protocol.md: gleiche Ops, gleiche Fehlercodes,
// gleiche Config-Validierung. Firmware-Updates laufen nach der Uhr `now` ab, ohne eigene Timer:
// jeder getStatus rechnet den Zustand aus der seit dem Start vergangenen Zeit.

import { Config, ConfigStatus, applyJson, defaultConfig, toJson } from '../config/config';
import {
  DeviceInfo,
  DeviceStatus,
  DiagStatus,
  MAX_MESSAGE_BYTES,
  PROTOCOL_VERSION,
  UpdateErrorCode,
  UpdateState,
  UPDATE_MAX_C,
  UPDATE_MIN_C,
  UpdateStatus,
} from '../protocol/protocol';
import { compareSemver } from '../update/version';

export interface MockDeviceOptions {
  name?: string;
  fw?: string;
  config?: Config;
  /** Uhr für Tests; liefert Unix-Millisekunden. */
  now?: () => number;
  /** Abweichung der RTC vom Handy in Sekunden, bis setTime kommt. */
  rtcDriftS?: number;
  setupTimeoutS?: number;
  batteryPercent?: number;
  charging?: boolean | null;
  /** Temperatur am DS3231 in °C, null = keine RTC. Default 21,5 °C. */
  temperatureC?: number | null;
  /** Neuere Firmware im simulierten Manifest. Ohne gibt es nie ein Update. */
  update?: { version: string; notes?: string };
  /** Lässt Prüfung oder Installation mit diesem Code scheitern, in der passenden Phase. */
  updateError?: UpdateErrorCode;
  /** false: antwortet auf updateCheck/updateStart mit `unsupported`, wie der Emulator */
  updateSupported?: boolean;
  /** Dauer eines Update-Schritts in ms; ein Update dauert etwa 9,5 Schritte. */
  updateStepMs?: number;
}

/** Ablauf eines Updates in Schritten (Vielfache von updateStepMs). */
const CHECK_STEPS = 1.5;
const INSTALL_PHASES: readonly { state: UpdateState; steps: number }[] = [
  { state: 'checking', steps: 1 },
  { state: 'downloading', steps: 6 },
  { state: 'verifying', steps: 1 },
  { state: 'installing', steps: 1.5 },
];

/** In welcher Phase scheitert ein Update mit diesem Fehler? */
function failurePhase(code: UpdateErrorCode): UpdateState {
  switch (code) {
    case 'network':
      return 'downloading';
    case 'hash_mismatch':
    case 'size_mismatch':
      return 'verifying';
    case 'flash_error':
      return 'installing';
    default:
      return 'checking';
  }
}

interface UpdateJob {
  kind: 'check' | 'install';
  startedMs: number;
}

type Reply = Record<string, unknown>;

const STATUS_ERROR: Record<Exclude<ConfigStatus, 'ok'>, string> = {
  invalid_json: 'invalid_json',
  wrong_type: 'wrong_type',
  unsupported_version: 'unsupported_version',
  invalid: 'invalid',
};

export class MockDevice {
  readonly name: string;
  /** ändert sich nach einem installierten Update */
  fw: string;
  config: Config;
  /** true, sobald exitSetup kam */
  setupEnded = false;
  redrawRequested = false;
  batteryPercent: number;
  charging: boolean | null;
  temperatureC: number | null;
  updateOffer: { version: string; notes?: string } | undefined;
  updateError: UpdateErrorCode | undefined;
  readonly updateStepMs: number;
  diag: DiagStatus = {
    resetReason: 'deepsleep',
    bootCount: 12,
    rolledBack: false,
    pendingVerify: false,
  };
  /** true, sobald ein Update fertig ist und das Gerät neu startet (MockTransport trennt dann) */
  restartPending = false;

  private readonly updateSupported: boolean;
  private update: UpdateStatus = {
    state: 'idle',
    progress: 0,
    available: null,
    notes: '',
    error: '',
    lastCheck: 0,
  };
  private job: UpdateJob | undefined;

  private readonly now: () => number;
  private rtcOffsetS: number;
  private lastSync = 0;
  private lastActivityMs: number;
  private readonly setupTimeoutS: number;

  constructor(options: MockDeviceOptions = {}) {
    this.name = options.name ?? 'since-AB12';
    this.fw = options.fw ?? '1.0.0';
    this.config = options.config ?? defaultConfig();
    this.now = options.now ?? (() => Date.now());
    this.rtcOffsetS = options.rtcDriftS ?? -97;
    this.setupTimeoutS = options.setupTimeoutS ?? 600;
    this.lastActivityMs = this.now();
    this.batteryPercent = options.batteryPercent ?? 78;
    this.charging = options.charging === undefined ? false : options.charging;
    this.temperatureC = options.temperatureC === undefined ? 21.5 : options.temperatureC;
    this.updateOffer = options.update;
    this.updateError = options.updateError;
    this.updateSupported = options.updateSupported ?? true;
    this.updateStepMs = options.updateStepMs ?? 1000;
  }

  /** Dauer einer vollständigen Installation in ms */
  get installDurationMs(): number {
    return INSTALL_PHASES.reduce((sum, p) => sum + p.steps, 0) * this.updateStepMs;
  }

  get checkDurationMs(): number {
    return CHECK_STEPS * this.updateStepMs;
  }

  /** Simuliert den Neustart nach einem Update: neue Firmware, noch unbestätigt. */
  restart(): void {
    if (!this.restartPending) return;
    this.restartPending = false;
    this.fw = this.updateOffer?.version ?? this.fw;
    this.update = { ...this.update, state: 'idle', progress: 0, available: null, notes: '' };
    this.diag = {
      ...this.diag,
      resetReason: 'software',
      bootCount: this.diag.bootCount + 1,
      pendingVerify: true,
    };
  }

  private offeredVersion(): string | null {
    const offer = this.updateOffer;
    return offer && compareSemver(offer.version, this.fw) > 0 ? offer.version : null;
  }

  /** Zustand des Updates zum Zeitpunkt `now`. Schließt einen abgelaufenen Job ab. */
  updateStatus(): UpdateStatus {
    const job = this.job;
    if (!job) return { ...this.update };
    const elapsed = this.now() - job.startedMs;
    const step = this.updateStepMs;
    const error = this.updateError;
    const errorPhase = error ? failurePhase(error) : undefined;
    const nowS = Math.floor(this.now() / 1000);

    if (job.kind === 'check') {
      if (elapsed < CHECK_STEPS * step) return { ...this.update, state: 'checking', progress: 0 };
      this.job = undefined;
      if (error && errorPhase === 'checking') {
        this.update = { ...this.update, state: 'failed', progress: 0, error, lastCheck: nowS };
      } else {
        const available = this.offeredVersion();
        this.update = {
          state: 'idle',
          progress: 0,
          available,
          notes: available ? (this.updateOffer?.notes ?? '') : '',
          error: '',
          lastCheck: nowS,
        };
      }
      return { ...this.update };
    }

    let start = 0;
    for (const phase of INSTALL_PHASES) {
      const end = start + phase.steps * step;
      if (error && errorPhase === phase.state && elapsed >= start + (phase.steps * step) / 2) {
        this.job = undefined;
        this.update = { ...this.update, state: 'failed', error };
        return { ...this.update };
      }
      if (elapsed < end) {
        const progress =
          phase.state === 'downloading'
            ? Math.floor(((elapsed - start) / (end - start)) * 100)
            : phase.state === 'checking'
              ? 0
              : 100;
        if (phase.state !== 'checking' && this.update.available === null) {
          // updateStart ohne vorherige Prüfung: das Gerät hat das Manifest jetzt gelesen.
          this.update.available = this.offeredVersion();
          this.update.notes = this.updateOffer?.notes ?? '';
          this.update.lastCheck = nowS;
        }
        return { ...this.update, state: phase.state, progress, error: '' };
      }
      start = end;
    }
    this.job = undefined;
    this.update = { ...this.update, state: 'done', progress: 100, error: '' };
    this.restartPending = true;
    return { ...this.update };
  }

  private updateCheck(): string {
    if (!this.updateSupported) return 'unsupported';
    if (this.job) return 'busy';
    if (this.config.wifiSsid === '') return 'no_wifi';
    this.job = { kind: 'check', startedMs: this.now() };
    this.update = { ...this.update, state: 'checking', progress: 0, error: '' };
    return '';
  }

  private updateStart(): string {
    if (!this.updateSupported) return 'unsupported';
    if (this.job) return 'busy';
    if (this.config.wifiSsid === '') return 'no_wifi';
    if (this.batteryPercent < 40 && this.charging !== true) return 'low_battery';
    const t = this.temperatureC;
    if (t !== null && (t < UPDATE_MIN_C || t > UPDATE_MAX_C)) return 'temperature';
    const failsEarly = this.updateError && failurePhase(this.updateError) === 'checking';
    if (!failsEarly && this.offeredVersion() === null) return 'up_to_date';
    this.job = { kind: 'install', startedMs: this.now() };
    this.update = { ...this.update, state: 'checking', progress: 0, error: '' };
    return '';
  }

  info(): DeviceInfo {
    return { proto: PROTOCOL_VERSION, fw: this.fw, name: this.name };
  }

  status(): DeviceStatus {
    const nowMs = this.now();
    const elapsedS = Math.floor((nowMs - this.lastActivityMs) / 1000);
    return {
      fw: this.fw,
      name: this.name,
      batteryMv: 3300 + Math.round(this.batteryPercent * 8),
      batteryPercent: this.batteryPercent,
      charging: this.charging,
      rtcOk: true,
      rtcLostPower: false,
      nowUtc: Math.floor(nowMs / 1000) + this.rtcOffsetS,
      lastSync: this.lastSync,
      setupRemainingS: Math.max(0, this.setupTimeoutS - elapsedS),
      update: this.updateStatus(),
      diag: { ...this.diag },
      temperatureC: this.temperatureC,
    };
  }

  /** Verarbeitet eine vollständige Anfrage (UTF-8-JSON) und liefert die Antwort als Objekt. */
  handle(raw: Uint8Array | string): Reply {
    const text = typeof raw === 'string' ? raw : new TextDecoder().decode(raw);
    const size = typeof raw === 'string' ? new TextEncoder().encode(raw).length : raw.length;
    if (size > MAX_MESSAGE_BYTES) return { id: 0, ok: false, error: 'too_large' };

    let req: unknown;
    try {
      req = JSON.parse(text);
    } catch {
      return { id: 0, ok: false, error: 'bad_request' };
    }
    if (typeof req !== 'object' || req === null || Array.isArray(req)) {
      return { id: 0, ok: false, error: 'bad_request' };
    }
    const r = req as Record<string, unknown>;
    const id = r['id'];
    const op = r['op'];
    if (typeof id !== 'number' || !Number.isInteger(id) || typeof op !== 'string') {
      return { id: typeof id === 'number' ? id : 0, ok: false, error: 'bad_request' };
    }
    this.lastActivityMs = this.now();
    const ok = (data: unknown): Reply => ({ id, ok: true, data });
    const fail = (error: string, issues?: unknown): Reply =>
      issues ? { id, ok: false, error, issues } : { id, ok: false, error };

    switch (op) {
      case 'getInfo':
        return ok(this.info());
      case 'getConfig':
        return ok(toJson(this.config, false));
      case 'setConfig': {
        const result = applyJson(r['data'] ?? null, this.config);
        if (result.status !== 'ok') {
          const error = STATUS_ERROR[result.status];
          return error === 'invalid' ? fail(error, result.issues) : fail(error);
        }
        this.config = result.config!;
        return ok(toJson(this.config, false));
      }
      case 'setTime': {
        const epoch = r['epoch'];
        // Wie die Firmware (since_core/api.cpp): Ganzzahl ab 2024-01-01, vor 2100-01-01, sonst bad_request
        if (
          typeof epoch !== 'number' ||
          !Number.isInteger(epoch) ||
          epoch < 1704067200 ||
          epoch >= 4102444800
        ) {
          return fail('bad_request');
        }
        this.rtcOffsetS = epoch - Math.floor(this.now() / 1000);
        return ok({ epoch });
      }
      case 'getStatus':
        return ok(this.status());
      case 'redraw':
        this.redrawRequested = true;
        return ok({});
      case 'exitSetup':
        this.setupEnded = true;
        return ok({});
      case 'updateCheck':
      case 'updateStart': {
        const error = op === 'updateCheck' ? this.updateCheck() : this.updateStart();
        return error ? fail(error) : ok(this.status());
      }
      default:
        return fail('unknown_op');
    }
  }
}
