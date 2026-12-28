// SPDX-License-Identifier: MIT
#pragma once
#include <M5Unified.h>
#include <stdint.h>

namespace voicedial {

enum class UiPage : uint8_t {
  Home = 0,
  MacroDeck,
  QuotaDetails,
};

enum class GestureKind : uint8_t {
  None = 0,
  Tap,
  SwipeLeft,
  SwipeRight,
};

struct TouchGesture {
  GestureKind kind = GestureKind::None;
  int startX = 0;
  int startY = 0;
  int endX = 0;
  int endY = 0;
};

class PageController {
 public:
  static constexpr int kSwipeMinDx = 56;
  static constexpr int kTapMaxDistSq = 24 * 24;

  UiPage currentPage() const { return page_; }
  void setPage(UiPage nextPage) { page_ = nextPage; }

  void onTouchPressed(int x, int y);
  TouchGesture onTouchReleased();

  bool applySwipe(GestureKind kind);
  void drawPageIndicator(M5GFX& display) const;

 private:
  UiPage page_ = UiPage::Home;
  bool tracking_ = false;
  int startX_ = 0;
  int startY_ = 0;
  int lastX_ = 0;
  int lastY_ = 0;
  int maxDistSq_ = 0;
};

}  // namespace voicedial
