# KK — M5Stack StopWatch Avatar

[English](README.md) | [简体中文](README.zh-CN.md)

[![Build firmware](https://github.com/kkk477585-del/m5stack-stopwatch-avatar/actions/workflows/build.yml/badge.svg)](https://github.com/kkk477585-del/m5stack-stopwatch-avatar/actions/workflows/build.yml)
[![License: AGPL v3](https://img.shields.io/badge/License-AGPL_v3-blue.svg)](LICENSE)

Meet **KK** — a tiny expressive face living inside the M5Stack StopWatch.

KK is a procedural avatar built for the M5Stack StopWatch's circular AMOLED display. Its eyes, eyelids, brows, keyframes and transitions are drawn in real time with C++, without image-frame animation. The pure-black visual system is optimized for the 466 × 466 circular screen, partial updates and direct interaction.

This repository is a fork of the upstream project [Trentct/m5stack-stopwatch-avatar](https://github.com/Trentct/m5stack-stopwatch-avatar). The original KK avatar, hardware integration, AGPL v3 license and third-party notices come from that project. This fork adds five custom animated expressions and optional Bemfa Cloud (巴法云) remote control.

> Community project. Not affiliated with or endorsed by M5Stack.

## Highlights

- 12 original procedural expressions: `idle`, `listening`, `thinking`, `happy`, `excited`, `curious`, `confused`, `angry`, `surprised`, `sad`, `sleepy` and `dizzy`;
- 5 custom animated expressions: `wink`, `squint`, `cozy`, `pout` and `sweat`, with spring-morph enter/exit transitions, continuous per-expression motion, and touch/tilt following;
- 60 fps target rendering with dynamic dirty rectangles to reduce AMOLED transfer work;
- tap, double tap, long press, continuous touch tracking, and horizontal/vertical swipes;
- accelerometer and gyroscope fusion for tilt tracking, with the eyes leading and the head following;
- four strong alternating horizontal shakes trigger a looping spiral-eyed dizzy reaction;
- A/B buttons browse expressions, with vibration feedback;
- hold A+B to enter hardware diagnostics;
- hold B for 3 seconds to open the `StopWatch-WiFi` captive portal;
- optional Bemfa Cloud HTTP polling for remote expression and vibration commands;
- semantic serial commands provide a stable input boundary for future voice recognition or external control.

## Custom animated expressions

The five custom faces keep the product visual boundary: a pure-black background with white or light-gray procedural strokes. They morph in and out with a spring, keep moving while held, and follow touch or tilt the same way the original eyes do. Stroke rendering uses span-filled capsules instead of per-pixel `drawWideLine`.

| Expression | Visual behavior |
| --- | --- |
| `wink` | Left eye matches the original full-width `idle` eye; the right eye stays closed and periodically re-winks |
| `squint` | `> <` eyes that squish, stretch and bounce |
| `cozy` | Soft `U U` arcs that float, sway and breathe |
| `pout` | Both eyes stay visible as a clean sulky droop that deepens and relaxes |
| `sweat` | Flat eyes, a looping sweat drop, and a small `^` mouth |

Serial commands, A/B browsing and remote messages accept these names the same way as the original catalogue.

## Interaction map

| Input | Result |
| --- | --- |
| Tap | A varied reaction such as `happy`, `wink`, `cozy`, `squint` or `curious` |
| Double tap | A varied reaction such as `surprised`, `excited`, `squint`, `sweat` or `pout` |
| Hold and move | Eyes and head continuously follow the touch point |
| Long press | `angry` |
| Swipe left / right | Preview and switch to the adjacent expression |
| Swipe up / down | `surprised` / `sleepy` |
| Slowly tilt the device | Gaze continuously follows the tilt direction |
| Medium bump or quick shake | A short varied reaction with vibration |
| Four strong alternating horizontal shakes | Loop `dizzy`, then recover after the device settles |
| A / B | Previous / next expression |
| Hold A+B | Enter / exit hardware diagnostics |
| Hold B for 3 seconds | Open or keep the `StopWatch-WiFi` captive portal |

`idle`, `listening` and `thinking` are persistent base states. Other reactions return to the previously active base state when their animation finishes instead of always returning to idle. While the device is idle, it may also play a silent variety reaction after a short wait.

## Remote control and Wi-Fi setup

Remote control is optional. The firmware builds and runs without `src/remote_secrets.h`. In that case Bemfa polling stays off, and if no Wi-Fi is saved the device opens the `StopWatch-WiFi` captive portal instead of trying a default hotspot.

### Configure Bemfa Cloud credentials

1. Copy the example header:

```sh
cp src/remote_secrets.example.h src/remote_secrets.h
```

2. Fill in your own values in `src/remote_secrets.h`:

- `REMOTE_BEMFA_UID` — Bemfa Cloud private key / UID
- `REMOTE_BEMFA_TOPIC` — topic that receives remote messages
- `REMOTE_DEFAULT_WIFI_SSID_1` — optional default 2.4 GHz hotspot
- `REMOTE_DEFAULT_WIFI_SSID_2` — optional alternate default SSID
- `REMOTE_DEFAULT_WIFI_PASS` — password for those default SSIDs

3. Keep `src/remote_secrets.h` local. It is listed in `.gitignore` and must not be committed.

Leave unused macros as empty strings `""`. If `REMOTE_BEMFA_UID` or `REMOTE_BEMFA_TOPIC` is empty, the firmware skips Bemfa polling. If no Wi-Fi is saved in NVS and `REMOTE_DEFAULT_WIFI_SSID_1` is empty, the firmware skips the default hotspot and opens the captive portal.

### Captive portal

Hold B for 3 seconds, or wait for the automatic portal when Wi-Fi cannot connect. Join the `StopWatch-WiFi` access point, open `http://192.168.4.1/`, choose a 2.4 GHz network and save it. The credentials are stored in NVS and the portal closes after a successful save.

### Remote message format

Bemfa Cloud messages use:

```text
<expression>|<seq>|<vibrate>
```

- `<expression>` is any catalogue name, such as `happy`, `wink` or `idle`
- `<seq>` is a sequence number; a new number is treated as a new command
- `<vibrate>` is optional: `1` plays a strong double pulse, `2` plays a stronger triple pulse

A bare expression name is also accepted. Example: `wink|12|1`.

## Hardware

- [M5Stack StopWatch Dev Kit (C152)](https://docs.m5stack.com/en/core/StopWatch)
- ESP32-S3R8, 16 MB Flash, 8 MB PSRAM
- 1.75-inch 466 × 466 circular AMOLED touch display
- BMI270 six-axis IMU
- CST820B touch controller
- Two programmable buttons and an internal vibration motor

See [Hardware baseline](docs/HARDWARE_BASELINE.md) for interfaces, addresses and the current verification boundary.

## Build

Requirements:

- [PlatformIO Core](https://platformio.org/) 6.1.18
- USB-C data cable
- M5Stack StopWatch

The library commits used by the verified build are pinned in [`platformio.ini`](platformio.ini).

```sh
pio run
```

## Upload and monitor

Connect the StopWatch over USB-C. If automatic upload does not start, hold reset for about two seconds and release it when the green LED turns on.

```sh
pio run --target upload
pio device monitor --baud 115200
```

The monitor accepts expression names such as `happy`, `thinking`, `dizzy`, `wink` or `sweat`. Playback testing also supports:

```text
once <expression>
loop <expression>
pingpong <expression>
```

## Repository map

| Path | Purpose |
| --- | --- |
| `src/avatar_engine.*` | Expression catalogue, timelines, easing, drawing and interaction physics |
| `src/main.cpp` | Device setup, touch/IMU/buttons, vibration, diagnostics, serial and remote commands |
| `src/remote_control.*` | Non-blocking Wi-Fi captive portal and Bemfa Cloud HTTP polling |
| `src/remote_secrets.example.h` | Placeholder Bemfa / default Wi-Fi macros; copy to `src/remote_secrets.h` |
| `docs/HARDWARE_BASELINE.md` | Hardware capabilities and verification boundary |
| `docs/ENGINEERING_NOTES.md` | Rendering experiments, measurements and implementation decisions |
| `docs/ROADMAP.md` | Planned work and intentionally unsupported features |

## Known limitations

- The microphone and offline speech recognition are not connected yet. Serial commands only simulate semantic voice events.
- Audio playback, RTC, deep sleep, wake-up strategy and external expansion ports are not integrated.
- Battery life has not been optimized for long-term always-on use, and Wi-Fi plus continuous polling increases power use.
- Subjective motion and gesture tuning may vary with how the device is held.
- Custom expressions, remote control, captive-portal setup and the stronger remote vibration patterns still need observation on a physical StopWatch after this source is published.

## Inspiration and provenance

This fork is based on [Trentct/m5stack-stopwatch-avatar](https://github.com/Trentct/m5stack-stopwatch-avatar). Please keep the upstream copyright, [LICENSE](LICENSE) (GNU AGPL v3 or later) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) intact when redistributing.

The original project was inspired by the expression/animation/playback layering of [Bible Strong Avatar Lab](https://github.com/smontlouis/bible-strong-avatar-lab). It is an independent C++ implementation rebuilt for ESP32 hardware and does not bundle the upstream web application, TypeScript source, exported avatar data or visual assets.

The concise relationship is: **Inspired by the architecture, rebuilt for completely different hardware.**

Hardware initialization, pin mapping and IMU screen-axis handling reference M5Stack's official [StopWatch User Demo](https://github.com/m5stack/M5StopWatch-UserDemo). See [Third-party notices](THIRD_PARTY_NOTICES.md) for details.

## Contributing

Issues and pull requests are welcome. Please read [CONTRIBUTING.md](CONTRIBUTING.md) and run `pio run` before submitting a change. Hardware-dependent claims should include real-device evidence when possible.

## License

This project is licensed under the [GNU Affero General Public License v3.0 or later](LICENSE).
