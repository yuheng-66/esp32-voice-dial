// SPDX-License-Identifier: MIT
#pragma once
#include <M5Unified.h>
#include <array>
#include <stdint.h>

namespace voicedial {

enum class OrbitMode : uint8_t {
  Idle = 0,
  Recording,
  Working,
  Done,
  Sleeping,
};

class OrbitRenderer {
 public:
  static constexpr int kSegments = 48;
  static constexpr int kCenterX = 233;
  static constexpr int kCenterY = 233;
  static constexpr int kInnerRadius = 216;
  static constexpr int kMaxExtend = 12;
  static constexpr int kArcRadius = 207;
  static constexpr uint32_t kWarnRemainingMs = 15000;

  void reset();
  void render(M5GFX& display, uint32_t nowMs, OrbitMode mode,
              uint32_t peakLevel, uint32_t elapsedMs, uint32_t windowMs,
              bool forceRedraw = false);

 private:
  void initLut();
  void drawSegment(M5GFX& display, int index, uint8_t length, uint32_t color);
  void drawCountdownArc(M5GFX& display, int activeSteps, uint32_t color, bool forceRedraw);

  bool lutReady_ = false;
  float cosLut_[kSegments]{};
  float sinLut_[kSegments]{};
  std::array<uint8_t, kSegments> prevLen_{};
  std::array<uint32_t, kSegments> prevColor_{};
  int prevArcSteps_ = -1;
  uint32_t prevArcColor_ = 0;
  uint32_t lastFrameMs_ = 0;
};

}  // namespace voicedial
