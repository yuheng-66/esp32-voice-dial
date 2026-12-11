#include "AudioRing.h"
#include <stdatomic.h>

#define CAPACITY (1u << 15)
#define PREBUFFER 1920u
#define MAX_BACKLOG 4800u
static float ring[CAPACITY];
static _Atomic uint32_t readAt;
static _Atomic uint32_t writeAt;
// Accessed only by the single CoreAudio render callback.
static bool primed;

bool bleMicDecode(const uint8_t* frame, size_t size, int16_t* samples, uint16_t* sequence) {
    if (size != BleMicPacketSize || frame[0] != BleMicMagic || frame[5] > 88) return false;
    *sequence = (uint16_t)(frame[1] | frame[2] << 8);
    int32_t predictor = (int16_t)(frame[3] | frame[4] << 8);
    int index = frame[5];
    samples[0] = (int16_t)predictor;
    for (int i = 1; i < BleMicSamples; ++i) {
        const uint8_t packed = frame[6 + (i - 1) / 2];
        samples[i] = bleMicApply((i & 1) ? packed & 15 : packed >> 4, &index, &predictor);
    }
    return true;
}

void bleMicRingPush(const int16_t* samples, uint32_t count) {
    // The producer is one BLE delegate queue. BlackHole runs at 48 kHz, so
    // interpolate three frames per 16 kHz microphone sample.
    uint32_t write = atomic_load_explicit(&writeAt, memory_order_relaxed);
    const uint32_t read = atomic_load_explicit(&readAt, memory_order_acquire);
    if (count * 3 > CAPACITY - (write - read)) return;

    for (uint32_t i = 0; i < count; ++i) {
        const float start = samples ? samples[i] / 32768.0f : 0;
        const float finish = samples && i + 1 < count ? samples[i + 1] / 32768.0f : start;
        for (int j = 0; j < 3; ++j) {
            ring[write++ & (CAPACITY - 1)] = start + (finish - start) * (j / 3.0f);
        }
    }
    atomic_store_explicit(&writeAt, write, memory_order_release);
}

void bleMicRingRender(float* stereo, uint32_t frames) {
    uint32_t read = atomic_load_explicit(&readAt, memory_order_relaxed);
    const uint32_t write = atomic_load_explicit(&writeAt, memory_order_acquire);
    const uint32_t available = write - read;
    if (available >= PREBUFFER) primed = true;
    if (available > MAX_BACKLOG) read = write - PREBUFFER;

    for (uint32_t f = 0; f < frames; ++f) {
        const float value = primed && read != write ? ring[read++ & (CAPACITY - 1)] : 0;
        stereo[2 * f] = value;
        stereo[2 * f + 1] = value;
    }
    if (read == write) primed = false;
    atomic_store_explicit(&readAt, read, memory_order_release);
}
