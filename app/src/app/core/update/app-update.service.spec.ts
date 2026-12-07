import { TestBed } from '@angular/core/testing';

import {
  APP_LATEST_URL,
  AppUpdateService,
  BUILD_APP_VERSION,
  DEFAULT_APP_LATEST_URL,
  installedApp,
  isNewerApp,
  parseAppLatest,
} from './app-update.service';
import { compareSemver, parseSemver, versionCode } from './version';

const latest = {
  versionName: '1.2.3',
  versionCode: 10203,
  apkUrl: 'https://github.com/KianHelmrich12/Since/releases/download/v1.2.3/since-1.2.3.apk',
  sha256: 'a'.repeat(64),
  notes: 'Firmware-Updates in der App',
};

describe('version numbers', () => {
  it('computes versionCode like the APK build', () => {
    expect(versionCode('1.2.3')).toBe(10203);
    expect(versionCode('0.9.0')).toBe(900);
    expect(versionCode('v2.0.11')).toBe(20011);
    expect(versionCode('1.2.3-dev+abc1234')).toBe(10203);
    expect(versionCode('1.100.0')).toBeNull();
    expect(versionCode('kaputt')).toBeNull();
  });

  it('compares SemVer with pre-releases below the release', () => {
    expect(compareSemver('1.2.3', '1.2.4')).toBeLessThan(0);
    expect(compareSemver('1.10.0', '1.9.9')).toBeGreaterThan(0);
    expect(compareSemver('1.2.3-beta', '1.2.3')).toBeLessThan(0);
    expect(compareSemver('1.2.3', '1.2.3-beta')).toBeGreaterThan(0);
    expect(compareSemver('1.2.3', '1.2.3')).toBe(0);
    expect(parseSemver('1.2')).toBeNull();
  });
});

describe('app self-update', () => {
  it('parses latest.json and rejects incomplete or non-https entries', () => {
    expect(parseAppLatest(latest)).toEqual(latest);
    expect(parseAppLatest({ ...latest, notes: undefined, sha256: undefined })).toMatchObject({
      notes: '',
      sha256: '',
    });
    expect(parseAppLatest({ ...latest, apkUrl: 'http://example.org/a.apk' })).toBeNull();
    expect(parseAppLatest({ ...latest, apkUrl: 'javascript:alert(1)' })).toBeNull();
    expect(parseAppLatest({ ...latest, versionCode: '10203' })).toBeNull();
    expect(parseAppLatest({ ...latest, versionCode: 1.5 })).toBeNull();
    expect(parseAppLatest([latest])).toBeNull();
    expect(parseAppLatest(null)).toBeNull();
  });

  it('is newer only with a higher versionCode', () => {
    const l = parseAppLatest(latest)!;
    expect(isNewerApp(l, { versionName: '1.2.2', versionCode: 10202 })).toBe(true);
    expect(isNewerApp(l, { versionName: '1.2.3', versionCode: 10203 })).toBe(false);
    expect(isNewerApp(l, { versionName: '1.3.0', versionCode: 10300 })).toBe(false);
    // ohne versionCode zählt versionName
    expect(isNewerApp(l, { versionName: '1.0.0', versionCode: null })).toBe(true);
    expect(isNewerApp(l, { versionName: '1.2.3-dev+abc', versionCode: null })).toBe(false);
    // unbekannte eigene Version: kein Hinweis
    expect(isNewerApp(l, { versionName: 'dev', versionCode: null })).toBe(false);
  });

  it('reads the own version from package.json in the browser', async () => {
    expect(versionCode(BUILD_APP_VERSION)).not.toBeNull();
    await expect(installedApp()).resolves.toEqual({
      versionName: BUILD_APP_VERSION,
      versionCode: versionCode(BUILD_APP_VERSION),
    });
  });

  describe('AppUpdateService', () => {
    let service: AppUpdateService;
    let fetchMock: ReturnType<typeof vi.fn>;

    function useFetch(impl: () => Promise<Response>) {
      fetchMock = vi.fn(impl);
      service.fetchFn = fetchMock as unknown as typeof fetch;
    }

    beforeEach(() => {
      TestBed.configureTestingModule({});
      service = TestBed.inject(AppUpdateService);
      service.installed = async () => ({ versionName: '1.0.0', versionCode: 10000 });
    });

    it('fetches the documented URL and reports a newer version', async () => {
      useFetch(async () => new Response(JSON.stringify(latest)));
      await expect(service.checkOnce()).resolves.toEqual(latest);
      expect(fetchMock.mock.calls[0][0]).toBe(DEFAULT_APP_LATEST_URL);
      expect(DEFAULT_APP_LATEST_URL).toBe('https://kianhelmrich12.github.io/Since/app/latest.json');
      expect(service.available()).toEqual(latest);
      // nur einmal je Start
      await service.checkOnce();
      expect(fetchMock).toHaveBeenCalledTimes(1);
    });

    it('stays quiet when the installed app is current', async () => {
      service.installed = async () => ({ versionName: '1.2.3', versionCode: 10203 });
      useFetch(async () => new Response(JSON.stringify(latest)));
      await expect(service.check()).resolves.toBeNull();
      expect(service.available()).toBeNull();
    });

    it('fails silently offline, on HTTP errors and broken JSON', async () => {
      useFetch(async () => {
        throw new TypeError('Failed to fetch');
      });
      await expect(service.check()).resolves.toBeNull();
      useFetch(async () => new Response('nicht gefunden', { status: 404 }));
      await expect(service.check()).resolves.toBeNull();
      useFetch(async () => new Response('{kaputt'));
      await expect(service.check()).resolves.toBeNull();
      expect(service.available()).toBeNull();
    });

    it('uses an overridden URL', async () => {
      TestBed.resetTestingModule();
      TestBed.configureTestingModule({
        providers: [{ provide: APP_LATEST_URL, useValue: 'https://fork.example/app/latest.json' }],
      });
      service = TestBed.inject(AppUpdateService);
      service.installed = async () => ({ versionName: '1.0.0', versionCode: 10000 });
      useFetch(async () => new Response(JSON.stringify(latest)));
      await service.check();
      expect(fetchMock.mock.calls[0][0]).toBe('https://fork.example/app/latest.json');
    });
  });
});
