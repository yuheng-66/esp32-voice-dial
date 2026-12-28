// SPDX-License-Identifier: MIT
#pragma once
#include <M5Unified.h>
#include <array>
#include <stdint.h>

namespace voicedial {

struct MacroKey {
  const char* label;
  const char* hint;
  uint8_t modifiers;
  uint8_t key;
  uint32_t accentColor;
};

class MacroDeck {
 public:
  static constexpr size_t kSlotCount = 4;

  MacroDeck();

  void setSlot(size_t index, const MacroKey& key);
  const MacroKey& slot(size_t index) const { return keys_[index]; }

  void drawPage(M5GFX& display, int activeIndex = -1) const;
  void drawKey(M5GFX& display, size_t index, bool active) const;
  int hitTest(int x, int y) const;

 private:
  struct Rect {
    int x;
    int y;
    int w;
    int h;
  };
  static Rect slotRect(size_t index);

  std::array<MacroKey, kSlotCount> keys_{};
};

}  // namespace voicedial
