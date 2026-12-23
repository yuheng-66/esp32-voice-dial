# VoiceDial

> **A pocket wireless voice controller, BLE HID macro pad, and AI quota companion built on ESP32-S3-Touch-AMOLED-1.75C and a native macOS Swift/Core Audio receiver.**

![CI](https://github.com/yuheng-66/esp32-voice-dial/actions/workflows/ci.yml/badge.svg)
![ESP32-S3](https://img.shields.io/badge/Hardware-ESP32--S3%20AMOLED%201.75%22-black)
![BLE HID + GATT](https://img.shields.io/badge/Wireless-BLE%20HID%20%2B%20IMA%20ADPCM-blue)
![macOS Swift](https://img.shields.io/badge/macOS-Swift%20%2B%20Core%20Audio-orange)
![License: MIT](https://img.shields.io/badge/License-MIT-green)

<p align="center"><img src="demo/voicedial.gif" width="760" alt="Dual-screen demo: VoiceDial ESP32-S3 voice dictation into Mac editor, text selection, and one-tap GPT checklist formatting"></p>

**[🌐 Try Interactive Web Simulator](https://yuheng-66.github.io/esp32-voice-dial/)** · **[▶ Watch 15s Dual-Screen Demo with Voice Audio (1280×720 MP4)](demo/voicedial.mp4)** · **[Architecture & Wire Protocol](docs/ARCHITECTURE.md)**

*Dual-screen workflow demo (synthesized English voice, rendered with the exact 466×466 firmware UI): tap **Mic** on VoiceDial to dictate into the Mac editor with live speaking-face feedback, highlight the transcript, tap **GPT** (`Right Cmd + Shift`) to convert it into structured Markdown checkboxes, and tap **Enter** to commit.*

---

## Overview

VoiceDial pairs a round 1.75" AMOLED touchscreen with an onboard microphone to give you a dedicated physical interface for AI voice input and quota monitoring:

- **One-tap Voice Input (`Mic` & `GPT`)**: Sends `Right Command` (or `Right Command + Right Shift`) over BLE HID while streaming compressed 16 kHz mono audio over an encrypted BLE GATT characteristic. Plays a 0.1s start chime and synchronizes animation + shortcut triggers only after the first valid audio packet is ready (up to 2 minutes per capture).
- **Quick `Enter` & Live Audio Feedback**: Dedicated touchscreen `Enter` key, reactive mouth animation driven by live mic amplitude, and tap-to-stop recording.
- **AI Quota & Bot Status Glance**: Pull-down header displays 5-hour and weekly remaining quota across **Codex**, **Gemini A / B**, and **Grok**; footer surfaces running/completed background agent notifications (chimes are deferred while recording).
- **Battery-Aware Standby**: Automatically powers down after 5 minutes of inactivity on battery (wakes via side `PWR` button).

---

## Architecture

```text
Onboard Mic (ESP32-S3-Touch-AMOLED-1.75C)
 ├── 16 kHz Mono → IMA ADPCM Compression → Encrypted BLE GATT Stream
 │    └── macOS Swift / Core Audio Receiver → BlackHole 2ch (48 kHz Stereo) → Dictation / Typeless
 ├── Touch Shortcuts → BLE HID Keyboard Events (Right Cmd, Right Cmd+Shift, Enter)
 └── Mac Telemetry Polling → BLE Status Characteristic → On-Device Quota & Bot HUD
```

| Telemetry Source | macOS Local Provider |
| --- | --- |
| Codex & Bot Activity | Local OpenMausBot status |
| Gemini A / B | Isolated Antigravity CLI profiles |
| Grok | CodexBar CLI |

Each telemetry provider is optional and fails gracefully to `--`; core wireless microphone and HID shortcuts work standalone.

---

## Build & Setup

### 1. ESP32-S3 Firmware (PlatformIO)

```bash
pio run -e touch-ble-keyboard-ble-mic
```

- Deploy to a compatible Waveshare ESP32-S3-Touch-AMOLED-1.75C board with a 16 MB flash partition table.
- Application binary: `.pio/build/touch-ble-keyboard-ble-mic/firmware.bin` (app offset `0x10000`; first-time installs require full bootloader + partition upload).
- USB serial diagnostics (`115200` baud): send `?` for heap, BLE audio counters, and connection state; send `!` in standby to test the completion chime.

### 2. macOS Receiver & LaunchAgent

1. Install [BlackHole 2ch](https://existential.audio/blackhole/) and Xcode Command Line Tools.
2. Build and install the background Swift receiver:
   ```bash
   ./mac-ble-mic/build.sh
   ./mac-ble-mic/install-agent.sh
   ```
3. Pair `S3 Wireless Mic Keys` in macOS Bluetooth settings and select **BlackHole 2ch** as the input device in your dictation app.

---

## Verification & Measured Footprint

- **Firmware Footprint**: ~**46.5 KiB** static RAM and **1.16 MiB** Flash on the latest PlatformIO build.
- **Hardware-in-the-Loop Checks**: Verified BLE pairing/auto-reconnect, live quota updates, and end-to-end onboard microphone → BLE GATT → BlackHole 2ch → macOS speech transcription. Confirmed chime → animation → HID shortcut ordering via serial logs.
- **Offline Receiver Unit Tests (`tests/test_audio_ring.c`)**: Run via `make test` (6 tests, `-Wall -Wextra -Werror`):
  - Valid sequence `42` IMA ADPCM decoding, truncated/corrupt packet rejection, ADPCM index `> 88` rejection
  - 440 Hz sine-wave IMA ADPCM encode/decode round-trip fidelity (**SNR = 34.3 dB**)
  - Multi-packet `uint16_t` sequence wraparound (`65535 → 0`)
  - `1,920`-frame prebuffering, 16 kHz → 48 kHz 3× linear upsampling, backlog cap (`4,800` frames), and `32,768`-frame ring wraparound (`46,080` stereo frames)
  - Runs automatically in GitHub Actions CI alongside C11/C++17 protocol header checks. See [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) for the byte-level 86 B packet layout and lock-free SPSC design.
- **Known Limitations**: Long-run battery endurance, 2-minute auto-cutoff edge cases, and multi-hour reconnect stability are still under extended testing; mic clarity varies with distance and ambient noise.

---

## License

Released under the [MIT License](./LICENSE).
