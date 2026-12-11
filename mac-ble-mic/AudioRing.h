#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "BleMicProtocol.h"

bool bleMicDecode(const uint8_t* frame, size_t size, int16_t* samples, uint16_t* sequence);
void bleMicRingPush(const int16_t* samples, uint32_t count);
void bleMicRingRender(float* stereo, uint32_t frames);
