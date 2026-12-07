// SPDX-License-Identifier: GPL-3.0-or-later
// Deutsche Texte für Validierungs- und Fehlercodes aus docs/ble-protocol.md und
// docs/update-protocol.md.

import {
  MAX_INTERVAL_MINUTES,
  MAX_NAME_CHARS,
  MAX_OCCASION_CHARS,
  MAX_PASSWORD_BYTES,
  MAX_SSID_BYTES,
  MAX_TZ_BYTES,
  MIN_INTERVAL_MINUTES,
  MIN_PASSWORD_BYTES,
  ValidationIssue,
} from './config/config';
import { DeviceError, UpdateErrorCode, UpdateState } from './protocol/protocol';

const ISSUE_TEXT: Record<string, string> = {
  'name:too_long': `Der Name hat mehr als ${MAX_NAME_CHARS} Zeichen. Kürze ihn.`,
  'name:invalid_utf8': 'Der Name enthält ungültige Zeichen. Gib ihn neu ein.',
  'name:unsupported_char':
    'Das Display kann nicht alle Zeichen darstellen (erlaubt: Buchstaben mit Umlauten, ß, Ziffern, Satzzeichen).',
  'occasion:too_long': `Der Anlass hat mehr als ${MAX_OCCASION_CHARS} Zeichen. Kürze ihn.`,
  'occasion:invalid_utf8': 'Der Anlass enthält ungültige Zeichen. Gib ihn neu ein.',
  'occasion:unsupported_char': 'Das Display kann nicht alle Zeichen des Anlasses darstellen.',
  'event:invalid': 'Dieses Datum gibt es nicht. Prüfe Tag, Monat und Uhrzeit (Jahr 1900 bis 2999).',
  'tz:too_long': `Die Zeitzone ist länger als ${MAX_TZ_BYTES} Bytes. Wähle eine Vorgabe.`,
  'tz:invalid': 'Das ist keine gültige POSIX-Zeitzone. Beispiel: CET-1CEST,M3.5.0,M10.5.0/3.',
  'layout:invalid': 'Dieses Layout kennt das Gerät nicht. Wähle Standard oder Minimal.',
  'language:invalid': 'Diese Sprache kennt das Gerät nicht. Wähle Deutsch oder English.',
  'update.mode:invalid': 'Diesen Aktualisierungsmodus kennt das Gerät nicht.',
  'update.intervalMinutes:out_of_range': `Das Intervall muss zwischen ${MIN_INTERVAL_MINUTES} und ${MAX_INTERVAL_MINUTES} Minuten liegen.`,
  'wifi.ssid:too_long': `Die SSID ist länger als ${MAX_SSID_BYTES} Bytes. Prüfe den Netzwerknamen.`,
  'wifi.password:length': `Das Passwort braucht ${MIN_PASSWORD_BYTES} bis ${MAX_PASSWORD_BYTES} Zeichen. Leer lassen, um es nicht zu ändern.`,
  'ntp:requires_wifi': 'NTP braucht ein WLAN. Trage zuerst die SSID ein.',
  'schemaVersion:unsupported':
    'Das Gerät kennt diese Config-Version nicht. Bring App und Firmware auf denselben Stand.',
};

const CODE_TEXT: Record<string, string> = {
  too_long: 'Der Wert ist zu lang.',
  invalid: 'Der Wert ist ungültig.',
  invalid_utf8: 'Der Wert enthält ungültige Zeichen.',
  unsupported_char: 'Diese Zeichen kann das Display nicht darstellen.',
  out_of_range: 'Der Wert liegt außerhalb des erlaubten Bereichs.',
  length: 'Die Länge passt nicht.',
  requires_wifi: 'Dafür braucht das Gerät ein WLAN.',
  wrong_type:
    'Das Gerät erwartet hier einen anderen Datentyp. Bring App und Firmware auf denselben Stand.',
  unsupported: 'Das Gerät unterstützt diesen Wert nicht.',
};

export function issueMessage(issue: ValidationIssue): string {
  return (
    ISSUE_TEXT[`${issue.field}:${issue.code}`] ??
    CODE_TEXT[issue.code] ??
    `Ungültiger Wert (${issue.code}).`
  );
}

