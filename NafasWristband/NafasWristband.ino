// /*
//  * NafasWristband.ino - Main application for Nafas Smart Wristband
//  *
//  * ESP32 wristband firmware with AWS IoT Core (Secure MQTT)
//  * and Ownership Session Token (OST) lifecycle support.
//  */


#include "config.h"
#include "nvs_storage.h"
#include "ble_provision.h"
#include "wifi_manager.h"
#include "sensors.h"
#include "mqtt_manager.h"

// ======================== SYSTEM STATES ========================
enum SystemState {
  STATE_INIT,
  STATE_BLE_PROVISIONING,
  STATE_WIFI_CONNECTING,
  STATE_CLOUD_INIT,
  STATE_RUNNING
};

static SystemState systemState = STATE_INIT;

// Timing
static unsigned long lastUpload = 0;
static unsigned long lastWifiRetryInBle = 0;
static unsigned long lastBlink = 0;
static bool ledState = false;

// ======================== LED & HAPTIC HELPERS ========================
static void ledBlinkProvisioning() {
  if (millis() - lastBlink > 300) {
    lastBlink = millis();
    ledState = !ledState;
    digitalWrite(LED_BUILTIN_BLUE, ledState ? HIGH : LOW);
  }
}

static void ledSolid(bool on) {
  digitalWrite(LED_BUILTIN_BLUE, on ? HIGH : LOW);
}

static void vibrateSuccess() {
  for (int i = 0; i < 3; i++) {
    digitalWrite(VIBRATION_PIN, HIGH);
    delay(300);
    digitalWrite(VIBRATION_PIN, LOW);
    delay(300);
  }
}

// ======================== SETUP ========================
void setup() {
  Serial.begin(115200);
  Serial.println("\n========================================");
  Serial.println("  NAFAS WRISTBAND - Starting...");
  Serial.println("========================================\n");

  pinMode(VIBRATION_PIN, OUTPUT);
  pinMode(LED_BUILTIN_BLUE, OUTPUT);
  digitalWrite(VIBRATION_PIN, LOW);
  digitalWrite(LED_BUILTIN_BLUE, LOW);

  sensorsInit();
  nvsInit();
  nvsPrintNetworks();
  wifiInit();

  // Boot into Wi-Fi ONLY if both saved Wi-Fi AND an active owner session_token exist
  if (nvsGetWiFiCount() > 0 && nvsGetSessionToken().length() > 0) {
    Serial.println("[Main] Bound device with stored networks found, searching for 30s...");
    wifiConnectMulti();
    systemState = STATE_WIFI_CONNECTING;
  } else {
    Serial.println("[Main] Unbound device or no networks stored -> starting BLE provisioning...");
    nvsFactoryReset();
    bleProvisionStart();
    systemState = STATE_BLE_PROVISIONING;
  }
}

// ======================== MAIN LOOP ========================
void loop() {
  sensorsBsecRun();

  switch (systemState) {

    case STATE_BLE_PROVISIONING:
      ledBlinkProvisioning();

      // 1. New credentials received from iOS app over BLE
      if (bleHasNewCredentials()) {
        String ssid = bleGetSSID();
        String password = bleGetPassword();
        String sessionToken = bleGetSessionToken();

        ssid.trim();
        password.trim();
        sessionToken.trim();

        Serial.println("[Main] Credentials & Session Token received for: '" + ssid + "'");
        bleSetStatus("CONNECTING");

        nvsAddWiFi(ssid, password);
        nvsSetSessionToken(sessionToken);
        nvsPrintNetworks();

        wifiConnect(ssid, password);
        systemState = STATE_WIFI_CONNECTING;
        break;
      }

      // 2. If device is still bound (just temporarily out of WiFi range) and no phone is connected via BLE,
      //    periodically check every 45s if a known WiFi network came back online.
      if (nvsGetWiFiCount() > 0 && nvsGetSessionToken().length() > 0 && !bleIsClientConnected()) {
        if (millis() - lastWifiRetryInBle >= 45000) {
          lastWifiRetryInBle = millis();
          Serial.println("[Main] Bound device in BLE mode -> re-checking known WiFi networks...");
          wifiConnectMulti();
          systemState = STATE_WIFI_CONNECTING;
        }
      }
      break;

    case STATE_WIFI_CONNECTING: {
      WiFiState wState = wifiUpdate();
      if (wState == WIFI_STATE_CONNECTED) {
        Serial.println("[Main] WiFi connected!");
        bleSetStatus("SUCCESS");
        delay(1000);
        bleProvisionStop();
        systemState = STATE_CLOUD_INIT;
      }
      else if (wState == WIFI_STATE_FAILED) {
        Serial.println("[Main] Known WiFi not found within 30s -> opening Bluetooth...");
        bleSetStatus("FAILED");
        bleClearCredentials();
        wifiResetRetries();
        lastWifiRetryInBle = millis();

        bleProvisionStart();
        systemState = STATE_BLE_PROVISIONING;
      }
      break;
    }

    case STATE_CLOUD_INIT:
      if (mqttInit()) {
        vibrateSuccess();
        ledSolid(true);
        lastUpload = millis();
        systemState = STATE_RUNNING;
        Serial.println("[Main] Secure MQTT System running");
      } else {
        Serial.println("[Main] MQTT Init failed, will retry...");
        delay(2000);
      }
      break;

    case STATE_RUNNING: {
      WiFiState wState = wifiUpdate();
      if (wState != WIFI_STATE_CONNECTED) {
        Serial.println("[Main] WiFi lost -> searching known networks for 30s before opening BLE...");
        ledSolid(false);
        mqttDisconnect();
        wifiConnectMulti();
        systemState = STATE_WIFI_CONNECTING;
        break;
      }

      bool mqttReady = mqttMaintain();
      handleVibration();
      ledSolid(mqttReady);

      // Immediate wipe & BLE re-open upon Unbind command from previous owner
      if (mqttConsumeUnbindRequest()) {
        Serial.println("[Main] Unbind executed -> Stopping cloud, wiping NVS, opening BLE...");
        mqttDisconnect();
        wifiDisconnect();
        ledSolid(false);
        nvsFactoryReset();
        bleClearCredentials();
        bleProvisionStart();
        systemState = STATE_BLE_PROVISIONING;
        break;
      }

      if (millis() - lastUpload >= UPLOAD_INTERVAL_MS) {
        lastUpload = millis();

        SensorData data;
        sensorsRead(data);

        if (data.fingerDetected && data.healthValid) {
          Serial.printf("[Main] BPM=%d SpO2=%d%%\n", data.bpm, data.spo2);
        }

        if (mqttReady) {
          mqttUploadAll(data);
        }
      }
      break;
    }

    default:
      break;
  }
}