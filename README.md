# VoiceDial

> **A pocket wireless voice controller, BLE HID macro pad, and AI quota companion built on ESP32-S3-Touch-AMOLED-1.75C and a native macOS Swift / Core Audio receiver.**

![CI](https://github.com/yuheng-66/esp32-voice-dial/actions/workflows/ci.yml/badge.svg)
![ESP32-S3](https://img.shields.io/badge/Hardware-ESP32--S3%20AMOLED%201.75%22-black)
![BLE HID + GATT](https://img.shields.io/badge/Wireless-BLE%20HID%20%2B%20IMA%20ADPCM-blue)
![macOS Swift](https://img.shields.io/badge/macOS-Swift%20%2B%20Core%20Audio-orange)
![License: MIT](https://img.shields.io/badge/License-MIT-green)

<p align="center">
  <img src="demo/voicedial-cinetic.gif" width="820" alt="VoiceDial v2 30-second Cinetic demo: BLE voice dictation, in-place AI rewrite, Vibe Macro Deck, AI Quota HUD, and verified DSP metrics">
</p>

<p align="center">
  <strong><a href="https://yuheng-66.github.io/esp32-voice-dial/">🌐 Live Simulator</a></strong>
  &nbsp;·&nbsp;
  <strong><a href="demo/voicedial-cinetic.mp4">🎬 30s Launch Film (MP4)</a></strong>
  &nbsp;·&nbsp;
  <strong><a href="https://yuheng-66.github.io/esp32-voice-dial/launch.html">▶ Interactive 60fps Player</a></strong>
  &nbsp;·&nbsp;
  <strong><a href="docs/ARCHITECTURE.md">📐 Architecture</a></strong>
</p>

---

## Features

- **One-Tap Wireless Voice & AI Rewrite**: Tap **Mic** to stream encrypted 16 kHz BLE audio into macOS with a 48-tick ice-cyan audio orbit and 120s amber countdown safeguard; tap **GPT** (`Right Cmd+Shift`) to restructure prose in place and **Enter** to commit.
- **6-State Companion Face & Safe Wake**: Reactive speaking face, purple AI-working orbit, green completion smile, 45s idle sleep, and tap-to-wake startle guard that prevents accidental key presses.
- **Swipeable Vibe Macro Deck**: Swipe horizontally to access 4 BLE HID coding shortcuts (`Accept ⌘↵`, `Palette ⌘⇧P`, `New Chat ⌘N`, `Comment ⌘/`), locked during active dictation to avoid mis-triggers.
- **Live AI Quota HUD**: Compact header bars expand into a 4-card breakdown (`Codex`, `Gemini A/B`, `Grok`) with `Weekly` / `5 Hours` toggle, low-quota alerts (`<20%` amber, `<10%` red), and clear distinction between `0%` and offline (`--`).

---

## Real Hardware Proof

<p align="center">
  <img src="demo/hardware-demo.gif" width="280" alt="Waveshare ESP32-S3-Touch-AMOLED-1.75C real hardware voice capture">
</p>

*Unedited capture on Waveshare ESP32-S3-Touch-AMOLED-1.75C showing v1 live hardware voice animation; the v2 Orbit UI firmware is compile-verified and validated via the virtual-clock simulator.*

---

## Technical & Academic Depth

| Dimension | Specification & Measured Result |
| --- | --- |
| **Wire Protocol** | `86 B` encrypted BLE GATT frame, 160 PCM samples / 10 ms @ 16 kHz, 4:1 IMA ADPCM |
| **Audio Fidelity** | 440 Hz round-trip **SNR = 34.3 dB**, bounds-checked step index `0..88` |
| **Real-Time Concurrency** | Lock-free C11 `_Atomic` SPSC ring buffer, `32,768` samples, `1,920`-frame prebuffer, `4,800`-frame backlog cap |
| **DSP Resampling** | `16 kHz → 48 kHz` 3× linear upsampling to stereo Core Audio `BlackHole 2ch` |
| **Embedded Footprint** | `~46.5 KiB` static RAM / `1.16 MiB` Flash, partial redraw `≥15 FPS` |
| **Verification** | GitHub Actions CI `-Wall -Wextra -Werror` C11/C++17 headers + `uint16_t` wraparound + virtual-clock simulator tests |

See [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) for the byte-level packet layout, SPSC ring-buffer synchronization, and optional macOS telemetry providers.

---

## Quick Start

**Requirements**: Waveshare ESP32-S3-Touch-AMOLED-1.75C · [PlatformIO Core](https://platformio.org/) · macOS 13+ with Xcode CLT & [BlackHole 2ch](https://existential.audio/blackhole/).

```bash
make test                                              # 1. Run offline C11 codec & ring-buffer tests
make firmware                                          # 2. Build ESP32-S3 firmware (pio run -e touch-ble-keyboard-ble-mic)
make mac-app && ./mac-ble-mic/install-agent.sh         # 3. Build & install macOS BLE receiver (pair "S3 Wireless Mic Keys")
```

Run `make demo` to launch the interactive dual-screen simulator locally.

---

## License

Released under the [MIT License](./LICENSE).