/** Fehler von updateCheck/updateStart und aus `status.update.error`. */
export const UPDATE_ERROR_TEXT: Record<UpdateErrorCode, string> = {
  no_wifi:
    'Das Gerät hat kein WLAN. Trage unter „Einstellungen“ ein WLAN ein und prüfe, ob es in Reichweite ist.',
  network:
    'Der Download ist fehlgeschlagen. Prüfe die Internetverbindung des WLANs und versuche es erneut.',
  bad_manifest:
    'Die Update-Beschreibung ist unvollständig oder beschädigt. Versuche es später erneut.',
  bad_signature:
    'Die Signatur des Updates ist ungültig. Das Gerät hat es abgelehnt und läuft unverändert weiter.',
  wrong_product: 'Das Update gehört zu einem anderen Gerät und wurde abgelehnt.',
  too_old:
    'Die Firmware ist zu alt für ein Update über WLAN. Aktualisiere das Gerät einmal per USB-Kabel mit dem Web-Flasher.',
  up_to_date: 'Die Firmware ist schon aktuell. Es gibt nichts zu installieren.',
  hash_mismatch:
    'Die heruntergeladene Datei ist beschädigt (Prüfsumme falsch). Das Gerät läuft unverändert weiter. Versuche es erneut.',
  size_mismatch:
    'Die heruntergeladene Datei hat die falsche Größe. Das Gerät läuft unverändert weiter. Versuche es erneut.',
  flash_error:
    'Das Gerät konnte das Update nicht speichern. Es läuft mit der bisherigen Firmware weiter. Versuche es erneut oder aktualisiere per USB-Kabel.',
  low_battery:
    'Der Akku ist zu schwach für ein Update. Lade das Gerät auf mindestens 40 % oder schließe USB an.',
  temperature:
    'Das Gerät ist zu kalt oder zu warm für ein Update. Bring es an einen Ort mit 0 bis 45 °C, warte etwa eine Viertelstunde und versuche es erneut.',
  busy: 'Es läuft bereits ein Update. Warte, bis es fertig ist.',
  unsupported: 'Dieses Gerät unterstützt keine Updates.',
};

const ERROR_TEXT: Record<string, string> = {
  bad_request:
    'Das Gerät hat die Anfrage nicht verstanden. Bring App und Firmware auf denselben Stand.',
  unknown_op: 'Das Gerät kennt diese Funktion nicht. Aktualisiere die Firmware im Portal.',
  invalid_json: 'Das Gerät konnte die Einstellungen nicht lesen. Versuche es erneut.',
  wrong_type: 'Ein Feld hat den falschen Datentyp. Bring App und Firmware auf denselben Stand.',
  unsupported_version:
    'Das Gerät kennt diese Config-Version nicht. Bring App und Firmware auf denselben Stand.',
  invalid: 'Einige Werte sind ungültig. Korrigiere die markierten Felder.',
  too_large: 'Die Nachricht ist größer als 4096 Bytes. Kürze Name oder Anlass.',
  rtc_error: 'Die Uhr des Geräts (RTC) antwortet nicht. Prüfe die Verbindung zur DS3231.',
  timeout:
    'Das Gerät hat nicht innerhalb von 10 Sekunden geantwortet. Prüfe, ob der Setup-Modus noch läuft, und verbinde neu.',
  disconnected: 'Die Verbindung ist abgebrochen. Starte den Setup-Modus mit KEY0 und verbinde neu.',
  not_connected: 'Kein Gerät verbunden. Suche zuerst ein Gerät.',
  bad_response: 'Das Gerät hat eine unerwartete Antwort geschickt. Versuche es erneut.',
  ble_unavailable:
    'Bluetooth ist nicht verfügbar. Schalte Bluetooth ein und erlaube der App den Zugriff auf Geräte in der Nähe.',
  ...UPDATE_ERROR_TEXT,
};

/** Text zu einem Update-Fehlercode; unbekannte Codes werden genannt. */
export function updateErrorMessage(code: string): string {
  return (
    (UPDATE_ERROR_TEXT as Record<string, string>)[code] ??
    `Das Update ist fehlgeschlagen (${code || 'unbekannter Fehler'}).`
  );
}

/** Zustand eines Updates in Worten, für Badge und Fortschrittszeile. */
export const UPDATE_STATE_TEXT: Record<UpdateState, string> = {
  idle: 'Bereit',
  checking: 'Sucht nach Updates',
  downloading: 'Lädt herunter',
  verifying: 'Prüft',
  installing: 'Installiert',
  done: 'Installiert, startet neu',
  failed: 'Fehlgeschlagen',
};

/** Grund des letzten Neustarts (`diag.resetReason`) in Worten. */
export function resetReasonText(reason: string): string {
  const text: Record<string, string> = {
    poweron: 'Einschalten',
    deepsleep: 'Aufwachen aus dem Deep Sleep',
    brownout: 'Unterspannung (Akku zu schwach)',
    panic: 'Absturz',
    watchdog: 'Watchdog',
    software: 'Neustart durch die Firmware',
    other: 'anderer Grund',
  };
  return text[reason] ?? (reason || 'unbekannt');
}

export function errorMessage(err: unknown): string {
  if (err instanceof DeviceError) {
    return ERROR_TEXT[err.code] ?? `Das Gerät meldet einen Fehler (${err.code}).`;
  }
  const text = err instanceof Error ? err.message : String(err);
  return `Das hat nicht geklappt: ${text}`;
}
