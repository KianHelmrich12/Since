# since

*[Deutsch](README.md) · English*

A battery-powered e-paper counter that shows how much time has passed since an event, e.g.

> **Mila**
> 3 Jahre · 2 Monate · 14 Tage
> seit 12.03.2023, 08:15

("3 years · 2 months · 14 days since 12 March 2023, 08:15")

Designed as a gift for the birth of a child, but just as good for a wedding, an anniversary or
the founding of a company. The device runs for months on one charge, needs no Wi-Fi at the
recipient's home and is set up with a phone through its own hotspot.

> **Status:** firmware, portal and tests are complete; hardware acceptance testing is still
> pending (see **MANUELL PRÜFEN** in [PLAN.md](PLAN.md)).

The display texts, the setup portal, the app and most documentation are in German. This page is
an English overview; the German files are authoritative.

## Features
- Shows years · months · days since (or until) an event, plus total days and weeks and milestones (birthday, day 100/500/1000 …, monthly days in the first and second year).
- Deep sleep between updates; the panel is only redrawn when the text changes.
- The DS3231 RTC keeps time without Wi-Fi. An optional NTP sync runs once a week.
- Setup from a phone, with the same API over two transports:
  - Button 1 opens a hotspot with a QR code and captive portal (settings, time from the phone, status, firmware update, factory reset).
  - In parallel over Bluetooth LE with the Android app ([docs/ble-protocol.md](docs/ble-protocol.md)).
- Signed over-the-air firmware updates (Ed25519), see [docs/update-protocol.md](docs/update-protocol.md).
- The core logic (`since_core`) runs without hardware and is covered by unit tests.

## Buttons
| Button | Function |
|---|---|
| Button 1 (KEY0) | start setup (10 min); **hold 10 s** = factory reset |
| Button 2 (KEY1) | redraw the display |
| Button 3 (KEY2) | toggle layout standard ↔ minimal |

## Preview
| Display (standard) | Milestone | Portal | App |
|---|---|---|---|
| ![](docs/previews/display-standard.png) | ![](docs/previews/display-birthday.png) | ![](docs/previews/portal-settings.png) | ![](docs/previews/app-einstellungen.png) |

The display images are produced by the host renderer; photos of the real device will follow.

## Hardware
- Seeed XIAO ePaper Display Board EE04 (XIAO ESP32-S3 Plus)
- 7.5″ e-paper, monochrome, 800×480, 24-pin
- DS3231 RTC with LIR2032
- LiPo 1S 3.7 V, ~2000 mAh, JST-PH 2.0

Wiring: [hardware/wiring.md](hardware/wiring.md) · Bill of materials: [hardware/BOM.md](hardware/BOM.md) · Pinout with sources: [hardware/ee04-pinout.md](hardware/ee04-pinout.md) · Power: [docs/power.md](docs/power.md)

## Try it without hardware: device emulator
```sh
cd firmware
pio run -e ee04                 # once: fetch libraries
python3 tools/emulator.py       # → http://localhost:8080/
```
A virtual since device runs in the browser:
- **Display:** the real firmware rendering with the real fonts.
- **Controls:** buttons, time lapse, battery, USB, removing the coin cell, internet for the NTP sync.
- **Setup mode:** the real portal. The app connects with `?transport=emu&emu=http://localhost:8080`.

Device and emulator share the same logic (`since_core`) and the same rendering (`src/render.cpp`).

## Building the firmware
Requirements: [PlatformIO Core](https://docs.platformio.org/en/latest/core/installation/index.html)
and, for the host tests, a C++ compiler (gcc or clang).

```sh
cd firmware
pio run -e ee04                # build
pio run -e ee04 -t upload      # flash (USB-C)
pio run -e ee04 -t uploadfs    # web UI to LittleFS
pio device monitor -b 115200   # serial output
pio test -e native             # host tests without hardware
python3 tools/portal_mock.py   # portal UI without a device: http://localhost:8080/
python3 tools/sim.py --config ../shared/fixtures/config/valid/full.json --days 7 --out sim-out
                               # time-lapse simulation: wake cycles, images, battery life
```

Without a toolchain: after a release the firmware can be installed from the browser (Chrome/Edge) with the web flasher on GitHub Pages ([docs/flasher/](docs/flasher/)).

## Enclosure
Parametric OpenSCAD model for 7.5″ and 4.2″ panels with STL and 3MF exports and print notes for Bambu printers: [enclosure/](enclosure/).

![](docs/previews/enclosure-standing-3d.png)

## Android app
Angular + zenit-ui + Capacitor, setup over Bluetooth LE: [app/](app/). CI builds the debug APK.

## Building a device
Step by step: [docs/assembly.md](docs/assembly.md) · Acceptance checklist: [docs/abnahme.md](docs/abnahme.md) · Quick guide to include in the box: [docs/kurzanleitung.md](docs/kurzanleitung.md) · Small-series production and QA: [docs/production.md](docs/production.md)

## Contributing and security
- How to contribute: [CONTRIBUTING.md](CONTRIBUTING.md) (German, English contributions welcome)
- Code of conduct: [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md)
- Reporting vulnerabilities: [SECURITY.md](SECURITY.md) (private GitHub Security Advisories, never public issues)

## Licences
| Part | Licence |
|---|---|
| Firmware, app and everything without its own licence file | [GPL-3.0-or-later](LICENSE) |
| Hardware documentation (`hardware/`) | [CERN-OHL-S-2.0](hardware/LICENSE) |
| Enclosure (`enclosure/`) | [CC BY-SA 4.0](enclosure/LICENSE) |

The project follows the [REUSE](https://reuse.software/) specification: per-file licensing is
declared in [REUSE.toml](REUSE.toml), licence texts are in [LICENSES/](LICENSES/), including the
third-party boilerplate (Capacitor template, Gradle wrapper) and vendored code.
