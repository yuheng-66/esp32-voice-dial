// SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>
namespace usb_audio {
bool begin();
bool isStreaming();
uint32_t capturedBlocks();
uint32_t peakLevel();
}
