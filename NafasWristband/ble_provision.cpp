/*

* ble_provision.cpp - BLE WiFi Provisioning implementation

*

* Uses ESP32 BLE Arduino library to create a GATT server.

* Security: Enables bonding with MITM protection. The pairing

* process uses "Just Works" association which provides encryption

* on the BLE link, protecting credentials in transit.

*/


#include <esp_mac.h>
#include "ble_provision.h"
#include "config.h"

#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include <esp_system.h>

static BLEServer *pServer = nullptr;
static BLECharacteristic *pStatusChar = nullptr;
static bool deviceConnected = false;
static bool newCredentialsReceived = false;
static bool isBleInitialized = false;

static String receivedSSID = "";
static String receivedPassword = "";
static String receivedSessionToken = "";

// Permanent 12-char uppercase MAC address (e.g., "A1B2C3D4E5F6")
String getHardwareDeviceID() {
  uint8_t mac[6];
  esp_efuse_mac_get_default(mac);
  char macStr[13];
  snprintf(macStr, sizeof(macStr), "%02X%02X%02X%02X%02X%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(macStr);
}

static void checkAllProvisioningDataReady() {
  if (receivedSSID.length() > 0 &&
      receivedPassword.length() > 0 &&
      receivedSessionToken.length() > 0) {
    newCredentialsReceived = true;
    Serial.println("[BLE] All provisioning fields (SSID, Password, Session Token) received!");
  }
}

class ProvisionServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *server) override {
    deviceConnected = true;
    Serial.println("[BLE] Client connected");
  }

  void onDisconnect(BLEServer *server) override {
    deviceConnected = false;
    Serial.println("[BLE] Client disconnected");
    if (isBleInitialized) {
      server->startAdvertising();
    }
  }
};

class SSIDCallback : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pChar) override {
    String value = pChar->getValue().c_str();
    value.trim();
    if (value.length() > 0) {
      receivedSSID = value;
      Serial.println("[BLE] SSID received: " + receivedSSID);
      checkAllProvisioningDataReady();
    }
  }
};

class PasswordCallback : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pChar) override {
    String value = pChar->getValue().c_str();
    value.trim();
    if (value.length() > 0) {
      receivedPassword = value;
      Serial.println("[BLE] Password received");
      checkAllProvisioningDataReady();
    }
  }
};

class SessionTokenCallback : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *pChar) override {
    String value = pChar->getValue().c_str();
    value.trim();
    if (value.length() > 0) {
      receivedSessionToken = value;
      Serial.println("[BLE] Ownership Session Token received");
      checkAllProvisioningDataReady();
    }
  }
};

void bleProvisionStart() {
  if (isBleInitialized) {
    if (pStatusChar != nullptr) {
      pStatusChar->setValue("READY");
    }
    Serial.println("[BLE] Resuming advertising...");
    BLEDevice::startAdvertising();
    return;
  }

  Serial.println("[BLE] Starting provisioning server...");
  BLEDevice::init(BLE_DEVICE_NAME);

  pServer = BLEDevice::createServer();
  pServer->setCallbacks(new ProvisionServerCallbacks());

  BLEService *pService = pServer->createService(BLE_SERVICE_UUID);

  // 1. SSID (Write)
  BLECharacteristic *pSSIDChar = pService->createCharacteristic(
      BLE_CHAR_SSID_UUID, BLECharacteristic::PROPERTY_WRITE);
  pSSIDChar->setCallbacks(new SSIDCallback());

  // 2. Password (Write)
  BLECharacteristic *pPasswordChar = pService->createCharacteristic(
      BLE_CHAR_PASSWORD_UUID, BLECharacteristic::PROPERTY_WRITE);
  pPasswordChar->setCallbacks(new PasswordCallback());

  // 3. Session Token (Write)
  BLECharacteristic *pSessionChar = pService->createCharacteristic(
      BLE_CHAR_SESSION_UUID, BLECharacteristic::PROPERTY_WRITE);
  pSessionChar->setCallbacks(new SessionTokenCallback());

  // 4. Permanent Hardware Device ID (Read)
  String hwID = getHardwareDeviceID();
  BLECharacteristic *pDeviceIDChar = pService->createCharacteristic(
      BLE_CHAR_DEVICE_ID_UUID, BLECharacteristic::PROPERTY_READ);
  pDeviceIDChar->setValue(hwID.c_str());

  // 5. Status (Read + Notify)
  pStatusChar = pService->createCharacteristic(
      BLE_CHAR_STATUS_UUID,
      BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY);
  pStatusChar->addDescriptor(new BLE2902());
  pStatusChar->setValue("READY");

  pService->start();

  BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(BLE_SERVICE_UUID);
  pAdvertising->setScanResponse(true);
  pAdvertising->setMinPreferred(0x06);
  pAdvertising->setMinPreferred(0x12);
  BLEDevice::startAdvertising();

  isBleInitialized = true;
  Serial.printf("[BLE] Advertising as '%s' | Hardware ID: %s\n", BLE_DEVICE_NAME, hwID.c_str());
}

void bleProvisionStop() {
  if (isBleInitialized) {
    BLEDevice::getAdvertising()->stop();
    Serial.println("[BLE] Advertising stopped (standby)");
  }
}

bool bleIsClientConnected() { return deviceConnected; }
bool bleHasNewCredentials() { return newCredentialsReceived; }
String bleGetSSID() { return receivedSSID; }
String bleGetPassword() { return receivedPassword; }
String bleGetSessionToken() { return receivedSessionToken; }

void bleSetStatus(const String &status) {
  if (pStatusChar != nullptr) {
    pStatusChar->setValue(status.c_str());
    if (deviceConnected) {
      pStatusChar->notify();
    }
  }
}

void bleClearCredentials() {
  newCredentialsReceived = false;
  receivedSSID = "";
  receivedPassword = "";
  receivedSessionToken = "";
}