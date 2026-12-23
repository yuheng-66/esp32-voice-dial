// SPDX-License-Identifier: MIT
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "AudioRing.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static void build_valid_packet(uint8_t out[BleMicPacketSize], uint16_t seq, int16_t predictor, uint8_t index) {
    memset(out, 0, BleMicPacketSize);
    out[0] = BleMicMagic;
    out[1] = (uint8_t)(seq & 0xff);
    out[2] = (uint8_t)((seq >> 8) & 0xff);
    out[3] = (uint8_t)(predictor & 0xff);
    out[4] = (uint8_t)((predictor >> 8) & 0xff);
    out[5] = index;
}

static uint8_t adpcm_encode_nibble(int16_t sample, int* index, int32_t* predictor) {
    int diff = (int)sample - (int)*predictor;
    uint8_t code = 0;
    if (diff < 0) {
        code = 8;
        diff = -diff;
    }
    int step = bleMicSteps[*index];
    if (diff >= step) { code |= 4; diff -= step; }
    step >>= 1;
    if (diff >= step) { code |= 2; diff -= step; }
    step >>= 1;
    if (diff >= step) { code |= 1; }
    (void)bleMicApply(code, index, predictor);
    return code;
}

static void encode_adpcm_packet(const int16_t pcm[BleMicSamples], uint16_t seq, uint8_t out[BleMicPacketSize]) {
    int32_t predictor = pcm[0];
    int index = 45;
    build_valid_packet(out, seq, (int16_t)predictor, (uint8_t)index);
    for (int i = 1; i < BleMicSamples; ++i) {
        uint8_t nib = adpcm_encode_nibble(pcm[i], &index, &predictor);
        size_t byte_idx = 6 + (size_t)(i - 1) / 2;
        if (i & 1) {
            out[byte_idx] |= (nib & 0x0f);
        } else {
            out[byte_idx] |= (uint8_t)((nib & 0x0f) << 4);
        }
    }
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

static void test_adpcm_sine_wave_roundtrip_fidelity(void) {
    int16_t input[BleMicSamples];
    for (int i = 0; i < BleMicSamples; ++i) {
        double phase = 2.0 * M_PI * 440.0 * (double)i / 16000.0;
        input[i] = (int16_t)(12000.0 * sin(phase));
    }

    uint8_t pkt[BleMicPacketSize];
    encode_adpcm_packet(input, 7, pkt);

    int16_t decoded[BleMicSamples];
    uint16_t seq = 0;
    assert(bleMicDecode(pkt, BleMicPacketSize, decoded, &seq) == true);
    assert(seq == 7);

    double sig_pow = 0.0;
    double err_pow = 0.0;
    for (int i = 0; i < BleMicSamples; ++i) {
        double s = (double)input[i];
        double e = (double)input[i] - (double)decoded[i];
        sig_pow += s * s;
        err_pow += e * e;
    }
    double snr_db = 10.0 * log10(sig_pow / (err_pow + 1e-9));
    assert(snr_db > 25.0);
    printf("[PASS] test_adpcm_sine_wave_roundtrip_fidelity (SNR = %.1f dB)\n", snr_db);
}

static void test_multi_packet_sequence_continuity(void) {
    uint8_t pkt[BleMicPacketSize];
    int16_t samples[BleMicSamples];
    uint16_t expected = 65530;

    for (int k = 0; k < 12; ++k) {
        uint16_t seq_in = (uint16_t)(expected + k);
        build_valid_packet(pkt, seq_in, (int16_t)(k * 100), 5);
        uint16_t seq_out = 0;
        assert(bleMicDecode(pkt, BleMicPacketSize, samples, &seq_out) == true);
        assert(seq_out == seq_in);
    }
    printf("[PASS] test_multi_packet_sequence_continuity (uint16 wrap 65535 -> 0)\n");
}

static void test_ring_prebuffer_and_upsampling(void) {
    int16_t mono[640];
    for (int i = 0; i < 640; ++i) mono[i] = 16384; // 0.5f

    // Push half first (< PREBUFFER 1920 frames): must render silence until primed
    bleMicRingPush(mono, 320);
    float pre_stereo[64];
    bleMicRingRender(pre_stereo, 32);
    for (int i = 0; i < 64; ++i) assert(fabsf(pre_stereo[i]) < 1e-6f);

    // Push remaining 320 samples -> 1920 frames -> primed
    bleMicRingPush(mono, 320);
    float stereo[2000 * 2];
    bleMicRingRender(stereo, 2000);

    for (int f = 0; f < 1920; ++f) {
        assert(fabsf(stereo[2 * f] - 0.5f) < 1e-4f);
        assert(fabsf(stereo[2 * f + 1] - 0.5f) < 1e-4f);
    }
    for (int f = 1920; f < 2000; ++f) {
        assert(fabsf(stereo[2 * f]) < 1e-6f);
        assert(fabsf(stereo[2 * f + 1]) < 1e-6f);
    }
    printf("[PASS] test_ring_prebuffer_and_upsampling\n");
}

static void test_ring_backlog_protection(void) {
    int16_t ramp[2000];
    for (int i = 0; i < 2000; ++i) ramp[i] = (i < 1000) ? 8192 : 24576;
    bleMicRingPush(ramp, 2000);

    float out[64 * 2];
    bleMicRingRender(out, 64);
    assert(fabsf(out[0] - 0.75f) < 1e-3f);

    float drain[1920 * 2];
    bleMicRingRender(drain, 1920);
    printf("[PASS] test_ring_backlog_protection\n");
}

static void test_ring_capacity_wraparound(void) {
    // Push & drain > 40,000 frames to exercise wraparound across CAPACITY (32,768)
    int16_t chunk[640];
    float stereo[1920 * 2];
    for (int iter = 0; iter < 24; ++iter) {
        int16_t val = (iter % 2 == 0) ? 8192 : -8192; // +0.25f / -0.25f
        float expected = (float)val / 32768.0f;
        for (int i = 0; i < 640; ++i) chunk[i] = val;
        bleMicRingPush(chunk, 640);
        bleMicRingRender(stereo, 1920);
        assert(fabsf(stereo[0] - expected) < 1e-4f);
        assert(fabsf(stereo[1919 * 2] - expected) < 1e-4f);
    }
    printf("[PASS] test_ring_capacity_wraparound (46,080 stereo frames)\n");
}

int main(void) {
    test_decode_valid_and_invalid_packets();
    test_adpcm_sine_wave_roundtrip_fidelity();
    test_multi_packet_sequence_continuity();
    test_ring_prebuffer_and_upsampling();
    test_ring_backlog_protection();
    test_ring_capacity_wraparound();
    printf("All 6 VoiceDial AudioRing & IMA ADPCM tests passed.\n");
    return 0;
}
