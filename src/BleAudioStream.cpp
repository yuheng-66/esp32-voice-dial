// SPDX-License-Identifier: MIT
#include "BleAudioStream.h"
#if defined(TOUCH_KEYBOARD_BLE_MIC)
#include <Arduino.h>
#include <BLE2902.h>
#include <BLEAdvertising.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <driver/i2s.h>
#include <esp_system.h>
#include <freertos/queue.h>
#include <atomic>
#include "BleMicProtocol.h"
#include "BoardMicCodec.h"

namespace {
constexpr char serviceUuid[] = "77e419a0-fa0b-4e47-b6f7-8c0e877cb010";
constexpr char audioUuid[]   = "77e419a0-fa0b-4e47-b6f7-8c0e877cb011";
constexpr char gateUuid[]    = "77e419a0-fa0b-4e47-b6f7-8c0e877cb012";
constexpr uint16_t noPeer = 0xffff;
constexpr int audioRate = 16000;
constexpr int dmaBuffers = 6;
constexpr gpio_num_t speakerAmp = GPIO_NUM_46;

BLECharacteristic* audio;
bool speakerReady = false;
std::atomic<bool> beepRequested{false};
std::atomic<esp_gatt_if_t> gattInterface{ESP_GATT_IF_NONE};
std::atomic<uint16_t> connection{noPeer};
std::atomic<uint16_t> peerMtu{23};
std::atomic<bool> encrypted{false};
std::atomic<bool> subscribed{false};
std::atomic<bool> requested{false};
enum class CaptureMode { Off, Silent, WithBeep };
std::atomic<CaptureMode> captureMode{CaptureMode::Off};
std::atomic<bool> active{false};
std::atomic<uint32_t> sent{0};
std::atomic<uint32_t> dropped{0};
std::atomic<uint32_t> peak{0};
QueueHandle_t dashboardUpdates;

void onGattEvent(esp_gatts_cb_event_t event, esp_gatt_if_t interface,
                 esp_ble_gatts_cb_param_t* params) {
  if (event == ESP_GATTS_REG_EVT && params->reg.status == ESP_GATT_OK) {
    gattInterface = interface;
  }
}

class AudioSubscription final : public BLEDescriptorCallbacks {
  void onWrite(BLEDescriptor* descriptor) override {
    auto* cccd = static_cast<BLE2902*>(descriptor);
    subscribed = cccd->getNotifications();
    if (!subscribed) requested = false;
  }
};

class AudioGate final : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* characteristic) override {
    const auto value = characteristic->getValue();
    if (value.size() == 1 && (value[0] == 0 || value[0] == 1)) {
      requested = value[0] == 1;
      return;
    }
    if (!dashboardUpdates || !encrypted || value.size() < 2 || value.size() > 19) return;
    ble_audio::DashboardUpdate update{};
    update.type = value[0];
    if ((update.type == 7 || update.type == 8) && value.size() == 4) {
      update.quotaSlot = static_cast<uint8_t>(value[1]);
      update.remainingTenths = static_cast<uint8_t>(value[2]) |
                               (static_cast<uint16_t>(static_cast<uint8_t>(value[3])) << 8);
      if (update.quotaSlot >= 4 || update.remainingTenths > 1002) return;
    } else if (update.type == 6 && value.size() == 2 && value[1] == 0) {
      // An empty running-bot update clears the name.
    } else if (update.type == 3 || update.type == 6) {
      for (size_t i = 1; i < value.size(); ++i) {
        if (value[i] < 32 || value[i] > 126) return;
        update.bot[i - 1] = value[i];
      }
    } else {
      return;
    }
    xQueueSend(dashboardUpdates, &update, 0);
  }
};

void encode(uint8_t* frame, uint16_t seq, const int16_t* samples, int& index) {
  int32_t predicted = samples[0];
  frame[0] = BleMicMagic;
  frame[1] = seq & 0xff;
  frame[2] = seq >> 8;
  frame[3] = predicted & 0xff;
  frame[4] = (uint16_t)predicted >> 8;
  frame[5] = index;
  for (int n = 1; n < BleMicSamples; ++n) {
    int difference = samples[n] - predicted;
    const int step = bleMicSteps[index];
    uint8_t code = difference < 0 ? 8 : 0;
    if (difference < 0) difference = -difference;
    if (difference >= step) { code |= 4; difference -= step; }
    if (difference >= (step >> 1)) { code |= 2; difference -= step >> 1; }
    if (difference >= (step >> 2)) code |= 1;
    const int offset = 6 + (n - 1) / 2;
    if (n & 1) frame[offset] = code;
    else frame[offset] |= code << 4;
    bleMicApply(code, &index, &predicted);
  }
}

