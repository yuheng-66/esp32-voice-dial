# VoiceDial

> **A pocket wireless voice controller, BLE HID macro pad, and AI quota companion built on ESP32-S3-Touch-AMOLED-1.75C and a native macOS Swift / Core Audio receiver.**

![CI](https://github.com/yuheng-66/esp32-voice-dial/actions/workflows/ci.yml/badge.svg)
![ESP32-S3](https://img.shields.io/badge/Hardware-ESP32--S3%20AMOLED%201.75%22-black)
![BLE HID + GATT](https://img.shields.io/badge/Wireless-BLE%20HID%20%2B%20IMA%20ADPCM-blue)
![macOS Swift](https://img.shields.io/badge/macOS-Swift%20%2B%20Core%20Audio-orange)
![License: MIT](https://img.shields.io/badge/License-MIT-green)

<p align="center">
  <img src="demo/voicedial-cinetic.gif" width="820" alt="VoiceDial Cinetic 3.1 motion launch film: ESP32-S3 wireless voice dictation, in-place GPT checklist rewrite, and measured DSP footprint">
</p>

<p align="center">
  <strong><a href="https://yuheng-66.github.io/esp32-voice-dial/">🌐 Live Interactive Simulator</a></strong>
  &nbsp;·&nbsp;
  <strong><a href="https://yuheng-66.github.io/esp32-voice-dial/launch.html">🎬 60fps Launch Film (Interactive)</a></strong>
  &nbsp;·&nbsp;
  <strong><a href="demo/voicedial-cinetic.mp4">▶ Launch MP4</a></strong>
  &nbsp;·&nbsp;
  <strong><a href="demo/voicedial.mp4">🔊 15s Voice Demo</a></strong>
  &nbsp;·&nbsp;
  <strong><a href="docs/ARCHITECTURE.md">📐 Architecture</a></strong>
</p>

*Cinetic-style motion launch film ([interactive 60fps player](https://yuheng-66.github.io/esp32-voice-dial/launch.html) · [1280×720 MP4](demo/voicedial-cinetic.mp4)): tap **Mic** on VoiceDial to stream encrypted 16 kHz BLE audio into macOS, tap **GPT** (`Right Cmd + Shift`) to rewrite prose into Markdown checkboxes in place, and verify the measured hardware footprint.*

---

## Features

- **One-Tap Wireless Voice Input (`Mic` & `GPT`)**: Sends `Right Command` or `Right Command + Right Shift` over BLE HID while streaming 16 kHz mono audio compressed with IMA ADPCM over an encrypted BLE GATT characteristic. Synchronizes the 0.1 s start chime, mouth animation, and HID trigger only after the first valid audio packet arrives (up to 2 minutes per capture).
- **Reactive Touchscreen UI & Quick `Enter`**: Dedicated `Enter` key, real-time mouth animation driven by onboard microphone amplitude, and tap-to-stop recording on a 466×466 round AMOLED display.
- **Optional AI Quota & Agent HUD**: Pull-down header tracks 5-hour and weekly quota across **Codex**, **Gemini A / B**, and **Grok**; footer surfaces background agent status and completion chimes (deferred while recording).
- **Battery-Aware Standby**: Automatically powers down after 5 minutes of inactivity on battery and wakes via the side `PWR` button.

---

## Real Hardware Capture

<p align="center">
  <img src="demo/hardware-demo.gif" width="320" alt="Real ESP32-S3-Touch-AMOLED-1.75C hardware close-up showing reactive speaking-face voice input">
</p>

*Unedited hardware close-up of the Waveshare ESP32-S3-Touch-AMOLED-1.75C displaying the live speaking-face animation driven by onboard microphone amplitude.*

---

## Architecture

```text
Onboard Mic (ESP32-S3-Touch-AMOLED-1.75C)
 ├── 16 kHz Mono → IMA ADPCM (86 B packets) → Encrypted BLE GATT Stream
 │    └── macOS Swift / Core Audio Receiver → Lock-Free Ring Buffer → BlackHole 2ch (48 kHz Stereo)
 ├── Touch Shortcuts → BLE HID Keyboard Events (Right Cmd, Right Cmd+Shift, Enter)
 └── Optional Mac Telemetry Poller → BLE Status Characteristic → On-Device Quota & Agent HUD
```

| Optional Telemetry Source | macOS Local Provider |
| --- | --- |
| Codex & Agent Activity | Local OpenMausBot HTTP API |
| Gemini A / B | Isolated Antigravity CLI profiles (`VOICEDIAL_SECONDARY_HOME` for profile B) |
| Grok | CodexBar CLI |

Every telemetry provider is optional and degrades gracefully to `--`. Core wireless microphone streaming and BLE HID shortcuts work standalone. See [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) for the byte-level 86 B packet layout and SPSC ring-buffer design.

---

## Repository Structure

```text
.
├── src/                  # ESP32-S3 firmware (touch UI, BLE HID/GATT, IMA ADPCM, LovyanGFX assets)
├── include/              # Shared C/C++ BLE audio wire protocol and codec headers
├── mac-ble-mic/          # Native macOS Swift + C Core Audio BLE receiver, build & LaunchAgent scripts
├── tests/                # Offline C11 unit tests for IMA ADPCM codec and lock-free AudioRing
├── docs/                 # Wire protocol architecture doc and GitHub Pages interactive simulator
├── demo/                 # Dual-screen demo video (MP4 with audio) and auto-playing GIF
├── assets/               # 2×2 UI sprite sheet packed into src/ScreenAssets.h
├── scripts/              # Asset packer (Swift) and PlatformIO M5GFX board patches
├── platformio.ini        # PlatformIO build environments (BLE mic & USB mic)
└── Makefile              # One-command test, macOS build, firmware build, and local simulator
```

---

## Requirements

- **Hardware**: Waveshare ESP32-S3-Touch-AMOLED-1.75C (16 MB Flash, OPI PSRAM)
- **Firmware Toolchain**: [PlatformIO Core](https://platformio.org/)
- **macOS Host**: macOS 13+ with Xcode Command Line Tools (`swiftc`, `clang`) and [BlackHole 2ch](https://existential.audio/blackhole/)

---

## Quick Start

### 1. Run Offline Unit Tests (No Hardware Needed)

```bash
make test
```

### 2. Build & Flash ESP32-S3 Firmware

```bash
make firmware
# Equivalent: pio run -e touch-ble-keyboard-ble-mic
```

- Output binary: `.pio/build/touch-ble-keyboard-ble-mic/firmware.bin` (app offset `0x10000`; first-time installs require full bootloader + partition upload).
- USB serial diagnostics (`115200` baud): send `?` for heap, BLE audio counters, and connection state; send `!` in standby to test the completion chime.

### 3. Build & Install macOS Receiver

```bash
make mac-app
./mac-ble-mic/install-agent.sh
```

Then pair **`S3 Wireless Mic Keys`** in macOS Bluetooth settings and select **BlackHole 2ch** as the input device in your dictation app (macOS Dictation, Typeless, Whisper, etc.).

### 4. Open Local Interactive Simulator

```bash
make demo
```

---

## Verification & Measured Footprint

- **Firmware Footprint**: ~**46.5 KiB** static RAM and **1.16 MiB** Flash (`pio run -e touch-ble-keyboard-ble-mic`).
- **Hardware-in-the-Loop Validation**: Verified BLE pairing/auto-reconnect, live quota updates, and end-to-end onboard mic → BLE GATT → BlackHole 2ch → macOS speech transcription. Confirmed chime → animation → HID shortcut ordering via serial logs.
- **Offline Receiver Unit Tests (`make test`, `-Wall -Wextra -Werror`)**:
  - Valid sequence `42` IMA ADPCM decoding, truncated/corrupt packet rejection, and ADPCM index `> 88` bounds checking
  - 440 Hz sine-wave IMA ADPCM encode/decode round-trip fidelity (**SNR = 34.3 dB**)
  - Multi-packet `uint16_t` sequence wraparound (`65535 → 0`)
  - `1,920`-frame prebuffering, 16 kHz → 48 kHz 3× linear upsampling, backlog cap (`4,800` frames), and `32,768`-frame ring wraparound (`46,080` stereo frames)
  - Executed automatically in GitHub Actions CI alongside C11/C++17 protocol header checks.
- **Known Limitations**: Extended multi-hour battery endurance, 2-minute auto-cutoff edge cases, and long-session reconnect stability are still under testing; onboard microphone clarity depends on speaking distance and ambient noise.

---

## License

Released under the [MIT License](./LICENSE).
