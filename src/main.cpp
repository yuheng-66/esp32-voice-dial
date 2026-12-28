#include <Arduino.h>
#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEHIDDevice.h>
#include <BLESecurity.h>
#include <M5Unified.h>
#include <array>
#include <atomic>

#include "ScreenAssets.h"
#if defined(TOUCH_KEYBOARD_BLE_MIC)
#include "BleAudioStream.h"
#include "CompanionFace.h"
#include "MacroDeck.h"
#include "OrbitRenderer.h"
#include "PageController.h"
#endif
#if defined(TOUCH_KEYBOARD_USB_MIC)
#include <USBHIDKeyboard.h>
#include "UsbAudioStream.h"
#endif

namespace {
#if defined(TOUCH_KEYBOARD_BLE_MIC)
constexpr char deviceName[] = "S3 Wireless Mic Keys";
constexpr char pairingStatus[] = "Pair: S3 Wireless";
#else
constexpr char deviceName[] = "S3 Touch Keyboard";
constexpr char pairingStatus[] = "Pair: S3 Touch Keyboard";
#endif
constexpr uint8_t keyboardReportId = 1;
constexpr uint8_t rightCommand = 1 << 7;
constexpr uint8_t rightShift = 1 << 5;
constexpr uint8_t enter = 0x28;
constexpr int screenMax = 465;
constexpr int touchAddress = 0x5a;
constexpr int touchBus = I2C_NUM_1;
constexpr int touchSda = GPIO_NUM_15;
constexpr int touchScl = GPIO_NUM_14;
constexpr int touchReset = GPIO_NUM_2;
constexpr uint32_t touchClock = 400000;
constexpr uint8_t pmicAddress = 0x34;
constexpr uint8_t powerStatusRegister = 0x00;
constexpr uint8_t chargeStatusRegister = 0x01;
constexpr uint8_t chargeDirectionMask = 0x60;
constexpr uint8_t chargeDirectionCharging = 0x20;
constexpr uint8_t powerControlRegister = 0x10;
constexpr uint8_t shutdownBit = 0x01;
constexpr uint8_t batteryPercentRegister = 0xa4;
constexpr uint8_t batteryPresent = 1 << 3;
constexpr uint8_t usbPower = 1 << 5;
constexpr int batteryUnknown = -1;
constexpr int usbOnly = -2;
constexpr uint32_t batteryPollMs = 5000;
constexpr uint32_t idlePowerOffMs = 5 * 60 * 1000;

struct BatteryState {
  int level;
  bool charging;
  bool batteryOnly;
};

// Keyboard report: modifier bits, one reserved byte, six key usages.
uint8_t reportMap[] = {
    0x05, 0x01,  // Generic Desktop
    0x09, 0x06,  // Keyboard
    0xa1, 0x01,  // Application collection
    0x85, keyboardReportId,
    0x05, 0x07,  // Keyboard/Keypad page
    0x19, 0xe0, 0x29, 0xe7,  // Left Control through Right GUI
    0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x08, 0x81, 0x02,
    0x75, 0x08, 0x95, 0x01, 0x81, 0x01,
    0x19, 0x00, 0x29, 0x65,  // Key usage array including Enter
    0x15, 0x00, 0x25, 0x65,
    0x75, 0x08, 0x95, 0x06, 0x81, 0x00,
    0x05, 0x08,  // Keyboard LEDs
    0x19, 0x01, 0x29, 0x05,
    0x15, 0x00, 0x25, 0x01,
    0x75, 0x01, 0x95, 0x05, 0x91, 0x02,
    0x75, 0x03, 0x95, 0x01, 0x91, 0x01,
    0xc0,
};

struct ScreenImage {
  const uint8_t* data;
  size_t length;
};

struct Button {
  int x;
  int y;
  uint8_t modifiers;
  uint8_t key;
  ScreenImage idle;
  ScreenImage pressed;
};

#if defined(TOUCH_KEYBOARD_BLE_MIC)
constexpr int voiceY = 182;
constexpr int lowerKeyY = 301;
constexpr int frameRadius = 63;
constexpr int buttonRadius = 69;
#else
constexpr int voiceY = 123;
constexpr int lowerKeyY = 283;
constexpr int buttonRadius = 85;
#endif
constexpr Button buttons[] = {
    {233, voiceY, rightCommand, 0,
     {idleKey0Png, sizeof(idleKey0Png)}, {pressedKey0Png, sizeof(pressedKey0Png)}},
    {142, lowerKeyY, rightCommand | rightShift, 0,
     {idleKey1Png, sizeof(idleKey1Png)}, {pressedKey1Png, sizeof(pressedKey1Png)}},
    {324, lowerKeyY, 0, enter,
     {idleKey2Png, sizeof(idleKey2Png)}, {pressedKey2Png, sizeof(pressedKey2Png)}},
};
constexpr int patchRadius = 90;
constexpr uint32_t highlightMs = 180;
#if defined(TOUCH_KEYBOARD_BLE_MIC)
constexpr uint32_t micWindowMs = 2 * 60 * 1000;
constexpr uint32_t micStartFeedbackMs = 120;
constexpr uint32_t micConnectionWaitMs = 3000;
constexpr uint32_t faceFadeOutMs = 200;
constexpr uint32_t companionSleepIdleMs = 45 * 1000;
constexpr uint32_t colorCyan = 0x64E9FFu;
constexpr uint32_t colorPurple = 0xA78BFAu;
constexpr uint32_t colorGreen = 0x5EF2B5u;
constexpr uint32_t colorAmber = 0xFFB454u;
constexpr uint32_t colorRed = 0xFF5C72u;

voicedial::OrbitRenderer orbitRenderer;
voicedial::CompanionFace companionFace;
voicedial::PageController pageController;
voicedial::MacroDeck macroDeck;
#endif

BLECharacteristic* keyboardInput;
#if defined(CONFIG_NIMBLE_ENABLED)
std::atomic<bool> subscribed{false};
#else
BLE2902* subscription;
#endif
std::atomic<bool> connected{false};
std::atomic<bool> encrypted{false};
bool keyboardStarted = false;
#if defined(TOUCH_KEYBOARD_USB_MIC)
bool usbMicReady = false;
USBHIDKeyboard usbKeyboard;
#endif
#if defined(TOUCH_KEYBOARD_BLE_MIC)
bool bleMicReady = false;
#endif
uint32_t touchReads = 0;
uint32_t touchErrors = 0;
uint32_t touchPresses = 0;
BatteryState battery{batteryUnknown, false, false};
uint32_t batteryPolledAt = 0;
constexpr uint32_t panelColor = 0x0B141B;
constexpr uint32_t panelBorder = 0x263742;
constexpr uint32_t accentColor = 0x79DDEB;
constexpr uint32_t labelColor = 0xBFD5E2;

class ServerEvents final : public BLEServerCallbacks {
  void onConnect(BLEServer*) override {
    connected = true;
    Serial.println("BLE_CONNECTED");
  }

#if defined(TOUCH_KEYBOARD_BLE_MIC)
  void onConnect(BLEServer*, esp_ble_gatts_cb_param_t* params) override {
    ble_audio::connect(params->connect.conn_id);
    esp_ble_conn_update_params_t interval{};
    memcpy(interval.bda, params->connect.remote_bda, sizeof(interval.bda));
    interval.min_int = 12;
    interval.max_int = 24;
    interval.latency = 0;
    interval.timeout = 400;
    esp_ble_gap_update_conn_params(&interval);
  }

