// SPDX-License-Identifier: MIT
#pragma once
#include <Arduino.h>
#include <driver/i2c.h>
#include <lgfx/v1/platforms/common.hpp>

namespace board_mic_codec {
inline bool powerMicrophones() {
  constexpr int bus = I2C_NUM_1;
  constexpr int address = 0x34;
  constexpr int clock = 400000;
  const auto chip = lgfx::i2c::readRegister8(bus, address, 0x03, clock);
  if (!chip.has_value() || chip.value() != 0x4a) return false;

  // The Waveshare schematic connects analog audio to AXP2101 ALDO1.
  // Preserve the other LDO enables and the upper bits of the voltage register.
  return lgfx::i2c::writeRegister8(bus, address, 0x92, 0x1c, 0xe0, clock).has_value()
      && lgfx::i2c::writeRegister8(bus, address, 0x90, 0x01, 0xfe, clock).has_value();
}

inline bool configureCodec() {
  bool ok = true;
  auto reg = [&](uint8_t a, uint8_t v) {
    ok = lgfx::i2c::writeRegister8(I2C_NUM_1, 0x40, a, v, 0, 400000).has_value() && ok;
  };
  reg(0x00, 0xFF); delay(10); reg(0x00, 0x41);
  reg(0x01, 0x3F); reg(0x09, 0x30); reg(0x0A, 0x30);
  reg(0x23, 0x2A); reg(0x22, 0x0A); reg(0x21, 0x2A); reg(0x20, 0x0A);
  // 12.288MHz MCLK / 48kHz = 256. Same divider ratio as tested 16k capture.
  reg(0x02, 0xC1); reg(0x03, 0x00); reg(0x04, 0x01); reg(0x05, 0x00);
  reg(0x07, 0x20); reg(0x08, 0x10); reg(0x11, 0x60); reg(0x12, 0x00);
  reg(0x40, 0xC3); reg(0x41, 0x70); reg(0x42, 0x70);
  for (uint8_t r = 0x43; r <= 0x46; ++r) reg(r, 0x1A);
  reg(0x47, 0x00); reg(0x48, 0x00); reg(0x49, 0xFF); reg(0x4A, 0xFF);
  reg(0x4B, 0x00); reg(0x4C, 0xFF); reg(0x06, 0x00);
  reg(0x40, 0x43); reg(0x01, 0x34); reg(0x00, 0x71); delay(50);
  reg(0x00, 0x41); delay(50);
  return ok;
}

}  // namespace board_mic_codec