bool configureSpeakerCodec() {
  // Waveshare 07_ES8311, 4.096 MHz MCLK, 16 kHz, 16-bit I2S slave.
  constexpr uint8_t registers[][2] = {
      {0x00, 0x1F}, {0x00, 0x00}, {0x00, 0x80}, {0x01, 0x3F},
      {0x02, 0x00}, {0x03, 0x10}, {0x04, 0x10}, {0x05, 0x00},
      {0x06, 0x03}, {0x07, 0x00}, {0x08, 0xFF}, {0x09, 0x0C},
      {0x0D, 0x01}, {0x12, 0x00}, {0x13, 0x10}, {0x32, 0xA0}, {0x37, 0x08},
  };
  for (const auto& reg : registers) {
    if (!lgfx::i2c::writeRegister8(I2C_NUM_1, 0x18, reg[0], reg[1], 0, 400000).has_value()) return false;
  }
  return true;
}

void outputBeep(int16_t (&stereo)[BleMicSamples * 2], CaptureMode expectedMode) {
  constexpr int tone[] = {0, 765, 1414, 1848, 2000, 1848, 1414, 765,
                         0, -765, -1414, -1848, -2000, -1848, -1414, -765};
  const bool startingCapture = expectedMode == CaptureMode::WithBeep;
  const int samples = audioRate * (startingCapture ? 100 : 180) / 1000;
  constexpr int ramp = audioRate / 200;
  constexpr int amplitudeMultiplier = 3;
  if (i2s_start(I2S_NUM_0) != ESP_OK) return;
  i2s_zero_dma_buffer(I2S_NUM_0);
  digitalWrite(speakerAmp, HIGH);
  vTaskDelay(pdMS_TO_TICKS(10));
  size_t totalWritten = 0;
  for (int offset = 0; offset < samples && captureMode == expectedMode; offset += BleMicSamples) {
    for (int i = 0; i < BleMicSamples; ++i) {
      const int at = offset + i;
      const int gain = std::min(ramp, std::min(at, samples - 1 - at));
      stereo[2 * i] = stereo[2 * i + 1] = tone[at % 16] * amplitudeMultiplier * gain / ramp;
    }
    size_t written = 0;
    if (i2s_write(I2S_NUM_0, stereo, sizeof(stereo), &written, pdMS_TO_TICKS(35)) != ESP_OK) break;
    totalWritten += written;
  }
  // Let the final DMA buffer reach the codec before muting the amplifier.
  for (int slot = 0; slot <= dmaBuffers && captureMode == expectedMode; ++slot) {
    vTaskDelay(pdMS_TO_TICKS(BleMicSamples * 1000 / audioRate));
  }
  digitalWrite(speakerAmp, LOW);
  i2s_stop(I2S_NUM_0);
  i2s_zero_dma_buffer(I2S_NUM_0);
  Serial.printf("%s pcm_bytes=%u\n", startingCapture ? "RECORDING_START_BEEP" : "COMPLETION_BEEP",
                static_cast<unsigned>(totalWritten));
}

void capture(void*) {
  int16_t stereo[BleMicSamples * 2];
  int16_t mono[BleMicSamples];
  uint8_t frame[BleMicPacketSize]{};
  uint16_t sequence = 0;
  int index = 0;
  bool i2sRunning = false;
  while (true) {
    const uint16_t peer = connection;
    const CaptureMode mode = captureMode;
    const bool canStream = peer != noPeer && encrypted && subscribed && requested && mode != CaptureMode::Off
        && gattInterface != ESP_GATT_IF_NONE && peerMtu >= BleMicPacketSize + 3;
    if (!canStream) {
      if (i2sRunning) {
        i2s_stop(I2S_NUM_0);
        i2sRunning = false;
        active = false;
        peak = 0;
      }
      if (mode == CaptureMode::Off && beepRequested.exchange(false)) outputBeep(stereo, mode);
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }
    if (!i2sRunning) {
      if (mode == CaptureMode::WithBeep && speakerReady) outputBeep(stereo, mode);
      if (captureMode == CaptureMode::Off || connection != peer || i2s_start(I2S_NUM_0) != ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(20));
        continue;
      }
      i2sRunning = true;
      index = 0;
    }

    size_t bytes = 0;
    if (i2s_read(I2S_NUM_0, stereo, sizeof(stereo), &bytes, pdMS_TO_TICKS(45)) != ESP_OK ||
        bytes != sizeof(stereo)) {
      ++dropped;
      continue;
    }
    if (connection != peer || !encrypted || !subscribed || !requested || captureMode == CaptureMode::Off) continue;

    unsigned highest = 0;
    for (int n = 0; n < BleMicSamples; ++n) {
      const int32_t sample = (static_cast<int32_t>(stereo[2 * n]) + stereo[2 * n + 1]) / 2;
      mono[n] = sample;
      const unsigned amplitude = sample < 0 ? -sample : sample;
      if (amplitude > highest) highest = amplitude;
    }
    peak = highest;
    encode(frame, sequence++, mono, index);
    if (esp_ble_gatts_send_indicate(gattInterface.load(), peer, audio->getHandle(),
                                   sizeof(frame), frame, false) == ESP_OK) {
      ++sent;
      active = true;
    } else {
      ++dropped;
    }
  }
}
}  // namespace

void ble_audio::observeGattRegistration() { BLEDevice::setCustomGattsHandler(onGattEvent); }

