// SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>

enum { BleMicSamples = 160, BleMicPacketSize = 86, BleMicMagic = 0xa1 };

static const int16_t bleMicSteps[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
    34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118,
    130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371,
    408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166,
    1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
    3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845,
    8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500,
    20350, 22385, 24623, 27086, 29794, 32767,
};

static inline int bleMicClamp(int value, int low, int high) {
  return value < low ? low : (value > high ? high : value);
}

static inline int16_t bleMicApply(uint8_t code, int* index, int32_t* predictor) {
  static const int8_t adjustment[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
  const int step = bleMicSteps[*index];
  int delta = step >> 3;
  if (code & 4) delta += step;
  if (code & 2) delta += step >> 1;
  if (code & 1) delta += step >> 2;
  *predictor = bleMicClamp(*predictor + ((code & 8) ? -delta : delta), -32768, 32767);
  *index = bleMicClamp(*index + adjustment[code & 7], 0, 88);
  return (int16_t)*predictor;
}
