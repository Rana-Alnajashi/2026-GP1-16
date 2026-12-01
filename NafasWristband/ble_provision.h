/*
 * ble_provision.h - BLE WiFi Provisioning for Nafas Wristband
 *
 * Exposes a BLE GATT server with a custom service containing:
 *   - SSID characteristic (write)
 *   - Password characteristic (write)
 *   - Status characteristic (read/notify) for feedback to mobile app
 *
 * The mobile app writes SSID and password, then the ESP32 attempts
 * WiFi connection and reports status back via the status characteristic.
 *
 * Advertises as "NAFAS WRISTBAND" with bonding enabled for security.
 */


// #endif // BLE_PROVISION_H
#ifndef BLE_PROVISION_H
#define BLE_PROVISION_H

#include <Arduino.h>

String getHardwareDeviceID();
void bleProvisionStart();
void bleProvisionStop();
bool bleIsClientConnected();
bool bleHasNewCredentials();
String bleGetSSID();
String bleGetPassword();
String bleGetSessionToken();
void bleSetStatus(const String &status);
void bleClearCredentials();

#endif // BLE_PROVISION_H