bool ble_audio::begin(BLEServer* bleServer) {
  pinMode(speakerAmp, OUTPUT);
  digitalWrite(speakerAmp, LOW);
  if (!board_mic_codec::powerMicrophones()) return false;
  delay(10);

  i2s_config_t config{};
  speakerReady = configureSpeakerCodec();
  config.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_RX |
                                       (speakerReady ? I2S_MODE_TX : 0));
  config.sample_rate = audioRate;
  config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  config.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  config.dma_buf_count = dmaBuffers;
  config.dma_buf_len = BleMicSamples;
  config.use_apll = true;
  config.tx_desc_auto_clear = true;
  config.fixed_mclk = audioRate * 256;
  i2s_pin_config_t pins{};
  pins.mck_io_num = GPIO_NUM_16;
  pins.bck_io_num = GPIO_NUM_9;
  pins.ws_io_num = GPIO_NUM_45;
  pins.data_out_num = speakerReady ? GPIO_NUM_8 : I2S_PIN_NO_CHANGE;
  pins.data_in_num = GPIO_NUM_10;
  if (i2s_driver_install(I2S_NUM_0, &config, 0, nullptr) != ESP_OK) return false;
  if (i2s_set_pin(I2S_NUM_0, &pins) != ESP_OK || !board_mic_codec::configureCodec()) {
    i2s_driver_uninstall(I2S_NUM_0);
    return false;
  }
  i2s_stop(I2S_NUM_0);

  dashboardUpdates = xQueueCreate(12, sizeof(DashboardUpdate));
  auto* service = bleServer->createService(BLEUUID(serviceUuid), 8);
  audio = service->createCharacteristic(audioUuid, BLECharacteristic::PROPERTY_NOTIFY);
  auto* cccd = new BLE2902();
  cccd->setAccessPermissions(ESP_GATT_PERM_READ_ENCRYPTED | ESP_GATT_PERM_WRITE_ENCRYPTED);
  cccd->setCallbacks(new AudioSubscription());
  audio->addDescriptor(cccd);
  auto* gate = service->createCharacteristic(gateUuid, BLECharacteristic::PROPERTY_WRITE);
  gate->setAccessPermissions(ESP_GATT_PERM_WRITE_ENCRYPTED);
  gate->setCallbacks(new AudioGate());
  service->start();
  if (!service->getHandle() || !audio->getHandle() ||
      xTaskCreatePinnedToCore(capture, "ble-mic", 4096, nullptr, 3, nullptr, 1) != pdPASS) {
    i2s_driver_uninstall(I2S_NUM_0);
    return false;
  }
  return true;
}

void ble_audio::advertise(BLEAdvertising* advertising, const char* name) {
  // Keep the wireless build separate from the earlier keyboard-only bond.
  esp_bd_addr_t address{};
  if (esp_read_mac(address, ESP_MAC_BT) == ESP_OK) {
    address[0] |= 0xc0;
    address[1] ^= 0x53;
    advertising->setDeviceAddress(address, BLE_ADDR_TYPE_RANDOM);
  }

  BLEAdvertisementData primary;
  primary.setFlags(ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT);
  primary.setAppearance(0x03c1);
  primary.setCompleteServices(BLEUUID(uint16_t{0x1812}));
  primary.setCompleteServices(BLEUUID(serviceUuid));
  advertising->setAdvertisementData(primary);

  BLEAdvertisementData response;
  response.setName(name);
  advertising->setScanResponseData(response);
}
void ble_audio::connect(uint16_t peer) {
  peerMtu = 23;
  connection = peer;
}
void ble_audio::setMtu(uint16_t mtu) { peerMtu = mtu; }
void ble_audio::disconnected() {
  captureMode = CaptureMode::Off;
  connection = noPeer;
  encrypted = false;
  subscribed = false;
  requested = false;
  beepRequested = false;
}
void ble_audio::secure(bool enabled) { encrypted = enabled; }
void ble_audio::enableCapture(bool enabled, bool startBeep) {
  captureMode = enabled ? (startBeep ? CaptureMode::WithBeep : CaptureMode::Silent) : CaptureMode::Off;
}
bool ble_audio::isStreaming() { return active; }
uint32_t ble_audio::peakLevel() { return peak.load(); }
void ble_audio::playCompletionBeep() {
  if (speakerReady) beepRequested = true;
}
bool ble_audio::takeDashboardUpdate(DashboardUpdate& update) {
  return dashboardUpdates && xQueueReceive(dashboardUpdates, &update, 0) == pdTRUE;
}
void ble_audio::report() {
  Serial.printf("COMPLETION_SPEAKER_READY %d\n", speakerReady);
  Serial.printf("BLE_MIC streaming=%d subscribed=%d requested=%d mtu=%d packets=%lu drops=%lu peak=%lu\n",
                active.load(), subscribed.load(), requested.load(), peerMtu.load(),
                static_cast<unsigned long>(sent.load()), static_cast<unsigned long>(dropped.load()),
                static_cast<unsigned long>(peak.load()));
}
#endif
