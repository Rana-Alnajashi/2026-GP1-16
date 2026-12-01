
#include "mqtt_manager.h"
#include "config.h"
#include "ble_provision.h"
#include "nvs_storage.h"
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <time.h>

WiFiClientSecure secureClient;
PubSubClient mqttClient(secureClient);

static String vitalsTopic = "";
static String alertsTopic = "";
static bool unbindRequested = false;

enum VibrationMode { VIB_OFF, VIB_WARNING, VIB_ATTACK };
static VibrationMode currentMode = VIB_OFF;
static unsigned long vibrationEndTime = 0;
static int lastProcessedPrediction = -1;

static void syncTime() {
  Serial.println("[MQTT] Syncing time for SSL...");
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  time_t now = time(nullptr);
  while (now < 24 * 3600) {
    delay(500);
    now = time(nullptr);
  }
  Serial.println("\n[MQTT] Time synced!");
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String message = "";
  for (unsigned int i = 0; i < length; i++) message += (char)payload[i];

  Serial.printf("\n[MQTT ALERT RECEIVED] Topic: %s | Payload: %s\n", topic, message.c_str());
  String lowerMsg = message;
  lowerMsg.toLowerCase();

  // 1. Check for Remote Ownership Revocation / Unbind Command
  if (lowerMsg.indexOf("\"command\":\"unbind\"") >= 0 ||
      lowerMsg.indexOf("\"command\": \"unbind\"") >= 0 ||
      lowerMsg.indexOf("factory_reset") >= 0) {
    Serial.println(">>> [OWNERSHIP] Remote UNBIND command received! Wiping device... <<<");
    currentMode = VIB_OFF;
    digitalWrite(VIBRATION_PIN, LOW);
    lastProcessedPrediction = -1;
    unbindRequested = true;
    return;
  }

  // 2. Verify session_token if included in the alert payload
  String activeToken = nvsGetSessionToken();
  if (activeToken.length() == 0) {
    Serial.println("[MQTT] Ignoring alert: device is currently unbound.");
    return;
  }
  if (message.indexOf("\"session_token\"") >= 0 && message.indexOf(activeToken) < 0) {
    Serial.println("[MQTT] Ignoring alert: session_token mismatch (stale owner).");
    return;
  }

  // 3. State-tracked Haptic Feedback
  int incomingPrediction = -1;
  if (lowerMsg.indexOf("attack") >= 0 || lowerMsg.indexOf("\"prediction\":2") >= 0 || lowerMsg.indexOf("\"prediction\": 2") >= 0) {
    incomingPrediction = 2;
  } else if (lowerMsg.indexOf("warning") >= 0 || lowerMsg.indexOf("\"prediction\":1") >= 0 || lowerMsg.indexOf("\"prediction\": 1") >= 0) {
    incomingPrediction = 1;
  } else if (lowerMsg.indexOf("normal") >= 0 || lowerMsg.indexOf("\"prediction\":0") >= 0 || lowerMsg.indexOf("\"prediction\": 0") >= 0) {
    incomingPrediction = 0;
  }

  if (incomingPrediction != -1 && incomingPrediction != lastProcessedPrediction) {
    lastProcessedPrediction = incomingPrediction;
    if (incomingPrediction == 2) {
      currentMode = VIB_ATTACK;
      vibrationEndTime = millis() + 30000;
    } else if (incomingPrediction == 1) {
      currentMode = VIB_WARNING;
      vibrationEndTime = millis() + 10000;
    } else if (incomingPrediction == 0) {
      currentMode = VIB_OFF;
      digitalWrite(VIBRATION_PIN, LOW);
    }
  }
}

bool mqttInit() {
  String hwID = getHardwareDeviceID();
  vitalsTopic = String(MQTT_TOPIC_PREFIX) + hwID + String(MQTT_VITALS_SUFFIX);
  alertsTopic = String(MQTT_TOPIC_PREFIX) + hwID + String(MQTT_ALERTS_SUFFIX);
  unbindRequested = false;

  syncTime();
  secureClient.setCACert(root_ca);
  secureClient.setCertificate(device_cert);
  secureClient.setPrivateKey(device_private_key);

  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
  mqttClient.setBufferSize(1024);
  mqttClient.setKeepAlive(60);

  return mqttMaintain();
}

bool mqttMaintain() {
  if (mqttClient.connected()) {
    mqttClient.loop();
    return true;
  }

  Serial.print("[MQTT] Connecting to AWS IoT...");
  String clientId = "NafasBand-" + getHardwareDeviceID();

  if (mqttClient.connect(clientId.c_str())) {
    Serial.println(" CONNECTED!");
    mqttClient.subscribe(alertsTopic.c_str());
    Serial.printf("[MQTT] Subscribed to: %s\n", alertsTopic.c_str());
    return true;
  } else {
    Serial.print(" FAILED, rc=");
    Serial.println(mqttClient.state());
    return false;
  }
}

void mqttDisconnect() {
  if (mqttClient.connected()) {
    mqttClient.disconnect();
  }
}

void mqttUploadAll(const SensorData &data) {
  if (!mqttClient.connected()) return;

  String sessionToken = nvsGetSessionToken();
  if (sessionToken.length() == 0) {
    Serial.println("[MQTT] Upload blocked: no active ownership session_token.");
    return;
  }

  String hwID = getHardwareDeviceID();
  char payload[384];
  snprintf(payload, sizeof(payload),
    "{\"device_id\":\"%s\",\"session_token\":\"%s\",\"bpm\":%d,\"spo2\":%d,\"temp\":%.1f,\"hum\":%.1f,\"iaq\":%.1f,\"co2\":%.1f,\"voc\":%.1f,\"x\":%.2f,\"y\":%.2f,\"z\":%.2f}",
    hwID.c_str(), sessionToken.c_str(),
    data.bpm, data.spo2, data.temperature, data.humidity,
    data.iaq, data.co2, data.voc, data.x, data.y, data.z
  );

  Serial.printf("[MQTT] Publishing to %s: %s\n", vitalsTopic.c_str(), payload);
  mqttClient.publish(vitalsTopic.c_str(), payload);
}

void handleVibration() {
  if (currentMode == VIB_OFF) return;

  if (millis() > vibrationEndTime) {
    currentMode = VIB_OFF;
    digitalWrite(VIBRATION_PIN, LOW);
    return;
  }

  unsigned long now = millis();
  if (currentMode == VIB_WARNING) {
    digitalWrite(VIBRATION_PIN, ((now % 1000) < 200) ? HIGH : LOW);
  } else if (currentMode == VIB_ATTACK) {
    digitalWrite(VIBRATION_PIN, ((now % 800) < 600) ? HIGH : LOW);
  }
}

bool mqttConsumeUnbindRequest() {
  if (unbindRequested) {
    unbindRequested = false;
    return true;
  }
  return false;
}