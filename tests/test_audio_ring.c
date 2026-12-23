// SPDX-License-Identifier: MIT
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "AudioRing.h"

static void build_valid_packet(uint8_t out[BleMicPacketSize], uint16_t seq, int16_t predictor, uint8_t index) {
    memset(out, 0, BleMicPacketSize);
    out[0] = BleMicMagic;
    out[1] = (uint8_t)(seq & 0xff);
    out[2] = (uint8_t)((seq >> 8) & 0xff);
    out[3] = (uint8_t)(predictor & 0xff);
    out[4] = (uint8_t)((predictor >> 8) & 0xff);
    out[5] = index;
}

static void test_decode_valid_and_invalid_packets(void) {
    uint8_t pkt[BleMicPacketSize];
    int16_t samples[BleMicSamples];
    uint16_t seq = 0;

    build_valid_packet(pkt, 42, 1024, 10);
    assert(bleMicDecode(pkt, BleMicPacketSize, samples, &seq) == true);
    assert(seq == 42);
    assert(samples[0] == 1024);

    // Truncated packet must be rejected
    assert(bleMicDecode(pkt, BleMicPacketSize - 1, samples, &seq) == false);

    // Wrong magic byte must be rejected
    pkt[0] = 0x00;
    assert(bleMicDecode(pkt, BleMicPacketSize, samples, &seq) == false);
    pkt[0] = BleMicMagic;

    // Out-of-bounds ADPCM step index (> 88) must be rejected
    pkt[5] = 89;
    assert(bleMicDecode(pkt, BleMicPacketSize, samples, &seq) == false);

    printf("[PASS] test_decode_valid_and_invalid_packets\n");
}

static void test_ring_prebuffer_and_upsampling(void) {
    // 640 mono 16 kHz samples -> 1920 stereo 48 kHz frames (exact PREBUFFER)
    int16_t mono[640];
    for (int i = 0; i < 640; ++i) {
        mono[i] = 16384; // 0.5f
    }

    // Push half first (< PREBUFFER): must render silence until primed
    bleMicRingPush(mono, 320);
    float pre_stereo[64];
    bleMicRingRender(pre_stereo, 32);
    for (int i = 0; i < 64; ++i) {
        assert(fabsf(pre_stereo[i]) < 1e-6f);
    }

    // Push remaining 320 samples -> total 1920 frames -> primed!
    bleMicRingPush(mono, 320);
    float stereo[2000 * 2];
    bleMicRingRender(stereo, 2000);

    // First 1920 stereo frames should match ~0.5f on both L and R
    for (int f = 0; f < 1920; ++f) {
        assert(fabsf(stereo[2 * f] - 0.5f) < 1e-4f);
        assert(fabsf(stereo[2 * f + 1] - 0.5f) < 1e-4f);
    }
    // Remaining 80 frames after draining must be silence
    for (int f = 1920; f < 2000; ++f) {
        assert(fabsf(stereo[2 * f]) < 1e-6f);
        assert(fabsf(stereo[2 * f + 1]) < 1e-6f);
    }

    printf("[PASS] test_ring_prebuffer_and_upsampling\n");
}

static void test_ring_backlog_protection(void) {
    // Push 2000 mono samples (6000 frames > MAX_BACKLOG 4800)
    int16_t ramp[2000];
    for (int i = 0; i < 2000; ++i) {
        ramp[i] = (i < 1000) ? 8192 : 24576; // 0.25f then 0.75f
    }
    bleMicRingPush(ramp, 2000);

    // Render should jump forward to the latest PREBUFFER (0.75f region)
    float out[64 * 2];
    bleMicRingRender(out, 64);
    assert(fabsf(out[0] - 0.75f) < 1e-3f);

    // Drain remainder cleanly
    float drain[1920 * 2];
    bleMicRingRender(drain, 1920);
    printf("[PASS] test_ring_backlog_protection\n");
}

int main(void) {
    test_decode_valid_and_invalid_packets();
    test_ring_prebuffer_and_upsampling();
    test_ring_backlog_protection();
    printf("All AudioRing & BleMicProtocol tests passed.\n");
    return 0;
}
