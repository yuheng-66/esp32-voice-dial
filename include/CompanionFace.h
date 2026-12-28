// SPDX-License-Identifier: MIT
#pragma once
#include <M5Unified.h>
#include <stdint.h>

namespace voicedial {

enum class FaceExpression : uint8_t {
  Idle = 0,
  Speaking,
  Working,
  Done,
  Sleeping,
  Startled,
};

class CompanionFace {
 public:
  void reset();
  void triggerStartle(uint32_t nowMs);
  bool isStartled(uint32_t nowMs) const;

  void renderFullScreen(M5GFX& display, uint32_t nowMs, FaceExpression expression,
                        uint32_t peakLevel, uint8_t brightness = 255,
                        bool forceRedraw = false);

  void renderCompactBadge(M5GFX& display, uint32_t nowMs, FaceExpression expression,
                          bool forceRedraw = false);

  static int levelForPeak(uint32_t peak);

 private:
  void drawFullEyesAndMouth(M5GFX& display, FaceExpression expr, int level,
                            bool blink, int lookOffset, uint8_t animPhase,
                            uint8_t brightness);

  uint32_t startledUntilMs_ = 0;
  uint32_t startedAtMs_ = 0;
  uint32_t lastFrameMs_ = 0;
  uint32_t speechPeak_ = 0;
  FaceExpression lastExpr_ = FaceExpression::Idle;
  int lastLevel_ = -1;
  bool lastBlink_ = false;
  int lastLook_ = 0;
  uint8_t lastPhase_ = 255;
  uint8_t lastBrightness_ = 0;
  FaceExpression lastBadgeExpr_ = FaceExpression::Startled;
  uint8_t lastBadgePhase_ = 255;
};

}  // namespace voicedial
