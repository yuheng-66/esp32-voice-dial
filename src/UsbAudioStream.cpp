// SPDX-License-Identifier: MIT
#include "UsbAudioStream.h"
#if defined(TOUCH_KEYBOARD_USB_MIC)
#include <Arduino.h>
#include <USB.h>
#include <USBAudioCard.h>
#include <driver/i2c.h>
#include <driver/i2s_std.h>
#include <lgfx/v1/platforms/common.hpp>
#include <atomic>
#include "BoardMicCodec.h"

extern "C" uint8_t __real_tinyusb_add_string_descriptor(const char*);
extern "C" uint8_t __wrap_tinyusb_add_string_descriptor(const char* text) {
  if (text && strcmp(text, "TinyUSB UAC1") == 0) text = "S3 Touch Mic";
  return __real_tinyusb_add_string_descriptor(text);
}

namespace {
constexpr uint32_t kRate = 48000;
constexpr size_t kFrames = 480;
struct Block { int16_t mono[kFrames]; };
USBAudioCard audio(kRate, UAC_BPS_16, UAC_SPK_NONE, UAC_MIC_MONO);
i2s_chan_handle_t receiver = nullptr;
QueueHandle_t blocks = nullptr;
std::atomic<bool> streaming{false};
std::atomic<uint32_t> dropped{0};
std::atomic<uint32_t> captureBlocks{0};
std::atomic<uint32_t> peak{0};

void audioEvent(void*, esp_event_base_t, int32_t id, void* data) {
  if (id != ARDUINO_USB_AUDIO_CARD_INTERFACE_ENABLE_EVENT || !data) return;
  const auto* event = static_cast<arduino_usb_audio_card_event_data_t*>(data);
  if (event->interface_enable.interface != UAC_INTERFACE_MIC) return;
  streaming = event->interface_enable.enable;
  Serial.printf("USB_MIC_STREAM active=%d\n", static_cast<int>(streaming.load()));
}

void capture(void*) {
  int16_t stereo[kFrames * 2];
  Block block{};
  while (true) {
    size_t bytes = 0;
    const auto result = i2s_channel_read(receiver, stereo, sizeof(stereo), &bytes, 100);
    if (result != ESP_OK || bytes != sizeof(stereo)) {
      ++dropped;
      continue;
    }
    if (!streaming) continue;
    uint32_t blockPeak = 0;
    for (size_t i = 0; i < kFrames; ++i) {
      const int32_t sample = (static_cast<int32_t>(stereo[2 * i]) + stereo[2 * i + 1]) / 2;
      block.mono[i] = static_cast<int16_t>(sample);
      const uint32_t amplitude = sample < 0 ? -sample : sample;
      if (amplitude > blockPeak) blockPeak = amplitude;
    }
    peak = blockPeak;
    ++captureBlocks;
    if (xQueueSend(blocks, &block, 0) != pdTRUE) ++dropped;
  }
}

void feed(void*) {
  Block block{};
  while (true) {
    if (xQueueReceive(blocks, &block, pdMS_TO_TICKS(20)) != pdTRUE) continue;
    if (!streaming) continue;
    size_t offset = 0;
    const auto* pcm = reinterpret_cast<const uint8_t*>(block.mono);
    while (streaming && offset < sizeof(block.mono)) {
      const auto written = audio.write(pcm + offset, sizeof(block.mono) - offset);
      offset += written;
      if (!written) vTaskDelay(1);
    }
  }
}
}

bool usb_audio::begin() {
  pinMode(GPIO_NUM_46, OUTPUT);
  digitalWrite(GPIO_NUM_46, LOW);
  if (!board_mic_codec::powerMicrophones()) return false;
  delay(10);
  i2s_chan_config_t config = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  config.dma_desc_num = 8; config.dma_frame_num = kFrames;
  if (i2s_new_channel(&config, nullptr, &receiver) != ESP_OK) return false;
  i2s_std_config_t standard{};
  standard.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(kRate);
  standard.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
  standard.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  standard.gpio_cfg.mclk = GPIO_NUM_16;
  standard.gpio_cfg.bclk = GPIO_NUM_9;
  standard.gpio_cfg.ws = GPIO_NUM_45;
  standard.gpio_cfg.dout = I2S_GPIO_UNUSED;
  standard.gpio_cfg.din = GPIO_NUM_10;
  if (i2s_channel_init_std_mode(receiver, &standard) != ESP_OK ||
      i2s_channel_enable(receiver) != ESP_OK || !board_mic_codec::configureCodec()) return false;
  blocks = xQueueCreate(4, sizeof(Block));
  if (!blocks) return false;
  audio.onEvent(ARDUINO_USB_AUDIO_CARD_INTERFACE_ENABLE_EVENT, audioEvent);
  if (!audio.begin()) return false;
  USB.VID(0x303A); USB.PID(0x0002);
  USB.productName("S3 Touch Mic");
  USB.manufacturerName("Waveshare");
  if (!USB.begin()) return false;
  if (xTaskCreatePinnedToCore(capture, "uac-capture", 4096, nullptr, 4, nullptr, 0) != pdPASS) return false;
  if (xTaskCreatePinnedToCore(feed, "uac-feed", 4096, nullptr, 3, nullptr, 0) != pdPASS) return false;
  return true;
}

bool usb_audio::isStreaming() { return streaming.load(); }
uint32_t usb_audio::capturedBlocks() { return captureBlocks.load(); }
uint32_t usb_audio::peakLevel() { return peak.load(); }
#endif
