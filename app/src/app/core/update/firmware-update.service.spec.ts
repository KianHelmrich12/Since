import { TestBed } from '@angular/core/testing';

import { applyJson, defaultConfig } from '../config/config';
import { DeviceService } from '../device.service';
import { UPDATE_ERROR_TEXT } from '../messages';
import { DEVICE_TRANSPORT } from '../transport/device-transport';
import { MockDevice, MockDeviceOptions } from '../transport/mock-device';
import { MockTransport } from '../transport/mock-transport';
import { FIRMWARE_POLL_MS, FirmwareUpdateService } from './firmware-update.service';

const POLL_MS = 500;
const STEP_MS = 1000;

describe('FirmwareUpdateService', () => {
  let transport: MockTransport;
  let mock: MockDevice;
  let device: DeviceService;
  let fw: FirmwareUpdateService;

  async function setup(o: MockDeviceOptions = {}) {
    mock = new MockDevice({
      config: applyJson({ wifi: { ssid: 'Heimnetz' } }, defaultConfig()).config!,
      update: { version: '9.9.9', notes: 'Neu' },
      updateStepMs: STEP_MS,
      ...o,
    });
    transport = new MockTransport({ latencyMs: 10, mtu: 60, devices: [mock] });
    TestBed.configureTestingModule({
      providers: [
        { provide: DEVICE_TRANSPORT, useValue: transport },
        { provide: FIRMWARE_POLL_MS, useValue: POLL_MS },
      ],
    });
    device = TestBed.inject(DeviceService);
    fw = TestBed.inject(FirmwareUpdateService);
    const connected = device.connect({ id: 'mock:since-AB12', name: 'since-AB12' });
    await vi.advanceTimersByTimeAsync(100);
    await connected;
  }

  /** Anzahl der getStatus-Anfragen zählen */
  function countStatusRequests(): { count: number } {
    const counter = { count: 0 };
    const original = device.loadStatus.bind(device);
    vi.spyOn(device, 'loadStatus').mockImplementation(() => {
      counter.count++;
      return original();
    });
    return counter;
  }

  beforeEach(() => {
    vi.useFakeTimers();
  });

  afterEach(() => {
    vi.useRealTimers();
  });

  it('check polls while checking and stops when idle with the found version', async () => {
    await setup();
    const requests = countStatusRequests();
    const done = fw.check();
    expect(fw.pending()).toBe('check');
    await vi.advanceTimersByTimeAsync(30);
    await done;
    expect(fw.update()?.state).toBe('checking');
    expect(fw.polling()).toBe(true);
    expect(fw.busy()).toBe(true);

    await vi.advanceTimersByTimeAsync(3000);
    expect(fw.update()).toMatchObject({ state: 'idle', available: '9.9.9', notes: 'Neu' });
    expect(fw.polling()).toBe(false);
    expect(fw.busy()).toBe(false);
    const after = requests.count;
    expect(after).toBeGreaterThanOrEqual(2);
    await vi.advanceTimersByTimeAsync(5000);
    expect(requests.count).toBe(after);
  });

  it('install follows progress until done and expects the restart', async () => {
    await setup();
    const progress: number[] = [];
    const states = new Set<string>();
    void fw.install();
    for (let t = 0; t < mock.installDurationMs + 2000; t += POLL_MS) {
      await vi.advanceTimersByTimeAsync(POLL_MS);
      const u = fw.update();
      if (u) {
        states.add(u.state);
        if (u.state === 'downloading') progress.push(u.progress);
      }
      if (u?.state === 'done') break;
    }
    expect([...states]).toEqual(['checking', 'downloading', 'verifying', 'installing', 'done']);
    expect(progress.length).toBeGreaterThan(3);
    expect(progress).toEqual([...progress].sort((a, b) => a - b));
    expect(fw.polling()).toBe(false);
    expect(fw.restartExpected()).toBe(true);
    expect(fw.error()).toBe('');

    // Das Gerät startet neu und trennt; das ist kein Fehler.
    await vi.advanceTimersByTimeAsync(3000);
    expect(device.connected()).toBe(false);
    expect(device.lostConnection()).toBe(true);
    expect(fw.error()).toBe('');
  });

  it('stops polling on failed and shows the German error', async () => {
    await setup({ updateError: 'hash_mismatch' });
    void fw.install();
    await vi.advanceTimersByTimeAsync(mock.installDurationMs + 2000);
    expect(fw.update()?.state).toBe('failed');
    expect(fw.polling()).toBe(false);
    expect(fw.error()).toBe(UPDATE_ERROR_TEXT.hash_mismatch);
    expect(fw.restartExpected()).toBe(false);
  });

  it('stops polling when the connection drops', async () => {
    await setup();
    const requests = countStatusRequests();
    void fw.install();
    await vi.advanceTimersByTimeAsync(2500);
    expect(fw.polling()).toBe(true);
    transport.simulateDrop();
    await vi.advanceTimersByTimeAsync(POLL_MS * 2);
    expect(fw.polling()).toBe(false);
    const after = requests.count;
    await vi.advanceTimersByTimeAsync(5000);
    expect(requests.count).toBe(after);
    expect(fw.error()).toBe('');
  });

  it('shows immediate refusals with their German text', async () => {
    await setup({ batteryPercent: 20 });
    await Promise.all([fw.install(), vi.advanceTimersByTimeAsync(50)]);
    expect(fw.error()).toBe(UPDATE_ERROR_TEXT.low_battery);
    expect(fw.polling()).toBe(false);
    expect(fw.pending()).toBeNull();
  });

  it('marks unsupported devices', async () => {
    await setup({ updateSupported: false });
    await Promise.all([fw.check(), vi.advanceTimersByTimeAsync(50)]);
    expect(fw.unsupported()).toBe(true);
    expect(fw.error()).toBe('');
  });

  it('resume picks up an update that is already running', async () => {
    await setup();
    await Promise.all([transport.request('updateStart'), vi.advanceTimersByTimeAsync(50)]);
    await Promise.all([device.loadStatus(), vi.advanceTimersByTimeAsync(50)]);
    fw.resume();
    expect(fw.polling()).toBe(true);
    await vi.advanceTimersByTimeAsync(mock.installDurationMs + 1000);
    expect(fw.restartExpected()).toBe(true);
  });
});
