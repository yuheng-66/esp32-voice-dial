// SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>

class BLEServer;
class BLEAdvertising;

namespace ble_audio {
struct DashboardUpdate {
  uint8_t type;
  uint8_t quotaSlot;
  uint16_t remainingTenths;
  char bot[19];
};

void observeGattRegistration();
bool begin(BLEServer* server);
void advertise(BLEAdvertising* advertising, const char* name);
void connect(uint16_t connection);
void setMtu(uint16_t mtu);
void disconnected();
void secure(bool enabled);
void enableCapture(bool enabled, bool startBeep = false);
bool isStreaming();
uint32_t peakLevel();
void playCompletionBeep();
bool takeDashboardUpdate(DashboardUpdate& update);
void report();
}
