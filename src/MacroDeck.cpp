// SPDX-License-Identifier: MIT
#include "MacroDeck.h"

namespace voicedial {
namespace {
constexpr uint8_t kLeftShift = 1 << 1;
constexpr uint8_t kLeftCommand = 1 << 3;
constexpr uint8_t kHidEnter = 0x28;
constexpr uint8_t kHidKeyP = 0x13;
constexpr uint8_t kHidKeyN = 0x11;
constexpr uint8_t kHidSlash = 0x38;

constexpr uint32_t kPanelColor = 0x0B141Bu;
constexpr uint32_t kActiveBg = 0x163140u;
constexpr uint32_t kMutedText = 0x8BA5B5u;
}  // namespace

MacroDeck::MacroDeck()
    : keys_{{
          {"Accept", "Cmd+Enter", kLeftCommand, kHidEnter, 0x5EF2B5u},
          {"Palette", "Cmd+Shift+P", static_cast<uint8_t>(kLeftCommand | kLeftShift), kHidKeyP, 0xFFB454u},
          {"New Chat", "Cmd+N", kLeftCommand, kHidKeyN, 0x64E9FFu},
          {"Comment", "Cmd+/", kLeftCommand, kHidSlash, 0xA78BFAu},
      }} {}

void MacroDeck::setSlot(size_t index, const MacroKey& key) {
  if (index < kSlotCount) keys_[index] = key;
}

MacroDeck::Rect MacroDeck::slotRect(size_t index) {
  constexpr int w = 144;
  constexpr int h = 92;
  const int col = static_cast<int>(index % 2);
  const int row = static_cast<int>(index / 2);
  const int cx = col == 0 ? 152 : 314;
  const int cy = row == 0 ? 186 : 296;
  return {cx - w / 2, cy - h / 2, w, h};
}

void MacroDeck::drawKey(M5GFX& display, size_t index, bool active) const {
  if (index >= kSlotCount) return;
  const auto& key = keys_[index];
  const auto rect = slotRect(index);
  const int cx = rect.x + rect.w / 2;
  const int cy = rect.y + rect.h / 2;

  display.startWrite();
  display.fillRoundRect(rect.x, rect.y, rect.w, rect.h, 18, active ? kActiveBg : kPanelColor);
  display.drawRoundRect(rect.x, rect.y, rect.w, rect.h, 18, active ? 0xFFFFFFu : key.accentColor);
  display.fillCircle(rect.x + 16, rect.y + 16, 4, key.accentColor);

  display.setTextDatum(middle_center);
  display.setTextSize(1);
  display.setTextColor(0xFFFFFFu);
  display.drawString(key.label, cx, cy - 6, &lgfx::fonts::FreeSansBold12pt7b);

  display.setTextColor(kMutedText);
  display.drawString(key.hint, cx, cy + 20, &lgfx::fonts::FreeSansBold9pt7b);
  display.endWrite();
}

void MacroDeck::drawPage(M5GFX& display, int activeIndex) const {
  display.startWrite();
  display.fillScreen(TFT_BLACK);
  display.setTextDatum(middle_center);
  display.setTextSize(1);
  display.setTextColor(0xE6F2F8u);
  display.drawString("Vibe Macro Deck", 233, 64, &lgfx::fonts::FreeSansBold12pt7b);
  display.setTextColor(kMutedText);
  display.drawString("BLE HID Shortcuts", 233, 88, &lgfx::fonts::FreeSansBold9pt7b);
  display.drawString("Swipe right for Home ->", 233, 392, &lgfx::fonts::FreeSansBold9pt7b);
  display.endWrite();

  for (size_t i = 0; i < kSlotCount; ++i) {
    drawKey(display, i, static_cast<int>(i) == activeIndex);
  }
}

int MacroDeck::hitTest(int x, int y) const {
  for (size_t i = 0; i < kSlotCount; ++i) {
    const auto r = slotRect(i);
    if (x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

}  // namespace voicedial