  void onMtuChanged(BLEServer*, esp_ble_gatts_cb_param_t* params) override {
    ble_audio::setMtu(params->mtu.mtu);
  }
#endif

  void onDisconnect(BLEServer*) override {
    connected = false;
    encrypted = false;
#if defined(TOUCH_KEYBOARD_BLE_MIC)
    ble_audio::disconnected();
#endif
#if defined(CONFIG_NIMBLE_ENABLED)
    subscribed = false;
#endif
    BLEDevice::startAdvertising();
    Serial.println("BLE_DISCONNECTED");
  }
};

class SecurityEvents final : public BLESecurityCallbacks {
  uint32_t onPassKeyRequest() override { return 0; }
  void onPassKeyNotify(uint32_t) override {}
  bool onConfirmPIN(uint32_t) override { return false; }
  bool onSecurityRequest() override { return true; }

#if defined(CONFIG_NIMBLE_ENABLED)
  void onAuthenticationComplete(ble_gap_conn_desc* link) override {
    const bool ok = link && link->sec_state.encrypted && link->sec_state.bonded;
#else
  void onAuthenticationComplete(esp_ble_auth_cmpl_t result) override {
    const bool ok = result.success;
#endif
    encrypted = ok;
#if defined(TOUCH_KEYBOARD_BLE_MIC)
    ble_audio::secure(ok);
#endif
    Serial.println(ok ? "BLE_ENCRYPTED" : "BLE_PAIRING_FAILED");
  }
};

#if defined(CONFIG_NIMBLE_ENABLED)
class KeyboardSubscriptions final : public BLECharacteristicCallbacks {
  void onSubscribe(BLECharacteristic*, ble_gap_conn_desc*, uint16_t value) override {
    subscribed = (value & 1) != 0;
  }
};
#endif

bool inputSubscribed() {
#if defined(CONFIG_NIMBLE_ENABLED)
  return subscribed;
#else
  return subscription && subscription->getNotifications();
#endif
}

enum class KeyboardLink { None, Bluetooth, Usb };

KeyboardLink keyboardLink() {
#if defined(TOUCH_KEYBOARD_USB_MIC)
  if (tud_hid_n_ready(0)) return KeyboardLink::Usb;
#endif
  return connected && encrypted && inputSubscribed() ? KeyboardLink::Bluetooth : KeyboardLink::None;
}

bool startKeyboard() {
  BLEDevice::init(deviceName);
#if defined(TOUCH_KEYBOARD_BLE_MIC)
  BLEDevice::setMTU(185);
  ble_audio::observeGattRegistration();
#endif
#if defined(CONFIG_BLUEDROID_ENABLED)
  BLEDevice::setEncryptionLevel(ESP_BLE_SEC_ENCRYPT);
#endif
  BLEDevice::setSecurityCallbacks(new SecurityEvents());
  auto* security = new BLESecurity();
  security->setAuthenticationMode(ESP_LE_AUTH_BOND);
  security->setCapability(ESP_IO_CAP_NONE);
  security->setInitEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);
  security->setRespEncryptionKey(ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK);

  auto* server = BLEDevice::createServer();
  server->setCallbacks(new ServerEvents());
  auto* hid = new BLEHIDDevice(server);
  hid->manufacturer()->setValue("Waveshare");
  // The Arduino 2.x API serializes these arguments high byte first.
  // Use the ESP32-S3 board's USB VID/PID in DIS's little-endian format.
  hid->pnp(0x02, 0x3a30, 0x0110, 0x0001);
  hid->hidInfo(0x00, 0x02);  // Normally connectable.
  hid->reportMap(reportMap, sizeof(reportMap));
  keyboardInput = hid->inputReport(keyboardReportId);
#if defined(CONFIG_NIMBLE_ENABLED)
  keyboardInput->setCallbacks(new KeyboardSubscriptions());
#else
  subscription = static_cast<BLE2902*>(keyboardInput->getDescriptorByUUID(uint16_t{0x2902}));
  if (subscription == nullptr) return false;
#endif
  uint8_t neutral[8]{};
  keyboardInput->setValue(neutral, sizeof(neutral));
  uint8_t leds = 0;
  hid->outputReport(keyboardReportId)->setValue(&leds, sizeof(leds));
  hid->startServices();
  if (hid->hidService()->getHandle() == 0) {
    Serial.println("ERROR: BLE keyboard service initialization failed");
    return false;
  }

