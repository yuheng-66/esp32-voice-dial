// SPDX-License-Identifier: MIT
#include "OrbitRenderer.h"
#include <algorithm>
#include <cmath>

namespace voicedial {
namespace {
constexpr uint32_t kColorCyan = 0x64E9FFu;
constexpr uint32_t kColorCyanMajor = 0x9AF2FFu;
constexpr uint32_t kColorPurple = 0xA78BFAu;
constexpr uint32_t kColorGreen = 0x5EF2B5u;
constexpr uint32_t kColorAmber = 0xFFB454u;
constexpr uint32_t kColorSleep = 0x1E2E39u;
constexpr uint32_t kColorIdleMinor = 0x203846u;
constexpr uint32_t kColorIdleMajor = 0x3D7184u;
constexpr uint32_t kArcTrack = 0x15222Cu;
constexpr uint32_t kFrameIntervalMs = 55;  // ~18 FPS partial redraw target
constexpr float kTwoPi = 6.28318530718f;
constexpr float kHalfPi = 1.57079632679f;
}  // namespace

void OrbitRenderer::initLut() {
  if (lutReady_) return;
  for (int i = 0; i < kSegments; ++i) {
    const float angle = (static_cast<float>(i) / kSegments) * kTwoPi - kHalfPi;
    cosLut_[i] = cosf(angle);
    sinLut_[i] = sinf(angle);
  }
  lutReady_ = true;
}

void OrbitRenderer::reset() {
  prevLen_.fill(0);
  prevColor_.fill(0);
  prevArcSteps_ = -1;
  prevArcColor_ = 0;
  lastFrameMs_ = 0;
}

void OrbitRenderer::drawSegment(M5GFX& display, int index, uint8_t length, uint32_t color) {
  const float c = cosLut_[index];
  const float s = sinLut_[index];
  const int x1 = kCenterX + static_cast<int>(c * kInnerRadius);
  const int y1 = kCenterY + static_cast<int>(s * kInnerRadius);
  const int prevR = kInnerRadius + 2 + prevLen_[index];
  const int nextR = kInnerRadius + 2 + length;

  if (prevLen_[index] > 0 && (length < prevLen_[index] || color != prevColor_[index])) {
    const int px2 = kCenterX + static_cast<int>(c * prevR);
    const int py2 = kCenterY + static_cast<int>(s * prevR);
    display.drawWideLine(x1, y1, px2, py2, 2.7f, TFT_BLACK);
  }
  if (length > 0) {
    const int nx2 = kCenterX + static_cast<int>(c * nextR);
    const int ny2 = kCenterY + static_cast<int>(s * nextR);
    display.drawWideLine(x1, y1, nx2, ny2, (index % 4 == 0) ? 2.5f : 2.0f, color);
  }
  prevLen_[index] = length;
  prevColor_[index] = color;
}

void OrbitRenderer::drawCountdownArc(M5GFX& display, int activeSteps, uint32_t color, bool forceRedraw) {
  if (!forceRedraw && activeSteps == prevArcSteps_ && color == prevArcColor_) return;
  if (activeSteps < 0) {
    if (prevArcSteps_ >= 0) {
      display.drawArc(kCenterX, kCenterY, kArcRadius + 1, kArcRadius - 1, 0, 360, TFT_BLACK);
      prevArcSteps_ = -1;
      prevArcColor_ = 0;
    }
    return;
  }

  const bool fullRedraw = forceRedraw || prevArcSteps_ < 0 || color != prevArcColor_;
  if (fullRedraw) {
    display.drawArc(kCenterX, kCenterY, kArcRadius + 1, kArcRadius - 1, 0, 360, kArcTrack);
    if (activeSteps > 0) {
      const float endDeg = (360.0f * activeSteps) / kSegments;
      display.drawArc(kCenterX, kCenterY, kArcRadius + 1, kArcRadius - 1, 270.0f, 270.0f + endDeg, color);
    }
  } else if (activeSteps < prevArcSteps_) {
    const float fromDeg = 270.0f + (360.0f * activeSteps) / kSegments;
    const float toDeg = 270.0f + (360.0f * prevArcSteps_) / kSegments;
    display.drawArc(kCenterX, kCenterY, kArcRadius + 1, kArcRadius - 1, fromDeg, toDeg, kArcTrack);
  } else if (activeSteps > prevArcSteps_) {
    const float fromDeg = 270.0f + (360.0f * prevArcSteps_) / kSegments;
    const float toDeg = 270.0f + (360.0f * activeSteps) / kSegments;
    display.drawArc(kCenterX, kCenterY, kArcRadius + 1, kArcRadius - 1, fromDeg, toDeg, color);
  }

  prevArcSteps_ = activeSteps;
  prevArcColor_ = color;
}

void OrbitRenderer::render(M5GFX& display, uint32_t nowMs, OrbitMode mode,
                           uint32_t peakLevel, uint32_t elapsedMs, uint32_t windowMs,
                           bool forceRedraw) {
  initLut();
  if (!forceRedraw && nowMs - lastFrameMs_ < kFrameIntervalMs) return;
  lastFrameMs_ = nowMs;

  const uint32_t remainingMs = windowMs > elapsedMs ? windowMs - elapsedMs : 0;
  const bool warn = mode == OrbitMode::Recording && remainingMs <= kWarnRemainingMs;

  const float normPeak = std::min(1.0f, static_cast<float>(peakLevel) / 3200.0f);
  const float phase = static_cast<float>(nowMs % 60000) * 0.006f;
  const int spinHead = static_cast<int>((nowMs / 45) % kSegments);

  display.startWrite();
  for (int i = 0; i < kSegments; ++i) {
    const bool major = (i % 4 == 0);
    uint8_t targetLen = major ? 5 : 2;
    uint32_t segColor = major ? kColorIdleMajor : kColorIdleMinor;

    if (mode == OrbitMode::Recording) {
      const float wave = 0.5f + 0.5f * sinf(phase * 1.9f + i * 0.52f);
      const float level = 0.16f + normPeak * (0.45f + 0.55f * wave);
      targetLen = static_cast<uint8_t>(2 + std::min(1.0f, level) * (kMaxExtend - 2));
      segColor = warn ? kColorAmber : (major ? kColorCyanMajor : kColorCyan);
    } else if (mode == OrbitMode::Working) {
      const int dist = (i - spinHead + kSegments) % kSegments;
      targetLen = dist < 12 ? static_cast<uint8_t>(2 + (12 - dist) * (kMaxExtend - 3) / 12) : (major ? 4 : 2);
      segColor = dist < 12 ? kColorPurple : kColorIdleMinor;
    } else if (mode == OrbitMode::Done) {
      const float pulse = 0.5f + 0.5f * sinf(phase);
      targetLen = static_cast<uint8_t>((major ? 5 : 3) + pulse * 4.0f);
      segColor = kColorGreen;
    } else if (mode == OrbitMode::Sleeping) {
      targetLen = major ? 3 : 1;
      segColor = kColorSleep;
    }

    if (forceRedraw || targetLen != prevLen_[i] || segColor != prevColor_[i]) {
      drawSegment(display, i, targetLen, segColor);
    }
  }

  if (mode == OrbitMode::Recording && windowMs > 0) {
    const int steps = static_cast<int>((static_cast<uint64_t>(remainingMs) * kSegments + windowMs - 1) / windowMs);
    drawCountdownArc(display, std::max(0, std::min(kSegments, steps)),
                     warn ? kColorAmber : kColorCyan, forceRedraw);
  } else {
    drawCountdownArc(display, -1, 0, forceRedraw);
  }
  display.endWrite();
}

}  // namespace voicedial
