/*
 * nvs_storage.h - Multi-WiFi credential storage (up to 3 networks)
 *
 * Stores WiFi networks in NVS using indexed keys:
 *   ssid0/pass0, ssid1/pass1, ssid2/pass2
 *
 * On boot, wifi_manager tries each stored network in order.
 * New networks received via BLE are added (not overwritten),
 * unless the SSID already exists (duplicate prevention).
 * When full, the oldest entry (index 0) is removed and
 * entries shift down.
 */

#ifndef NVS_STORAGE_H
#define NVS_STORAGE_H

#include <Arduino.h>
#include "config.h"

void nvsInit();
bool nvsAddWiFi(const String &ssid, const String &password);
int nvsGetWiFiCount();
bool nvsGetWiFi(int index, String &ssid, String &password);
void nvsRemoveWiFi(const String &ssid);
void nvsClearAllWiFi();
void nvsPrintNetworks();

// Ownership Session Token storage
void nvsSetSessionToken(const String &token);
String nvsGetSessionToken();
void nvsClearSessionToken();
void nvsFactoryReset();

#endif // NVS_STORAGE_H