// SPDX-License-Identifier: MIT
#include "PageController.h"
#include <cstdlib>

namespace voicedial {
namespace {
constexpr uint32_t kDotActive = 0x64E9FFu;
constexpr uint32_t kDotInactive = 0x304452u;
}  // namespace

void PageController::onTouchPressed(int x, int y) {
  if (!tracking_) {
    tracking_ = true;
    startX_ = x;
    startY_ = y;
    maxDistSq_ = 0;
  }
  lastX_ = x;
  lastY_ = y;
  const int dx = x - startX_;
  const int dy = y - startY_;
  const int distSq = dx * dx + dy * dy;
  if (distSq > maxDistSq_) maxDistSq_ = distSq;
}

TouchGesture PageController::onTouchReleased() {
  TouchGesture result{};
  if (!tracking_) return result;
  tracking_ = false;
  result.startX = startX_;
  result.startY = startY_;
  result.endX = lastX_;
  result.endY = lastY_;

  const int dx = lastX_ - startX_;
  const int dy = lastY_ - startY_;
  const int absDx = std::abs(dx);
  const int absDy = std::abs(dy);

  if (absDx >= kSwipeMinDx && absDx * 10 > absDy * 14) {
    result.kind = dx < 0 ? GestureKind::SwipeLeft : GestureKind::SwipeRight;
    return result;
  }

  if (maxDistSq_ <= kTapMaxDistSq) {
    result.kind = GestureKind::Tap;
  }
  return result;
}

bool PageController::applySwipe(GestureKind kind) {
  if (kind == GestureKind::SwipeLeft && page_ == UiPage::Home) {
    page_ = UiPage::MacroDeck;
    return true;
  }
  if (kind == GestureKind::SwipeRight &&
      (page_ == UiPage::MacroDeck || page_ == UiPage::QuotaDetails)) {
    page_ = UiPage::Home;
    return true;
  }
  return false;
}

void PageController::drawPageIndicator(M5GFX& display) const {
  if (page_ == UiPage::QuotaDetails) return;
  const int activeIdx = page_ == UiPage::Home ? 0 : 1;
  display.startWrite();
  display.fillRect(212, 434, 42, 12, TFT_BLACK);
  for (int i = 0; i < 2; ++i) {
    const int cx = 225 + i * 16;
    display.fillCircle(cx, 440, i == activeIdx ? 4 : 3,
                       i == activeIdx ? kDotActive : kDotInactive);
  }
  display.endWrite();
}

}  // namespace voicedial
