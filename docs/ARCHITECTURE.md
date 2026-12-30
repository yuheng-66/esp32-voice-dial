# VoiceDial Architecture & Wire Protocol

This document describes the end-to-end audio streaming, BLE HID control, and macOS Core Audio bridge behind **VoiceDial**.

---

## System Overview

```mermaid
flowchart LR
    MIC["ES7210 / Onboard Mic\n16 kHz · 16-bit Mono"] --> ENC["IMA ADPCM Encoder\n4:1 Compression (160 samples -> 86 B)"]
    ENC --> GATT["Encrypted BLE GATT\nAudio Notify Characteristic"]
    TOUCH["1.75\" AMOLED Touch\n466×466 (CST9217)"] --> HID["BLE HID Keyboard\nRight Cmd / Cmd+Shift / Enter"]
    GATT --> MAC["macOS Swift Receiver\nCoreBluetooth + AudioRing.c"]
    MAC --> RING["Lock-Free SPSC Ring\n16 kHz -> 48 kHz Linear 3×"]
    RING --> BH["BlackHole 2ch\nVirtual Mic Input"]
    BH --> APP["Dictation / Typeless\n& Mac Editor"]
    HID --> APP
    TELEM["Mac Quota Poller\nCodex · Gemini · Grok"] -.->|"BLE Telemetry Write"| TOUCH
```

---

## 1. BLE Audio Packet Layout (`include/BleMicProtocol.h`)

Each GATT notification carries **160 mono 16 kHz PCM samples (10 ms of audio)** compressed into **86 bytes** (~68.8 kbps over BLE, leaving headroom for HID events and telemetry):

| Byte Offset | Size | Field | Description |
| --- | --- | --- | --- |
| `0` | 1 B | `magic` | Fixed frame sync marker `0xA1` (`BleMicMagic`) |
| `1..2` | 2 B | `sequence` | Little-endian `uint16_t` monotonic packet counter |
| `3..4` | 2 B | `predictor` | Little-endian `int16_t` initial IMA ADPCM sample (`samples[0]`) |
| `5` | 1 B | `step_index` | Initial IMA ADPCM step table index (`0..88`; values `> 88` rejected) |
| `6..85` | 80 B | `nibbles` | 159 packed 4-bit IMA ADPCM delta codes (low nibble = odd sample, high nibble = even sample) |

---

## 2. Lock-Free SPSC Audio Ring (`mac-ble-mic/AudioRing.c`)

To bridge the asynchronous CoreBluetooth delegate queue (producer) and the real-time Core Audio render callback (consumer) without mutex contention:

- **Capacity**: `32,768` (`1 << 15`) float samples with power-of-two bitmasking (`& (CAPACITY - 1)`).
- **Synchronization**: C11 `_Atomic uint32_t readAt` and `writeAt` with `memory_order_acquire` / `memory_order_release` semantics.
- **3× Upsampling**: Each 16 kHz mono sample is linearly interpolated into 3 frames at 48 kHz and mirrored to stereo L/R for `BlackHole 2ch`.
- **Jitter & Backlog Bounds**:
  - `PREBUFFER = 1,920` frames (40 ms at 48 kHz) prevents initial underrun clicks.
  - `MAX_BACKLOG = 4,800` frames (100 ms) caps worst-case latency by advancing `readAt` to `writeAt - PREBUFFER` if BLE bursts arrive late.

---

## 3. BLE HID Shortcut Map (`src/main.cpp`)

| On-Screen Button | Position (466×466) | HID Report | Purpose |
| --- | --- | --- | --- |
| **Mic** | `(233, 182)` | `Right Cmd` (`0x80`) | Start/stop voice dictation (triggered only after first valid audio packet) |
| **GPT** | `(142, 301)` | `Right Cmd + Right Shift` (`0xA0`) | Invoke AI text transform on highlighted Mac text |
| **Enter** | `(324, 301)` | `Enter` (`0x28`) | Commit formatted text / submit prompt |

---

## 4. VoiceDial Orbit v2 UI & Optional Telemetry

- **Orbit Ring & 6-State Companion**: Pure-black AMOLED (`#000000`) renders a 48-tick ice-cyan Voice Orbit driven by onboard microphone peak levels (`≥15 FPS` partial redraw), a 120s countdown arc that turns amber (`#FFB454`) in the final 15s, and a 6-state Companion Face with 45s idle sleep and tap-to-wake mistap suppression.
- **Vibe Macro Deck**: Horizontal swipe (locked while recording) switches to 4 BLE HID coding shortcuts (`Accept Cmd+Enter`, `Palette Cmd+Shift+P`, `New Chat Cmd+N`, `Comment Cmd+/`).
- **Optional macOS Telemetry Poller**: Codex & agent activity (local OpenMausBot HTTP API), Gemini A/B (isolated Antigravity CLI profiles), and Grok (CodexBar CLI). Every provider is optional and degrades gracefully to `--`, clearly distinguished from `0%` exhausted quota.