  auto* advertising = BLEDevice::getAdvertising();
  advertising->setAppearance(0x03c1);  // HID keyboard.
  advertising->addServiceUUID(hid->hidService()->getUUID());
#if defined(TOUCH_KEYBOARD_BLE_MIC)
  bleMicReady = ble_audio::begin(server);
  if (bleMicReady) ble_audio::advertise(advertising, deviceName);
#endif
  advertising->setScanResponse(true);
  BLEDevice::startAdvertising();
  return true;
}

void drawName() {
  auto& display = M5.Display;
  display.setTextDatum(middle_center);
  display.setTextSize(1);
  display.setTextColor(0xCCE6F0u);
#if defined(TOUCH_KEYBOARD_BLE_MIC)
  display.drawString("VoiceDial", 233, 26, &lgfx::fonts::FreeSansBold12pt7b);
#else
  display.drawString("VoiceDial", 233, 40, &lgfx::fonts::FreeSansBold18pt7b);
#endif
}

void drawStatus(const char* status) {
  auto& display = M5.Display;
  display.fillRect(103, 375, 260, 47, TFT_BLACK);
  display.setTextDatum(middle_center);
  display.setTextSize(1.5f);
  display.setTextColor(labelColor);
  const int width = display.textWidth(status) + 38;
  const int left = (466 - width) / 2;
  display.fillRoundRect(left, 385, width, 26, 13, panelColor);
  display.drawRoundRect(left, 385, width, 26, 13, panelBorder);
  display.fillCircle(left + 12, 398, 3,
                     keyboardLink() == KeyboardLink::None ? panelBorder : accentColor);
  display.drawString(status, 238, 398);
}

#if defined(TOUCH_KEYBOARD_BLE_MIC)
using WeeklyQuotas = std::array<int, 4>;
constexpr WeeklyQuotas unavailableQuotas{-1, -1, -1, -1};
constexpr int quotaDisabled = 1001;
constexpr int quotaMissing = 1002;
constexpr const char* quotaNames[] = {"Codex", "Gemini A", "Gemini B", "Grok"};
constexpr uint32_t quotaColors[] = {colorCyan, colorPurple, colorPurple, 0xE6EDF5u};

bool isQuotaMissing(int value) {
  return value < 0 || value == quotaMissing || value == quotaDisabled;
}

uint32_t quotaAccentColor(size_t slot, int value) {
  if (isQuotaMissing(value)) return 0x4E6474u;
  if (value < 100) return colorRed;    // < 10.0%
  if (value < 200) return colorAmber;  // < 20.0%
  return quotaColors[slot];
}

void drawQuotaBar(M5GFX& display, int x, int y, int w, int h, int value, uint32_t color) {
  if (isQuotaMissing(value)) {
    display.fillRoundRect(x, y, w, h, h / 2, 0x131E26u);
    for (int dx = x + 3; dx + 4 <= x + w - 3; dx += 8) {
      display.drawFastHLine(dx, y + h / 2, 4, 0x3B4F5Eu);
    }
    return;
  }
  if (value == 0) {
    display.fillRoundRect(x, y, w, h, h / 2, 0x1D1116u);
    display.drawRoundRect(x, y, w, h, h / 2, colorRed);
    return;
  }
  display.fillRoundRect(x, y, w, h, h / 2, 0x162530u);
  const int clamped = value > 1000 ? 1000 : value;
  int fillW = (w * clamped + 999) / 1000;
  if (fillW < h) fillW = h;
  if (fillW > w) fillW = w;
  display.fillRoundRect(x, y, fillW, h, h / 2, color);
}

void formatQuota(int value, char (&text)[10]) {
  if (value == quotaDisabled) snprintf(text, sizeof(text), "Off");
  else if (value < 0 || value == quotaMissing) snprintf(text, sizeof(text), "--");
  else if (value > 0 && value < 10) snprintf(text, sizeof(text), "0.%d%%", value);
  else snprintf(text, sizeof(text), "%d%%", (value + 5) / 10);
}

void drawWeeklyQuotas(const WeeklyQuotas& values) {
  auto& display = M5.Display;
  display.startWrite();
  display.fillRoundRect(90, 47, 286, 62, 16, panelColor);
  display.drawRoundRect(90, 47, 286, 62, 16, panelBorder);
  display.setTextDatum(middle_center);
  display.setTextSize(1);
  display.setTextColor(0x8FA8B8u);
  display.drawString("AI Quota | Weekly  >", 233, 59, &lgfx::fonts::FreeSansBold9pt7b);

  constexpr const char* shortNames[] = {"CDX", "GEM A", "GEM B", "GRK"};
  for (size_t slot = 0; slot < values.size(); ++slot) {
    const int colX = 102 + static_cast<int>(slot) * 67;
    const int colW = 60;
    const uint32_t c = quotaAccentColor(slot, values[slot]);

    display.setTextDatum(middle_left);
    display.setTextSize(1.0f);
    display.setTextColor(0xCFE0EAu);
    display.drawString(shortNames[slot], colX, 77);

    char percent[10];
    formatQuota(values[slot], percent);
    display.setTextDatum(middle_right);
    display.setTextColor(c);
    display.drawString(percent, colX + colW, 77);

    drawQuotaBar(display, colX, 90, colW, 8, values[slot], c);
  }
  display.endWrite();
}

void drawQuotaDetails(const WeeklyQuotas& weekly, const WeeklyQuotas& fiveHour, bool showFiveHour) {
  auto& display = M5.Display;
  const auto* heading = &lgfx::fonts::FreeSansBold12pt7b;
  const auto* label = &lgfx::fonts::FreeSansBold12pt7b;
  const auto* small = &lgfx::fonts::FreeSansBold9pt7b;
  const WeeklyQuotas& active = showFiveHour ? fiveHour : weekly;

  display.startWrite();
  display.fillScreen(TFT_BLACK);
  display.drawCircle(233, 233, 231, 0x24333Cu);
  display.setTextSize(1);
  display.setTextDatum(middle_center);
  display.setTextColor(0xE6F2F8u);
  display.drawString("AI Usage Left", 233, 56, heading);

  // Weekly / 5h Segmented Toggle
  display.fillRoundRect(123, 76, 220, 32, 16, panelColor);
  display.drawRoundRect(123, 76, 220, 32, 16, panelBorder);
  const int pillX = showFiveHour ? 235 : 127;
  display.fillRoundRect(pillX, 79, 104, 26, 13, 0x163240u);
  display.drawRoundRect(pillX, 79, 104, 26, 13, colorCyan);
  display.setTextColor(showFiveHour ? 0x7F99AAu : 0xFFFFFFu);
  display.drawString("Weekly", 179, 92, small);
  display.setTextColor(showFiveHour ? 0xFFFFFFu : 0x7F99AAu);
  display.drawString("5 Hours", 287, 92, small);

  for (size_t i = 0; i < active.size(); ++i) {
    const int y = 124 + 58 * static_cast<int>(i);
    const int val = active[i];
    const uint32_t c = quotaAccentColor(i, val);
    const uint32_t border = (!isQuotaMissing(val) && val < 100) ? colorRed
                          : (!isQuotaMissing(val) && val < 200 ? colorAmber : panelBorder);
    display.fillRoundRect(68, y, 330, 48, 14, panelColor);
    display.drawRoundRect(68, y, 330, 48, 14, border);

    display.setTextDatum(middle_left);
    display.setTextColor(0xE6F2F8u);
    display.drawString(quotaNames[i], 84, y + 18, label);

    char text[10];
    formatQuota(val, text);
    display.setTextDatum(middle_right);
    display.setTextColor(c);
    display.drawString(text, 382, y + 18, label);

    drawQuotaBar(display, 84, y + 33, 298, 7, val, c);
  }

  display.fillRoundRect(161, 376, 144, 38, 15, panelColor);
  display.drawRoundRect(161, 376, 144, 38, 15, panelBorder);
  display.setTextDatum(middle_center);
  display.setTextColor(0xDFEDF3u);
  display.drawString("Back", 233, 395, label);
  display.endWrite();
}

void drawBotStatus(const char* name, bool completed, const char* status) {
  auto& display = M5.Display;
  display.fillRect(103, 375, 260, 61, TFT_BLACK);
  if (!name[0]) {
    drawStatus(status);
    return;
  }
  display.fillRoundRect(116, 382, 234, 52, 17, completed ? 0x102621u : panelColor);
  display.drawRoundRect(116, 382, 234, 52, 17, completed ? 0x2C644Du : panelBorder);
  display.setTextSize(1);
  display.setTextDatum(middle_center);
  display.setTextColor(completed ? 0xA7F3C5u : 0xA3DCBEu);
  display.drawString(completed ? "Done" : "Running", 233, 394, &lgfx::fonts::FreeSansBold9pt7b);
  if (completed) {
    display.drawLine(196, 394, 199, 397, 0xA7F3C5u);
    display.drawLine(199, 397, 205, 390, 0xA7F3C5u);
  }
  const auto* font = &lgfx::fonts::FreeSansBold18pt7b;
  char label[19];
  snprintf(label, sizeof(label), "%s", name);
  while (display.textWidth(label, font) > 209) label[strlen(label) - 1] = '\0';
  display.drawString(label, 233, 416, font);
}

bool dashboardStatus(bool linked, bool micInUse, char (&label)[32],
                     WeeklyQuotas& visibleQuotas, WeeklyQuotas& visibleFiveHour,
                     char (&visibleBot)[19]) {
  constexpr uint32_t quotaLifetimeMs = 180000;
  constexpr uint32_t completionDurationMs = 5000;
  static WeeklyQuotas quotas = unavailableQuotas;
  static WeeklyQuotas fiveHour = unavailableQuotas;
  static std::array<uint32_t, 4> quotaAt{};
  static std::array<uint32_t, 4> fiveHourAt{};
  static char runningBot[19]{};
  static uint32_t runningBotAt = 0;
  static char completedBot[19]{};
  static uint32_t completedAt = 0;
  static bool completionNeedsBeep = false;
  const uint32_t now = millis();
  ble_audio::DashboardUpdate update;
  while (ble_audio::takeDashboardUpdate(update)) {
    if (update.type == 7) {
      const auto slot = update.quotaSlot;
      quotas[slot] = update.remainingTenths;
      quotaAt[slot] = now;
      Serial.printf("DASHBOARD_WEEKLY slot=%u tenths=%u\n", slot, update.remainingTenths);
    } else if (update.type == 8) {
      const auto slot = update.quotaSlot;
      fiveHour[slot] = update.remainingTenths;
      fiveHourAt[slot] = now;
      Serial.printf("DASHBOARD_5H slot=%u tenths=%u\n", slot, update.remainingTenths);
    } else if (update.type == 6) {
      if (strcmp(runningBot, update.bot) != 0) Serial.printf("DASHBOARD_RUNNING %s\n", update.bot);
      memcpy(runningBot, update.bot, sizeof(runningBot));
      runningBotAt = now;
    } else if (update.type == 3) {
      memcpy(completedBot, update.bot, sizeof(completedBot));
      completedAt = now;
      completionNeedsBeep = true;
      Serial.printf("DASHBOARD_DONE %s\n", completedBot);
    }
  }
  if (!linked) {
    quotas = unavailableQuotas;
    fiveHour = unavailableQuotas;
    runningBot[0] = '\0';
    completedBot[0] = '\0';
    completionNeedsBeep = false;
    return false;
  }
  for (size_t slot = 0; slot < quotas.size(); ++slot) {
    if (now - quotaAt[slot] < quotaLifetimeMs) visibleQuotas[slot] = quotas[slot];
    if (now - fiveHourAt[slot] < quotaLifetimeMs) visibleFiveHour[slot] = fiveHour[slot];
  }
  if (micInUse) {
    if (completedBot[0]) completedAt = now;
    snprintf(label, sizeof(label), "Mic on");
    return false;
  }
  if (completedBot[0] && now - completedAt < completionDurationMs) {
    memcpy(visibleBot, completedBot, sizeof(completedBot));
    if (completionNeedsBeep) {
      completionNeedsBeep = false;
      ble_audio::playCompletionBeep();
    }
    return true;
  }
  completedBot[0] = '\0';
  if (now - runningBotAt < 16000) memcpy(visibleBot, runningBot, sizeof(runningBot));
  return false;
}
#endif

BatteryState readBattery() {
  const auto status = lgfx::i2c::readRegister8(touchBus, pmicAddress,
                                               powerStatusRegister, touchClock);
  if (!status.has_value()) return {batteryUnknown, false, false};
  if (!(status.value() & batteryPresent)) {
    return {(status.value() & usbPower) ? usbOnly : batteryUnknown, false, false};
  }
  const auto percent = lgfx::i2c::readRegister8(touchBus, pmicAddress,
                                                batteryPercentRegister, touchClock);
  const auto charge = lgfx::i2c::readRegister8(touchBus, pmicAddress,
                                               chargeStatusRegister, touchClock);
  return {
      percent.has_value() && percent.value() <= 100 ? percent.value() : batteryUnknown,
      charge.has_value() && (charge.value() & chargeDirectionMask) == chargeDirectionCharging,
      !(status.value() & usbPower),
  };
}

void powerOffIfIdle(uint32_t lastActivityAt) {
  static uint32_t lastAttemptAt = 0;
  const uint32_t now = millis();
  if (!battery.batteryOnly || battery.charging || now - lastActivityAt < idlePowerOffMs ||
      now - lastAttemptAt < batteryPollMs) return;
  lastAttemptAt = now;

  // Recheck VBUS before requesting power-off. The cached reading can be five seconds old.
  const auto status = lgfx::i2c::readRegister8(touchBus, pmicAddress, powerStatusRegister, touchClock);
  if (!status.has_value() || (status.value() & (batteryPresent | usbPower)) != batteryPresent) return;
  Serial.println("IDLE_POWER_OFF");
  if (!lgfx::i2c::bitOn(touchBus, pmicAddress, powerControlRegister, shutdownBit, touchClock).has_value()) {
    Serial.println("ERROR: idle power-off request failed");
  }
}

void drawBattery() {
  auto& display = M5.Display;
#if defined(TOUCH_KEYBOARD_BLE_MIC)
  constexpr int x = 58, y = 123, width = 58, height = 56;
  constexpr int iconTop = 15, iconWidth = 33, textY = 41;
  constexpr float textSize = 1.7f;
#else
  constexpr int x = 70, y = 103, width = 67, height = 76;
  constexpr int iconTop = 18, iconWidth = 42, textY = 54;
  constexpr float textSize = 2.1f;
#endif
  display.fillRoundRect(x, y, width, height, 13, panelColor);
  display.drawRoundRect(x, y, width, height, 13, panelBorder);
  const int batteryLevel = battery.level;
  if (battery.charging) {
    constexpr uint32_t bolt = 0xFFD166;
    const int boltX = x + width / 2;
    display.fillTriangle(boltX + 4, y + 2, boltX - 4, y + 8, boltX + 2, y + 8, bolt);
    display.fillTriangle(boltX - 2, y + 14, boltX + 6, y + 7, boltX, y + 7, bolt);
  }
  const auto ink = batteryLevel >= 0 && batteryLevel <= 15 ? 0xFFAB5Fu : accentColor;
  display.drawRoundRect(x + 11, y + iconTop, iconWidth, 18, 5, labelColor);
  display.fillRoundRect(x + 12 + iconWidth, y + iconTop + 5, 3, 8, 1, labelColor);
  if (batteryLevel > 0) {
    display.fillRoundRect(x + 14, y + iconTop + 3,
                          ((iconWidth - 6) * batteryLevel + 99) / 100, 12, 3, ink);
  }

  char label[8];
  if (batteryLevel >= 0) snprintf(label, sizeof(label), "%d%%", batteryLevel);
  else snprintf(label, sizeof(label), "%s", batteryLevel == usbOnly ? "USB" : "--");
  display.setTextDatum(middle_center);
  display.setTextSize(textSize);
  display.setTextColor(0xE9F6FAu);
  display.drawString(label, x + (width + 1) / 2, y + textY);
}

#if defined(TOUCH_KEYBOARD_USB_MIC)
int shownMicBars = 0;

// 2026-12-09 read-aloud on this board: noise sits near 600, normal speech near
// 2500, and about 6000 is the 20 dB gap that is usable for voice input.
int barsForPeak(uint32_t peak) {
  if (peak >= 12000) return 6;
  if (peak >= 9000) return 5;
  if (peak >= 6000) return 4;
  if (peak >= 4000) return 3;
  if (peak >= 2500) return 2;
  if (peak >= 1200) return 1;
  return 0;
}

uint32_t microphonePeak() {
  if (!usb_audio::isStreaming()) return 0;
  return usb_audio::peakLevel();
}

void drawMicLevel(int bars) {
  auto& display = M5.Display;
  constexpr int heights[] = {23, 33, 43, 53, 63, 73};
  const auto on = bars >= 4 ? accentColor : 0xFFAB5Fu;
  for (int i = 0; i < 6; ++i) {
    display.fillRoundRect(326 + i * 12, 178 - heights[i], 9, heights[i], 4,
                          i < bars ? on : panelBorder);
  }
}

void drawMicPanel() {
  auto& display = M5.Display;
  display.fillRoundRect(314, 87, 96, 108, 19, panelColor);
  display.drawRoundRect(314, 87, 96, 108, 19, panelBorder);
  drawMicLevel(shownMicBars);
}

void updateMicLevel() {
  static uint32_t held = 0;
  static uint32_t heldAt = 0;
  const uint32_t now = microphonePeak();
  const uint32_t time = millis();
  if (now >= held) {
    held = now;
    heldAt = time;
  } else if (time - heldAt > 280) {
    held = now;
    heldAt = time;
  }
  const int bars = barsForPeak(held);
  if (bars == shownMicBars) return;
  shownMicBars = bars;
  drawMicLevel(bars);
}
#endif

#if defined(TOUCH_KEYBOARD_BLE_MIC)
void drawButtonFrame(const Button& button, bool active = false) {
  const bool isPrimary = (&button == &buttons[0]);
  const uint32_t idleColor = isPrimary ? 0x56B8CCu
      : (&button == &buttons[1] ? 0x3D555Cu : 0x524566u);
  M5.Display.drawCircle(button.x, button.y, frameRadius, active ? colorCyan : idleColor);
  if (isPrimary) {
    // Primary Mic key gets a refined double-ring instrument bezel for clear visual hierarchy.
    M5.Display.drawCircle(button.x, button.y, frameRadius + 3,
                          active ? colorCyan : 0x1E4B57u);
  }
}

void drawButton(const Button& button, bool active);

bool drawHome() {
  auto& display = M5.Display;
  display.fillScreen(TFT_BLACK);
  for (const auto& button : buttons) drawButton(button, false);
  orbitRenderer.reset();
  drawBattery();
  drawName();
  pageController.drawPageIndicator(display);
  return true;
}
#else
void drawButton(const Button& button, bool active);

bool drawHome() {
  auto& display = M5.Display;
  if (!display.drawPng(idleScreenPng, sizeof(idleScreenPng), 0, 0)) return false;
  display.drawCircle(233, 233, 231, 0x24333Cu);
  drawBattery();
  drawName();
#if defined(TOUCH_KEYBOARD_USB_MIC)
  drawMicPanel();
#endif
  return true;
}
#endif

void drawButton(const Button& button, bool active) {
  const auto& image = active ? button.pressed : button.idle;
#if defined(TOUCH_KEYBOARD_BLE_MIC)
  M5.Display.setClipRect(button.x - frameRadius, button.y - frameRadius,
                         2 * frameRadius + 1, 2 * frameRadius + 1);
#endif
  M5.Display.drawPng(image.data, image.length, button.x - patchRadius, button.y - patchRadius);
#if defined(TOUCH_KEYBOARD_BLE_MIC)
  M5.Display.clearClipRect();
  drawButtonFrame(button, active);
#else
  // The key patches extend slightly into the surrounding widgets.
  if (&button != &buttons[2]) drawBattery();
#if defined(TOUCH_KEYBOARD_USB_MIC)
  if (&button != &buttons[1]) drawMicPanel();
#endif
  if (&button == &buttons[0]) drawName();
#endif
}

void sendKeyReport(uint8_t modifiers, uint8_t key, KeyboardLink link) {
#if defined(TOUCH_KEYBOARD_USB_MIC)
  if (link == KeyboardLink::Usb) {
    KeyReport pressed{};
    pressed.modifiers = modifiers;
    pressed.keys[0] = key;
    usbKeyboard.sendReport(&pressed);
    delay(40);
    KeyReport released{};
    usbKeyboard.sendReport(&released);
    Serial.printf("KEY mod=%02X usage=%02X USB\n", modifiers, key);
    return;
  }
#endif
  if (link != KeyboardLink::Bluetooth) return;
  uint8_t pressed[8] = {modifiers, 0, key};
  keyboardInput->setValue(pressed, sizeof(pressed));
  keyboardInput->notify();
  delay(40);

  uint8_t released[8]{};
  keyboardInput->setValue(released, sizeof(released));
  if (connected && encrypted) keyboardInput->notify();
  Serial.printf("KEY mod=%02X usage=%02X\n", modifiers, key);
}

void sendTap(const Button& button, KeyboardLink link) {
  sendKeyReport(button.modifiers, button.key, link);
}

enum class TouchSample { Error, Released, Pressed };

TouchSample readTouch(int& x, int& y) {
  // Waveshare's CST9217 uses a 16-bit register address and a separate read
  // transaction. Reuse the I2C bus initialized by the display board support.
  const uint8_t reg[] = {0xd0, 0x00};
  uint8_t data[10];
  if (!lgfx::i2c::transactionWrite(touchBus, touchAddress, reg, sizeof(reg), touchClock)) {
    ++touchErrors;
    return TouchSample::Error;
  }
  delay(2);
  if (!lgfx::i2c::transactionRead(touchBus, touchAddress, data, sizeof(data), touchClock)) {
    ++touchErrors;
    return TouchSample::Error;
  }
  ++touchReads;
  if (data[6] != 0xab || (data[5] & 0x7f) == 0 || (data[0] & 0x0f) != 0x06) {
    return TouchSample::Released;
  }
  const int rawX = (data[1] << 4) | (data[3] >> 4);
  const int rawY = (data[2] << 4) | (data[3] & 0x0f);
  if (rawX > screenMax || rawY > screenMax) return TouchSample::Released;

  // The 1.75C board support mirrors both axes at display rotation zero.
  x = screenMax - rawX;
  y = screenMax - rawY;
  return TouchSample::Pressed;
}

void reportStatus() {
  Serial.printf("%s display=%dx%d theme=oled-voicedial-orbit battery=%d charging=%d touch_reads=%lu touch_errors=%lu touch_presses=%lu connected=%d encrypted=%d subscribed=%d\n",
                keyboardStarted ? "TOUCH_BLE_KEYBOARD_READY" : "TOUCH_BLE_KEYBOARD_ERROR",
                M5.Display.width(), M5.Display.height(), battery.level, battery.charging,
                static_cast<unsigned long>(touchReads), static_cast<unsigned long>(touchErrors),
                static_cast<unsigned long>(touchPresses),
                connected.load(), encrypted.load(),
                inputSubscribed());
#if defined(TOUCH_KEYBOARD_USB_MIC)
  Serial.printf("USB_MIC_READY %d streaming=%d blocks=%lu peak=%lu usb_keys=%d\n",
                usbMicReady, usb_audio::isStreaming(),
                static_cast<unsigned long>(usb_audio::capturedBlocks()),
                static_cast<unsigned long>(usb_audio::peakLevel()),
                keyboardLink() == KeyboardLink::Usb);
#endif
#if defined(TOUCH_KEYBOARD_BLE_MIC)
  Serial.printf("BLE_MIC_READY %d\n", bleMicReady);
  ble_audio::report();
  Serial.printf("ESP32_MEMORY heap_total=%lu heap_free=%lu heap_min_free=%lu "
                "heap_max_block=%lu psram_total=%lu psram_free=%lu\n",
                static_cast<unsigned long>(ESP.getHeapSize()),
                static_cast<unsigned long>(ESP.getFreeHeap()),
                static_cast<unsigned long>(ESP.getMinFreeHeap()),
                static_cast<unsigned long>(ESP.getMaxAllocHeap()),
                static_cast<unsigned long>(ESP.getPsramSize()),
                static_cast<unsigned long>(ESP.getFreePsram()));
#endif
}
}  // namespace

