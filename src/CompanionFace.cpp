// SPDX-License-Identifier: MIT
#include "CompanionFace.h"
#include <algorithm>

namespace voicedial {
namespace {
constexpr uint32_t kColorCyan = 0x64E9FFu;
constexpr uint32_t kColorPurple = 0xA78BFAu;
constexpr uint32_t kColorGreen = 0x5EF2B5u;
constexpr uint32_t kColorAmber = 0xFFB454u;
constexpr uint32_t kColorSleep = 0x587386u;
constexpr uint32_t kStartleDurationMs = 520;
constexpr uint32_t kFrameIntervalMs = 60;  // ~16.6 FPS partial redraw

uint32_t scaleColor(uint32_t rgb, uint8_t brightness) {
  if (brightness >= 255) return rgb;
  const uint32_t r = (((rgb >> 16) & 0xFFu) * brightness) / 255u;
  const uint32_t g = (((rgb >> 8) & 0xFFu) * brightness) / 255u;
  const uint32_t b = ((rgb & 0xFFu) * brightness) / 255u;
  return (r << 16) | (g << 8) | b;
}
}  // namespace

void CompanionFace::reset() {
  startedAtMs_ = 0;
  lastFrameMs_ = 0;
  speechPeak_ = 0;
  lastLevel_ = -1;
  lastBlink_ = false;
  lastLook_ = 0;
  lastPhase_ = 255;
  lastBrightness_ = 0;
  lastBadgePhase_ = 255;
}

void CompanionFace::triggerStartle(uint32_t nowMs) {
  startledUntilMs_ = nowMs + kStartleDurationMs;
}

bool CompanionFace::isStartled(uint32_t nowMs) const {
  return startledUntilMs_ != 0 && static_cast<int32_t>(startledUntilMs_ - nowMs) > 0;
}

int CompanionFace::levelForPeak(uint32_t peak) {
  constexpr uint32_t kThresholds[] = {520, 730, 1000, 1400, 1950, 2800};
  int level = 0;
  for (const auto threshold : kThresholds) {
    if (peak < threshold) break;
    ++level;
  }
  return level;
}

void CompanionFace::drawFullEyesAndMouth(M5GFX& display, FaceExpression expr, int level,
                                         bool blink, int lookOffset, uint8_t animPhase,
                                         uint8_t brightness) {
  uint32_t baseColor = 0xE8F6FCu;
  switch (expr) {
    case FaceExpression::Speaking: baseColor = kColorCyan; break;
    case FaceExpression::Working:  baseColor = kColorPurple; break;
    case FaceExpression::Done:     baseColor = kColorGreen; break;
    case FaceExpression::Sleeping: baseColor = kColorSleep; break;
    case FaceExpression::Startled: baseColor = kColorAmber; break;
    case FaceExpression::Idle:
    default:                       baseColor = 0xE8F6FCu; break;
  }
  const uint32_t ink = scaleColor(baseColor, brightness);

  display.startWrite();
  for (int eye = 0; eye < 2; ++eye) {
    const int baseX = 152 + eye * 162;
    const int x = baseX + lookOffset;
    const int y = 172;
    display.fillRect(baseX - 54, y - 62, 108, 124, TFT_BLACK);

    if (expr == FaceExpression::Sleeping) {
      display.drawArc(x, y + 6, 26, 20, 20, 160, ink);
    } else if (expr == FaceExpression::Done) {
      display.drawArc(x, y + 12, 28, 21, 200, 340, ink);
    } else if (expr == FaceExpression::Startled) {
      display.fillCircle(x, y, 30, ink);
      display.fillCircle(x, y, 11, TFT_BLACK);
    } else if (blink) {
      display.fillRoundRect(x - 28, y - 5, 56, 10, 5, ink);
    } else if (expr == FaceExpression::Working) {
      const int pulse = (animPhase % 2 == 0) ? 2 : 0;
      display.fillRoundRect(x - 22 - pulse, y - 30 - pulse, 44 + pulse * 2, 60 + pulse * 2, 20, ink);
      const int pupilDx = (animPhase == 0) ? -7 : (animPhase == 2 ? 7 : 0);
      const int pupilDy = (animPhase == 1) ? -7 : (animPhase == 3 ? 7 : 0);
      display.fillCircle(x + pupilDx, y + pupilDy, 8, TFT_BLACK);
    } else {
      const int lift = expr == FaceExpression::Speaking ? level * 2 : 0;
      display.fillRoundRect(x - 22, y - 34 - lift, 44, 68 + lift, 22, ink);
    }
  }

  display.fillRect(318, 94, 58, 50, TFT_BLACK);
  if (expr == FaceExpression::Sleeping) {
    const int floatY = (animPhase % 4) * 5;
    display.setTextDatum(middle_center);
    display.setTextSize(1);
    display.setTextColor(ink);
    display.drawString("Z", 336, 128 - floatY, &lgfx::fonts::FreeSansBold12pt7b);
    display.drawString("z", 356, 114 - floatY, &lgfx::fonts::FreeSansBold9pt7b);
  }

  display.fillRect(156, 266, 154, 102, TFT_BLACK);
  if (expr == FaceExpression::Speaking) {
    constexpr int kHeights[] = {8, 22, 36, 52, 68, 82, 94};
    const int clamped = std::max(0, std::min(6, level));
    const int h = kHeights[clamped];
    const int w = 72 + 8 * clamped;
    display.fillRoundRect(233 - w / 2, 272, w, h, h / 2, ink);
  } else if (expr == FaceExpression::Done) {
    display.drawArc(233, 274, 34, 27, 20, 160, ink);
  } else if (expr == FaceExpression::Working) {
    for (int i = 0; i < 3; ++i) {
      const int bounce = ((animPhase + i) % 3 == 0) ? -7 : 0;
      display.fillCircle(203 + i * 30, 304 + bounce, 7, ink);
    }
  } else if (expr == FaceExpression::Startled) {
    display.fillEllipse(233, 308, 18, 24, ink);
  } else if (expr == FaceExpression::Sleeping) {
    display.fillRoundRect(217, 302, 32, 6, 3, ink);
  } else {
    display.fillRoundRect(205, 300, 56, 8, 4, ink);
  }
  display.endWrite();
}

void CompanionFace::renderFullScreen(M5GFX& display, uint32_t nowMs, FaceExpression expression,
                                     uint32_t peakLevel, uint8_t brightness, bool forceRedraw) {
  if (startedAtMs_ == 0) startedAtMs_ = nowMs;
  if (peakLevel > speechPeak_) speechPeak_ = peakLevel;
  if (!forceRedraw && nowMs - lastFrameMs_ < kFrameIntervalMs) return;
  lastFrameMs_ = nowMs;

  const FaceExpression effective = isStartled(nowMs) ? FaceExpression::Startled : expression;
  const int level = effective == FaceExpression::Speaking ? levelForPeak(speechPeak_) : 0;
  speechPeak_ = 0;

  const bool blink = (effective == FaceExpression::Idle || effective == FaceExpression::Speaking) &&
                     ((nowMs - startedAtMs_) % 4100 >= 3930);
  int lookOffset = 0;
  if (effective == FaceExpression::Idle) {
    const uint32_t slot = (nowMs / 2200) % 4;
    lookOffset = (slot == 1) ? -12 : (slot == 3 ? 12 : 0);
  }
  const uint8_t animPhase = static_cast<uint8_t>((nowMs / 240) % 4);

  if (!forceRedraw && effective == lastExpr_ && level == lastLevel_ && blink == lastBlink_ &&
      lookOffset == lastLook_ && animPhase == lastPhase_ && brightness == lastBrightness_) {
    return;
  }

  lastExpr_ = effective;
  lastLevel_ = level;
  lastBlink_ = blink;
  lastLook_ = lookOffset;
  lastPhase_ = animPhase;
  lastBrightness_ = brightness;

  drawFullEyesAndMouth(display, effective, level, blink, lookOffset, animPhase, brightness);
}

void CompanionFace::renderCompactBadge(M5GFX& display, uint32_t nowMs, FaceExpression expression,
                                       bool forceRedraw) {
  const FaceExpression effective = isStartled(nowMs) ? FaceExpression::Startled : expression;
  const uint8_t phase = static_cast<uint8_t>((nowMs / 350) % 4);
  if (!forceRedraw && effective == lastBadgeExpr_ && phase == lastBadgePhase_) return;
  lastBadgeExpr_ = effective;
  lastBadgePhase_ = phase;

  constexpr int x = 350, y = 123, w = 58, h = 56;
  uint32_t accent = 0xE8F6FCu;
  if (effective == FaceExpression::Working) accent = kColorPurple;
  else if (effective == FaceExpression::Done) accent = kColorGreen;
  else if (effective == FaceExpression::Sleeping) accent = kColorSleep;
  else if (effective == FaceExpression::Startled) accent = kColorAmber;
  else if (effective == FaceExpression::Speaking) accent = kColorCyan;

  display.startWrite();
  display.fillRoundRect(x, y, w, h, 14, 0x0B141Bu);
  display.drawRoundRect(x, y, w, h, 14, effective == FaceExpression::Idle ? 0x263742u : accent);

  const int cx = x + w / 2;
  const int cy = y + 23;
  if (effective == FaceExpression::Sleeping) {
    display.drawFastHLine(cx - 13, cy, 8, accent);
    display.drawFastHLine(cx + 5, cy, 8, accent);
    display.setTextDatum(middle_center);
    display.setTextSize(1);
    display.setTextColor(accent);
    display.drawString((phase % 2 == 0) ? "zZ" : "Zz", cx, y + 42, &lgfx::fonts::FreeSansBold9pt7b);
  } else if (effective == FaceExpression::Done) {
    display.drawArc(cx - 10, cy + 2, 6, 4, 200, 340, accent);
    display.drawArc(cx + 10, cy + 2, 6, 4, 200, 340, accent);
    display.drawArc(cx, cy + 12, 9, 7, 20, 160, accent);
  } else if (effective == FaceExpression::Startled) {
    display.fillCircle(cx - 10, cy, 6, accent);
    display.fillCircle(cx + 10, cy, 6, accent);
    display.fillCircle(cx - 10, cy, 2, TFT_BLACK);
    display.fillCircle(cx + 10, cy, 2, TFT_BLACK);
    display.fillCircle(cx, cy + 15, 4, accent);
  } else {
    const int look = (effective == FaceExpression::Idle && phase == 1) ? -2
                   : (effective == FaceExpression::Idle && phase == 3 ? 2 : 0);
    const bool blink = (effective == FaceExpression::Idle && (nowMs % 4100 >= 3940));
    if (blink) {
      display.fillRect(cx - 13, cy - 1, 8, 3, accent);
      display.fillRect(cx + 5, cy - 1, 8, 3, accent);
    } else {
      display.fillRoundRect(cx - 13 + look, cy - 6, 8, 12, 4, accent);
      display.fillRoundRect(cx + 5 + look, cy - 6, 8, 12, 4, accent);
    }
    if (effective == FaceExpression::Working) {
      for (int i = 0; i < 3; ++i) {
        const int dy = ((phase + i) % 3 == 0) ? -2 : 0;
        display.fillCircle(cx - 8 + i * 8, cy + 15 + dy, 2, accent);
      }
    } else {
      display.fillRoundRect(cx - 8, cy + 14, 16, 3, 1, accent);
    }
  }
  display.endWrite();
}

}  // namespace voicedial
