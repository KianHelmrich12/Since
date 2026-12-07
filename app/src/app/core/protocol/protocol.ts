// SPDX-License-Identifier: GPL-3.0-or-later
// BLE-Protokoll Version 1. Verbindlich sind docs/ble-protocol.md und docs/update-protocol.md.

import { ApiConfig, ConfigPatch, ValidationIssue } from '../config/config';

export const PROTOCOL_VERSION = 1;

export const SERVICE_UUID = 'acdc0440-c5bd-4d15-815e-bced996cd9f9';
/** App → Gerät, Write mit Response */
export const RX_UUID = 'c45a9546-5845-44f9-899a-844c4eaba12d';
/** Gerät → App, Notify */
export const TX_UUID = 'b4bc784e-edea-420a-9637-108af3fab72a';

/** Die App fordert diese MTU an; ist die ausgehandelte kleiner, wird entsprechend gestückelt. */
export const REQUESTED_MTU = 247;
/** Höchstgröße einer Nachricht in Bytes (UTF-8-JSON). */
export const MAX_MESSAGE_BYTES = 4096;

export const FLAG_FIRST = 0x01;
export const FLAG_LAST = 0x02;

export interface DeviceInfo {
  proto: number;
  fw: string;
  name: string;
}

/** Zustände eines Firmware-Updates, docs/update-protocol.md */
export type UpdateState =
  'idle' | 'checking' | 'downloading' | 'verifying' | 'installing' | 'done' | 'failed';

/** In diesen Zuständen läuft etwas auf dem Gerät; die App fragt den Fortschritt ab. */
export const UPDATE_BUSY_STATES: readonly UpdateState[] = [
  'checking',
  'downloading',
  'verifying',
  'installing',
];

export function isUpdateBusy(state: UpdateState | undefined | null): boolean {
  return state != null && UPDATE_BUSY_STATES.includes(state);
}

/** Fehlercodes von updateCheck/updateStart und in `status.update.error`. */
export type UpdateErrorCode =
  | 'no_wifi'
  | 'network'
  | 'bad_manifest'
  | 'bad_signature'
  | 'wrong_product'
  | 'too_old'
  | 'up_to_date'
  | 'hash_mismatch'
  | 'size_mismatch'
  | 'flash_error'
  | 'low_battery'
  | 'temperature'
  | 'busy'
  | 'unsupported';

export const UPDATE_ERROR_CODES: readonly UpdateErrorCode[] = [
  'no_wifi',
  'network',
  'bad_manifest',
  'bad_signature',
  'wrong_product',
  'too_old',
  'up_to_date',
  'hash_mismatch',
  'size_mismatch',
  'flash_error',
  'low_battery',
  'temperature',
  'busy',
  'unsupported',
];

/** `status.update` */
export interface UpdateStatus {
  state: UpdateState;
  /** 0–100 */
  progress: number;
  /** neuere Version laut Manifest, null = aktuell bzw. noch nicht geprüft */
  available: string | null;
  notes: string;
  /** Fehlercode (UpdateErrorCode) bei state = failed, sonst leer */
  error: string;
  /** Unix-Sekunden UTC der letzten Prüfung, 0 = nie */
  lastCheck: number;
}

/** `status.diag` */
export interface DiagStatus {
  /** poweron | deepsleep | brownout | panic | watchdog | software | other */
  resetReason: string;
  bootCount: number;
  rolledBack: boolean;
  pendingVerify: boolean;
}

export interface DeviceStatus {
  fw: string;
  name: string;
  batteryMv: number;
  batteryPercent: number;
  /** null, wenn das Gerät den Ladezustand nicht ermitteln kann */
  charging: boolean | null;
  rtcOk: boolean;
  rtcLostPower: boolean;
  /** Unix-Sekunden UTC */
  nowUtc: number;
  /** 0 = noch nie synchronisiert */
  lastSync: number;
  setupRemainingS: number;
  /** fehlt bei Firmware vor dem Update-Protokoll */
  update?: UpdateStatus;
  /** fehlt bei Firmware vor dem Update-Protokoll */
  diag?: DiagStatus;
  /**
   * Temperatur des DS3231-Sensors im Gehäuse in °C (0,25 °C Auflösung), null ohne RTC.
   * Fehlt bei Firmware vor der Temperaturprüfung.
   */
  temperatureC?: number | null;
}

/** Temperaturgrenzen der Firmware (since_core/temperature.h, docs/ble-protocol.md) */
export const DISPLAY_MIN_C = 0;
export const DISPLAY_MAX_C = 50;
export const UPDATE_MIN_C = 0;
export const UPDATE_MAX_C = 45;

/** Parameter und Antwortdaten je `op`. */
export interface OpMap {
  getInfo: { params: undefined; result: DeviceInfo };
  getConfig: { params: undefined; result: ApiConfig };
  setConfig: { params: { data: ConfigPatch }; result: ApiConfig };
  setTime: { params: { epoch: number }; result: { epoch: number } };
  getStatus: { params: undefined; result: DeviceStatus };
  redraw: { params: undefined; result: Record<string, never> };
  exitSetup: { params: undefined; result: Record<string, never> };
  /** Kehrt sofort zurück; das Ergebnis steht danach in `status.update`. */
  updateCheck: { params: undefined; result: DeviceStatus };
  /** Kehrt sofort zurück; den Fortschritt liefert getStatus. */
  updateStart: { params: undefined; result: DeviceStatus };
}

export type Op = keyof OpMap;
export type OpParams<K extends Op> = OpMap[K]['params'];
export type OpResult<K extends Op> = OpMap[K]['result'];

export interface Request {
  id: number;
  op: string;
  [param: string]: unknown;
}

export interface Response {
  id: number;
  ok: boolean;
  data?: unknown;
  error?: string;
  issues?: ValidationIssue[];
}

/** Fehlercodes des Geräts plus die lokalen Fehler der App (timeout, disconnected, …). */
export type DeviceErrorCode =
  | 'bad_request'
  | 'unknown_op'
  | 'invalid_json'
  | 'wrong_type'
  | 'unsupported_version'
  | 'invalid'
  | 'too_large'
  | 'rtc_error'
  | UpdateErrorCode
  | 'timeout'
  | 'disconnected'
  | 'not_connected'
  | 'bad_response'
  | 'ble_unavailable';

export class DeviceError extends Error {
  constructor(
    readonly code: DeviceErrorCode | string,
    readonly issues: ValidationIssue[] = [],
    message?: string,
  ) {
    super(message ?? code);
    this.name = 'DeviceError';
  }
}
