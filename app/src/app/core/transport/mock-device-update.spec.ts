import { applyJson, defaultConfig } from '../config/config';
import { DeviceError, DeviceStatus, UpdateErrorCode } from '../protocol/protocol';
import { MockDevice, MockDeviceOptions } from './mock-device';
import { MockTransport } from './mock-transport';

const withWifi = () =>
  applyJson({ wifi: { ssid: 'Heimnetz', password: 'geheim123' } }, defaultConfig()).config!;

describe('MockDevice firmware update', () => {
  let nowMs = 1_795_000_000_000;
  const STEP = 1000;
  const device = (o: MockDeviceOptions = {}) =>
    new MockDevice({
      now: () => nowMs,
      config: withWifi(),
      updateStepMs: STEP,
      update: { version: '9.9.9', notes: 'Neue Schrift' },
      ...o,
    });
  let nextId = 1;
  const call = (d: MockDevice, op: string) => d.handle(JSON.stringify({ id: nextId++, op }));
  const status = (d: MockDevice) => call(d, 'getStatus')['data'] as DeviceStatus;

  beforeEach(() => {
    nowMs = 1_795_000_000_000;
  });

  it('reports idle update and diag fields in getStatus', () => {
    const s = status(device());
    expect(s.update).toEqual({
      state: 'idle',
      progress: 0,
      available: null,
      notes: '',
      error: '',
      lastCheck: 0,
    });
    expect(Object.keys(s.diag!).sort()).toEqual(
      ['bootCount', 'pendingVerify', 'resetReason', 'rolledBack'].sort(),
    );
  });

  it('updateCheck needs wifi', () => {
    const d = device({ config: defaultConfig() });
    expect(call(d, 'updateCheck')).toMatchObject({ ok: false, error: 'no_wifi' });
    expect(call(d, 'updateStart')).toMatchObject({ ok: false, error: 'no_wifi' });
  });

  it('updateCheck returns at once and finds the configured version', () => {
    const d = device();
    const r = call(d, 'updateCheck');
    expect(r['ok']).toBe(true);
    expect((r['data'] as DeviceStatus).update!.state).toBe('checking');
    expect(call(d, 'updateCheck')).toMatchObject({ ok: false, error: 'busy' });
    nowMs += 1.5 * STEP;
    expect(status(d).update).toEqual({
      state: 'idle',
      progress: 0,
      available: '9.9.9',
      notes: 'Neue Schrift',
      error: '',
      lastCheck: 1_795_000_001,
    });
  });

  it('offers nothing without a configured or with an older version', () => {
    for (const d of [device({ update: undefined }), device({ fw: '9.9.9' })]) {
      call(d, 'updateCheck');
      nowMs += 2 * STEP;
      expect(status(d).update!.available).toBeNull();
      expect(status(d).update!.lastCheck).toBeGreaterThan(0);
      expect(call(d, 'updateStart')).toMatchObject({ ok: false, error: 'up_to_date' });
    }
  });

  it('installs through checking, downloading, verifying, installing and done', () => {
    const d = device();
    expect(call(d, 'updateStart')['ok']).toBe(true);
    const seen: string[] = [];
    let lastProgress = -1;
    for (let t = 0; t <= d.installDurationMs; t += 250) {
      const u = status(d).update!;
      if (seen.at(-1) !== u.state) seen.push(u.state);
      if (u.state === 'downloading') {
        expect(u.progress).toBeGreaterThanOrEqual(lastProgress);
        lastProgress = u.progress;
      }
      nowMs += 250;
    }
    expect(seen).toEqual(['checking', 'downloading', 'verifying', 'installing', 'done']);
    expect(lastProgress).toBeGreaterThan(90);
    expect(d.restartPending).toBe(true);
    d.restart();
    const after = status(d);
    expect(after.fw).toBe('9.9.9');
    expect(after.update!.state).toBe('idle');
    expect(after.diag).toMatchObject({
      resetReason: 'software',
      pendingVerify: true,
      bootCount: 13,
    });
  });

  const failures: [UpdateErrorCode, string][] = [
    ['bad_signature', 'checking'],
    ['network', 'downloading'],
    ['hash_mismatch', 'verifying'],
    ['flash_error', 'installing'],
  ];
  for (const [code, phase] of failures) {
    it(`fails with ${code} during ${phase}`, () => {
      const d = device({ updateError: code });
      call(d, 'updateStart');
      const states: string[] = [];
      for (let t = 0; t <= d.installDurationMs; t += 100) {
        const u = status(d).update!;
        if (states.at(-1) !== u.state) states.push(u.state);
        nowMs += 100;
      }
      expect(states.at(-1)).toBe('failed');
      expect(states.at(-2)).toBe(phase);
      expect(status(d).update!.error).toBe(code);
      expect(d.restartPending).toBe(false);
      expect(d.fw).toBe('1.0.0');
    });
  }

  it('a manifest error already fails the check', () => {
    const d = device({ updateError: 'wrong_product' });
    call(d, 'updateCheck');
    nowMs += 2 * STEP;
    expect(status(d).update).toMatchObject({ state: 'failed', error: 'wrong_product' });
  });

  it('refuses to start on low battery unless charging', () => {
    expect(call(device({ batteryPercent: 25 }), 'updateStart')).toMatchObject({
      ok: false,
      error: 'low_battery',
    });
    expect(call(device({ batteryPercent: 25, charging: true }), 'updateStart')['ok']).toBe(true);
  });

  it('refuses to start outside 0 to 45 °C like the firmware', () => {
    for (const temperatureC of [-0.25, -12, 45.25]) {
      expect(call(device({ temperatureC }), 'updateStart')).toMatchObject({
        ok: false,
        error: 'temperature',
      });
    }
    for (const temperatureC of [0, 45, null]) {
      expect(call(device({ temperatureC }), 'updateStart')['ok']).toBe(true);
    }
    // Akku wird zuerst geprüft
    expect(call(device({ batteryPercent: 25, temperatureC: -5 }), 'updateStart')).toMatchObject({
      error: 'low_battery',
    });
  });

  it('answers unsupported like the emulator', () => {
    const d = device({ updateSupported: false });
    expect(call(d, 'updateCheck')).toMatchObject({ ok: false, error: 'unsupported' });
    expect(call(d, 'updateStart')).toMatchObject({ ok: false, error: 'unsupported' });
  });
});

describe('MockTransport firmware update', () => {
  it('drops the connection for the restart after done', async () => {
    const d = new MockDevice({ config: withWifi(), update: { version: '1.1.0' }, updateStepMs: 2 });
    const t = new MockTransport({ latencyMs: 1, mtu: 40, devices: [d], restartDelayMs: 5 });
    let dropped = false;
    await t.connect('mock:since-AB12', () => (dropped = true));
    await t.request('updateStart');
    await new Promise((r) => setTimeout(r, d.installDurationMs + 5));
    const s = await t.request('getStatus');
    expect(s.update!.state).toBe('done');
    await new Promise((r) => setTimeout(r, 30));
    expect(dropped).toBe(true);
    expect(((await t.request('getInfo').catch((e: unknown) => e)) as DeviceError).code).toBe(
      'not_connected',
    );
    await t.connect('mock:since-AB12', () => undefined);
    await expect(t.request('getInfo')).resolves.toMatchObject({ fw: '1.1.0' });
  });

  it('surfaces update errors as DeviceError', async () => {
    const t = new MockTransport({ latencyMs: 1, mtu: 40 });
    await t.connect('mock:since-AB12', () => undefined);
    const err = await t.request('updateCheck').catch((e: unknown) => e);
    expect((err as DeviceError).code).toBe('no_wifi');
  });
});
