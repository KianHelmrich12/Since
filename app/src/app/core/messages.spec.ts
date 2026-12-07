import {
  UPDATE_ERROR_TEXT,
  UPDATE_STATE_TEXT,
  errorMessage,
  resetReasonText,
  updateErrorMessage,
} from './messages';
import { DeviceError, UPDATE_ERROR_CODES, UpdateState } from './protocol/protocol';

describe('update messages', () => {
  it('has a German sentence for every update error code of the protocol', () => {
    expect(Object.keys(UPDATE_ERROR_TEXT).sort()).toEqual([...UPDATE_ERROR_CODES].sort());
    for (const code of UPDATE_ERROR_CODES) {
      const text = updateErrorMessage(code);
      expect(text).not.toContain(code);
      expect(text).toMatch(/\.$/);
    }
  });

  it('maps DeviceErrors from updateCheck/updateStart', () => {
    expect(errorMessage(new DeviceError('no_wifi'))).toBe(UPDATE_ERROR_TEXT.no_wifi);
    expect(errorMessage(new DeviceError('unsupported'))).toBe(
      'Dieses Gerät unterstützt keine Updates.',
    );
    expect(errorMessage(new DeviceError('low_battery'))).toContain('40');
    // die bisherigen Codes bleiben
    expect(errorMessage(new DeviceError('rtc_error'))).toContain('RTC');
  });

  it('names unknown codes', () => {
    expect(updateErrorMessage('neu_im_protokoll')).toBe(
      'Das Update ist fehlgeschlagen (neu_im_protokoll).',
    );
    expect(updateErrorMessage('')).toBe('Das Update ist fehlgeschlagen (unbekannter Fehler).');
  });

  it('has a text for every update state and reset reason', () => {
    const states: UpdateState[] = [
      'idle',
      'checking',
      'downloading',
      'verifying',
      'installing',
      'done',
      'failed',
    ];
    for (const s of states) expect(UPDATE_STATE_TEXT[s]).toBeTruthy();
    expect(resetReasonText('brownout')).toContain('Akku');
    expect(resetReasonText('xyz')).toBe('xyz');
    expect(resetReasonText('')).toBe('unbekannt');
  });
});
