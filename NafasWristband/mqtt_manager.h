

#ifndef MQTT_MANAGER_H
#define MQTT_MANAGER_H

#include "sensors.h"

bool mqttInit();
bool mqttMaintain();
void mqttDisconnect();
void mqttUploadAll(const SensorData &data);
void handleVibration();
bool mqttConsumeUnbindRequest();

#endif