void setup() {
  Serial.begin(115200);
  auto config = M5.config();
  config.internal_spk = false;
  config.internal_mic = false;
  M5.begin(config);
  // M5Unified configures the internal bus for the generic StopWatch after
  // display detection. Restore the Waveshare routing before polling CST9217.
  if (!lgfx::i2c::init(touchBus, touchSda, touchScl)) {
    Serial.println("ERROR: cannot configure the Waveshare touch bus");
  }
  pinMode(touchReset, OUTPUT);
  digitalWrite(touchReset, LOW);
  delay(10);
  digitalWrite(touchReset, HIGH);
  delay(50);
  M5.Display.setRotation(0);
  M5.Display.setBrightness(128);
  M5.Display.setTextWrap(false);
  battery = readBattery();
  batteryPolledAt = millis();
  if (!drawHome()) {
    Serial.println("ERROR: cannot draw the keyboard screen");
    return;
  }

#if defined(TOUCH_KEYBOARD_USB_MIC)
  usbKeyboard.begin();
  usbMicReady = usb_audio::begin();
#endif
  keyboardStarted = startKeyboard();
  if (!keyboardStarted) {
    drawStatus("BLE startup failed");
    return;
  }
  drawStatus(pairingStatus);
  reportStatus();
}

void loop() {
  static uint32_t lastActivityAt = millis();
  static uint32_t lastInteractionAt = millis();
  static bool previousFace = false;
  static bool quotaDetailsVisible = false;
  static bool previousQuotaDetails = false;
#if defined(TOUCH_KEYBOARD_BLE_MIC)
  static voicedial::UiPage previousPage = voicedial::UiPage::Home;
  static bool quotaTabFiveHour = false;
  static bool previousQuotaTabFiveHour = false;
  static bool companionOverlay = false;
  static int highlightedMacro = -1;
  static uint32_t highlightedMacroAt = 0;
  static bool suppressTapAfterWake = false;
#endif
  if (Serial.available()) {
    const int command = Serial.read();
    if (command == '?') reportStatus();
#if defined(TOUCH_KEYBOARD_BLE_MIC)
    if (command == '!' && bleMicReady) ble_audio::playCompletionBeep();
#endif
  }
  if (millis() - batteryPolledAt >= batteryPollMs) {
    batteryPolledAt = millis();
    const BatteryState reading = readBattery();
    const bool redraw = reading.level != battery.level || reading.charging != battery.charging;
    battery = reading;
    if (redraw && !previousFace && !quotaDetailsVisible
#if defined(TOUCH_KEYBOARD_BLE_MIC)
        && pageController.currentPage() == voicedial::UiPage::Home
#endif
    ) {
      drawBattery();
    }
  }
  const auto link = keyboardLink();
  char status[32];
  const char* linkStatus = pairingStatus;
  if (link == KeyboardLink::Usb) linkStatus = "USB Connected";
  else if (link == KeyboardLink::Bluetooth) linkStatus = "Connected";
  snprintf(status, sizeof(status), "%s", linkStatus);
  bool completed = false;
  bool recording = false;
  bool fullScreenFace = false;
  bool recordingControls = false;
#if defined(TOUCH_KEYBOARD_BLE_MIC)
  WeeklyQuotas weeklyQuotas = unavailableQuotas;
  WeeklyQuotas fiveHourQuotas = unavailableQuotas;
  char runningBot[19]{};
  static const Button* micButton = nullptr;
  static bool micShortcutPending = false;
  static uint32_t micStartedAt = 0;
  static uint32_t micFailureAt = 0;
  static bool micFailed = false;
  static bool controlsVisible = false;
  static bool wasRecording = false;
  static bool faceClosing = false;
  static uint32_t faceClosingAt = 0;
  static int previousFadeFrame = -1;
  const uint32_t transitionNow = millis();
  recording = micButton && ble_audio::isStreaming();
  if (micButton && (link != KeyboardLink::Bluetooth ||
                    (!recording && transitionNow - micStartedAt >= micConnectionWaitMs))) {
    micFailed = true;
    micFailureAt = transitionNow;
    micButton = nullptr;
    micShortcutPending = false;
    recording = false;
    ble_audio::enableCapture(false);
  } else if (micButton && transitionNow - micStartedAt >= micWindowMs) {
    micButton = nullptr;
    micShortcutPending = false;
    recording = false;
    ble_audio::enableCapture(false);
  }
  if (wasRecording && !recording) {
    faceClosing = previousFace;
    faceClosingAt = transitionNow;
    previousFadeFrame = -1;
  }
  wasRecording = recording;
  const uint32_t closingElapsed = transitionNow - faceClosingAt;
  if (recording || closingElapsed >= faceFadeOutMs) faceClosing = false;
  if (!recording) controlsVisible = false;
  recordingControls = recording && controlsVisible;
  if (recording || micButton != nullptr) {
    companionOverlay = false;
    if (pageController.currentPage() != voicedial::UiPage::Home) {
      pageController.setPage(voicedial::UiPage::Home);
    }
  }
  completed = dashboardStatus(link == KeyboardLink::Bluetooth, micButton || recording || faceClosing,
                              status, weeklyQuotas, fiveHourQuotas, runningBot);
  if (micFailed && transitionNow - micFailureAt >= micConnectionWaitMs) micFailed = false;
  if (!completed && !recording && (micFailed || micButton)) {
    runningBot[0] = '\0';
    snprintf(status, sizeof(status), "%s", micFailed ? "Mic offline" : "Connecting mic");
  }
  if (recordingControls) snprintf(status, sizeof(status), "Mic on  >");

  if (recording || completed || runningBot[0]) {
    lastInteractionAt = transitionNow;
  }
  const bool isSleeping = !recording && !completed && !runningBot[0] &&
                          (transitionNow - lastInteractionAt >= companionSleepIdleMs);
  voicedial::FaceExpression activeExpression = voicedial::FaceExpression::Idle;
  voicedial::OrbitMode activeOrbitMode = voicedial::OrbitMode::Idle;
  if (recording) {
    activeExpression = voicedial::FaceExpression::Speaking;
    activeOrbitMode = voicedial::OrbitMode::Recording;
  } else if (completed) {
    activeExpression = voicedial::FaceExpression::Done;
    activeOrbitMode = voicedial::OrbitMode::Done;
  } else if (runningBot[0]) {
    activeExpression = voicedial::FaceExpression::Working;
    activeOrbitMode = voicedial::OrbitMode::Working;
  } else if (isSleeping) {
    activeExpression = voicedial::FaceExpression::Sleeping;
    activeOrbitMode = voicedial::OrbitMode::Sleeping;
  }

  quotaDetailsVisible = pageController.currentPage() == voicedial::UiPage::QuotaDetails;
  fullScreenFace = faceClosing || (recording && !controlsVisible) ||
      (!quotaDetailsVisible && pageController.currentPage() == voicedial::UiPage::Home &&
       companionOverlay);
#elif defined(TOUCH_KEYBOARD_USB_MIC)
  recording = usb_audio::isStreaming();
#endif
  if (!battery.batteryOnly || battery.charging || recording) lastActivityAt = millis();
  static char previousStatus[32]{};
#if defined(TOUCH_KEYBOARD_BLE_MIC)
  static bool previousCompleted = false;
  static WeeklyQuotas previousWeeklyQuotas{-2, -2, -2, -2};
  static WeeklyQuotas previousFiveHourQuotas{-2, -2, -2, -2};
  static char previousRunningBot[19]{};
#endif
  static bool previousRecordingControls = false;
  static const Button* highlighted = nullptr;
  static uint32_t highlightedAt = 0;

#if defined(TOUCH_KEYBOARD_BLE_MIC)
  const auto currentPage = pageController.currentPage();
  const bool pageChanged = currentPage != previousPage;
  const bool restoringHome = !fullScreenFace && currentPage == voicedial::UiPage::Home &&
      (previousFace || pageChanged || (previousRecordingControls && !recordingControls));
#else
  const bool restoringHome = !fullScreenFace && !quotaDetailsVisible &&
      (previousFace || previousQuotaDetails || (previousRecordingControls && !recordingControls));
#endif

  if (fullScreenFace) {
    highlighted = nullptr;
#if defined(TOUCH_KEYBOARD_BLE_MIC)
    const bool enteringFace = !previousFace;
    if (enteringFace) {
      M5.Display.fillScreen(TFT_BLACK);
      companionFace.reset();
      orbitRenderer.reset();
    }
    if (faceClosing) {
      const int fadeFrame = closingElapsed / 40;
      if (fadeFrame != previousFadeFrame) {
        previousFadeFrame = fadeFrame;
        const uint8_t alpha = fadeFrame >= 5 ? 0 : static_cast<uint8_t>(255 - fadeFrame * 51);
        companionFace.renderFullScreen(M5.Display, transitionNow, voicedial::FaceExpression::Speaking,
                                       0, alpha, true);
      }
    } else {
      const uint32_t elapsed = recording ? (transitionNow - micStartedAt) : 0;
      const uint8_t brightness = (!recording || elapsed >= micStartFeedbackMs)
                                     ? 255
                                     : static_cast<uint8_t>(96 + (159 * elapsed) / micStartFeedbackMs);
      const uint32_t peak = recording ? ble_audio::peakLevel() : 0;
      companionFace.renderFullScreen(M5.Display, transitionNow, activeExpression,
                                     peak, brightness, enteringFace);
      orbitRenderer.render(M5.Display, transitionNow, activeOrbitMode,
                           peak, elapsed, micWindowMs, enteringFace);
    }
#endif
#if defined(TOUCH_KEYBOARD_BLE_MIC)
  } else if (currentPage == voicedial::UiPage::QuotaDetails) {
    if (!previousQuotaDetails || pageChanged ||
        quotaTabFiveHour != previousQuotaTabFiveHour ||
        weeklyQuotas != previousWeeklyQuotas ||
        fiveHourQuotas != previousFiveHourQuotas) {
      drawQuotaDetails(weeklyQuotas, fiveHourQuotas, quotaTabFiveHour);
      previousWeeklyQuotas = weeklyQuotas;
      previousFiveHourQuotas = fiveHourQuotas;
      previousQuotaTabFiveHour = quotaTabFiveHour;
    }
  } else if (currentPage == voicedial::UiPage::MacroDeck) {
    const bool enteringMacro = pageChanged || previousFace;
    if (enteringMacro) {
      highlighted = nullptr;
      highlightedMacro = -1;
      macroDeck.drawPage(M5.Display, -1);
      orbitRenderer.reset();
      pageController.drawPageIndicator(M5.Display);
    }
    if (highlightedMacro >= 0 && transitionNow - highlightedMacroAt >= highlightMs) {
      macroDeck.drawKey(M5.Display, static_cast<size_t>(highlightedMacro), false);
      highlightedMacro = -1;
    }
    orbitRenderer.render(M5.Display, transitionNow, activeOrbitMode,
                         recording ? ble_audio::peakLevel() : 0,
                         recording ? (transitionNow - micStartedAt) : 0,
                         micWindowMs, enteringMacro);
#endif
  } else {
    if (restoringHome) {
      drawHome();
    }
#if defined(TOUCH_KEYBOARD_USB_MIC)
    updateMicLevel();
#endif
#if defined(TOUCH_KEYBOARD_BLE_MIC)
    if (restoringHome || weeklyQuotas != previousWeeklyQuotas) {
      drawWeeklyQuotas(weeklyQuotas);
      previousWeeklyQuotas = weeklyQuotas;
    }
    if (restoringHome || completed != previousCompleted || strcmp(runningBot, previousRunningBot) != 0 ||
        strcmp(status, previousStatus) != 0) {
      drawBotStatus(runningBot, completed, status);
      strcpy(previousRunningBot, runningBot);
      strcpy(previousStatus, status);
      previousCompleted = completed;
    }
    companionFace.renderCompactBadge(M5.Display, transitionNow, activeExpression, restoringHome);
    orbitRenderer.render(M5.Display, transitionNow, activeOrbitMode,
                         recording ? ble_audio::peakLevel() : 0,
                         recording ? (transitionNow - micStartedAt) : 0,
                         micWindowMs, restoringHome);
#else
    if (restoringHome || strcmp(status, previousStatus) != 0) {
      drawStatus(status);
      strcpy(previousStatus, status);
    }
#endif
    const bool highlightExpired = highlighted && millis() - highlightedAt >= highlightMs;
    if (highlightExpired) {
      drawButton(*highlighted, false);
      highlighted = nullptr;
    }
#if defined(TOUCH_KEYBOARD_BLE_MIC)
    if (recordingControls && micButton && (restoringHome || highlightExpired)) {
      drawButtonFrame(*micButton, true);
    }
#endif
  }
  previousQuotaDetails = quotaDetailsVisible;
  previousRecordingControls = recordingControls;
#if defined(TOUCH_KEYBOARD_BLE_MIC)
  previousPage = currentPage;
#endif
  if (fullScreenFace != previousFace) {
    Serial.println(fullScreenFace ? "RECORDING_FACE_ON" : "RECORDING_FACE_OFF");
    previousFace = fullScreenFace;
  }
#if defined(TOUCH_KEYBOARD_BLE_MIC)
  if (recording && micShortcutPending) {
    micShortcutPending = false;
    sendTap(*micButton, link);
  }
#endif

  static bool touchHeld = false;
  static uint8_t releaseSamples = 0;
  int x = 0;
  int y = 0;
  const auto sample = readTouch(x, y);
  if (sample == TouchSample::Pressed) {
#if defined(TOUCH_KEYBOARD_BLE_MIC)
    if (!touchHeld && isSleeping) {
      companionFace.triggerStartle(millis());
      suppressTapAfterWake = true;
      Serial.println("COMPANION_WAKE_STARTLE");
    }
#endif
    lastActivityAt = millis();
    lastInteractionAt = lastActivityAt;
    releaseSamples = 0;
#if defined(TOUCH_KEYBOARD_BLE_MIC)
    pageController.onTouchPressed(x, y);
    if (!touchHeld) {
      touchHeld = true;
      ++touchPresses;
      Serial.printf("TOUCH_DOWN x=%d y=%d ready=%d\n", x, y, link != KeyboardLink::None);
    }
#else
    if (touchHeld) {
      delay(8);
      return;
    }
    touchHeld = true;
    ++touchPresses;
    Serial.printf("TOUCH x=%d y=%d ready=%d\n", x, y, link != KeyboardLink::None);
    for (const auto& button : buttons) {
      const int dx = x - button.x;
      const int dy = y - button.y;
      if (dx * dx + dy * dy > buttonRadius * buttonRadius) continue;

      if (highlighted && highlighted != &button) drawButton(*highlighted, false);
      drawButton(button, true);
      highlighted = &button;
      highlightedAt = millis();
      sendTap(button, link);
      break;
    }
#endif
  } else if (sample == TouchSample::Released) {
    if (releaseSamples < 2) ++releaseSamples;
    if (releaseSamples == 2 && touchHeld) {
      touchHeld = false;
#if defined(TOUCH_KEYBOARD_BLE_MIC)
      const auto gesture = pageController.onTouchReleased();
      if (suppressTapAfterWake) {
        suppressTapAfterWake = false;
      } else if (faceClosing) {
        // Ignore input during face fade-out transition.
      } else if (gesture.kind == voicedial::GestureKind::SwipeLeft ||
                 gesture.kind == voicedial::GestureKind::SwipeRight) {
        if (!micButton && !recording && !fullScreenFace) {
          if (pageController.applySwipe(gesture.kind)) {
            Serial.printf("PAGE_SWIPE page=%u\n", static_cast<unsigned>(pageController.currentPage()));
          }
        }
      } else if (gesture.kind == voicedial::GestureKind::Tap) {
        const int tx = gesture.endX;
        const int ty = gesture.endY;
        if (fullScreenFace) {
          if (recording) {
            controlsVisible = true;
          } else {
            companionOverlay = false;
          }
        } else if (recordingControls && tx >= 118 && tx <= 348 && ty >= 375 && ty <= 422) {
          controlsVisible = false;
        } else if (pageController.currentPage() == voicedial::UiPage::QuotaDetails) {
          if (tx >= 123 && tx <= 233 && ty >= 76 && ty <= 108) {
            quotaTabFiveHour = false;
          } else if (tx > 233 && tx <= 343 && ty >= 76 && ty <= 108) {
            quotaTabFiveHour = true;
          } else if (tx >= 161 && tx <= 305 && ty >= 376 && ty <= 414) {
            pageController.setPage(voicedial::UiPage::Home);
          }
        } else if (pageController.currentPage() == voicedial::UiPage::MacroDeck) {
          const int slot = macroDeck.hitTest(tx, ty);
          if (slot >= 0) {
            if (highlightedMacro >= 0 && highlightedMacro != slot) {
              macroDeck.drawKey(M5.Display, static_cast<size_t>(highlightedMacro), false);
            }
            macroDeck.drawKey(M5.Display, static_cast<size_t>(slot), true);
            highlightedMacro = slot;
            highlightedMacroAt = millis();
            const auto& mk = macroDeck.slot(static_cast<size_t>(slot));
            sendKeyReport(mk.modifiers, mk.key, link);
            Serial.printf("MACRO_TAP slot=%d label=%s\n", slot, mk.label);
          }
        } else {
          if (!recording && !micButton && tx >= 90 && tx <= 376 && ty >= 47 && ty <= 109) {
            highlighted = nullptr;
            pageController.setPage(voicedial::UiPage::QuotaDetails);
          } else if (!recording && !micButton && tx >= 350 && tx <= 408 && ty >= 123 && ty <= 179) {
            companionOverlay = true;
          } else {
            for (const auto& button : buttons) {
              const int dx = tx - button.x;
              const int dy = ty - button.y;
              if (dx * dx + dy * dy > buttonRadius * buttonRadius) continue;

              if (highlighted && highlighted != &button) drawButton(*highlighted, false);
              drawButton(button, true);
              highlighted = &button;
              highlightedAt = millis();
              if (&button == &buttons[0] || &button == &buttons[1]) {
                micFailed = link != KeyboardLink::Bluetooth;
                micFailureAt = millis();
                if (!micFailed) {
                  const bool stopShortcut = micButton == &button && !micShortcutPending;
                  const bool startBeep = !micButton && &button == &buttons[0];
                  micButton = micButton == &button ? nullptr : &button;
                  micShortcutPending = micButton != nullptr;
                  micStartedAt = millis();
                  ble_audio::enableCapture(micShortcutPending, startBeep);
                  if (micButton) {
                    controlsVisible = false;
                    pageController.setPage(voicedial::UiPage::Home);
                  }
                  if (stopShortcut) sendTap(button, link);
                }
                break;
              }
              sendTap(button, link);
              break;
            }
          }
        }
      }
#endif
    }
  }
  powerOffIfIdle(lastActivityAt);
  delay(8);
}
