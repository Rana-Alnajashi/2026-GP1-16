<img width="1500" height="500" alt="White Minimalist Simple Aesthetic Name Twitter Header" src="https://github.com/user-attachments/assets/06978b48-b774-4364-8d60-429533aaab7f" />

# Nafas: Smart Asthma Monitoring System

**IT 497: Graduation Project Report, Product Release-2**

**Supervised by:** Dr. Joharah Khabti

| Team Member | Student ID |
|---|---|
| Raghad Abdulkareem Alhulwah | 444200453 |
| Ghalia Saad Alkhaldi | 444200534 |
| Rana Khalil Alnajashi | 444204737 |
| Mona Yousef Almogren | 444200847 |

## Overview

Nafas is an IoT system that supports continuous respiratory health awareness for children aged 5–12. A wristband collects physiological and environmental readings, a cloud model classifies asthma risk, and an iOS app informs caregivers. The project aligns with Saudi Vision 2030 digital health goals.

> **Disclaimer:** Nafas is an academic graduation prototype. It is not a medical device and has not been clinically validated. Do not rely on it for diagnosis or emergency decisions.

## Features

- Real-time monitoring of heart rate, SpO₂, activity, temperature, humidity, and air quality
- Three-level risk status: `normal`, `warning`, `attack`
- Haptic alerts on the wristband and status updates in the app
- Weather-based recommendations using WeatherKit
- BLE pairing and session-token device authentication

## Architecture

```
ESP32 Wristband ──MQTT/mTLS──► AWS IoT Core ──► Inference Service (Random Forest)
      ▲    ▲                                        │            │
      │    └──────────────── alerts ────────────────┘            ▼
      └──── BLE pairing ──── iOS App ◄──────────────────── Cloud Firestore
```

| Layer | Technology |
|---|---|
| Hardware | ESP32, MAX30102, MPU6050, BME688, vibration motor |
| Firmware | C/C++ (Arduino) |
| Communication | BLE, Wi-Fi, MQTT |
| Backend | Python, AWS IoT Core, Cloud Firestore |
| Machine learning | scikit-learn, XGBoost, CTGAN data |
| Mobile | Swift (iOS), WeatherKit |
| Tools | GitHub, Figma, Jira |

## 1. Wristband Firmware

**Hardware:** ESP32 Dev Module, MAX30102 (heart rate, SpO₂), MPU6050 (motion), BME688 (IAQ, VOC, temperature, humidity), vibration motor, 500 mAh LiPo with TP4056 USB-C charging.

| Connection | ESP32 Pin |
|---|---|
| I²C SDA (all sensors) | GPIO 21 |
| I²C SCL (all sensors) | GPIO 22 |
| Vibration motor | GPIO 12 |

**Flashing**

1. Install Arduino IDE 2.x and the Espressif ESP32 board package.
2. Install the libraries `PubSubClient`, `ArduinoJson`, `SparkFun MAX3010x Pulse and Proximity Sensor Library`, `MPU6050`, and Bosch `BSEC` / `BME68x`.
3. Place all sketch files in a folder named `NafasWristband/` and open `NafasWristband.ino`.
4. Select **ESP32 Dev Module** and the serial port, then **Verify** and **Upload**.
5. Optionally, check the logs in the Serial Monitor at `115200` baud.

**Operation:** On first boot (or after a remote unbind), the wristband advertises over BLE. The iOS app pairs it and provides the Wi-Fi credentials and session token. The wristband then publishes to `nafas/{MAC}/vitals` and listens on `nafas/{MAC}/alerts` (port `8883`). It falls back to BLE if no known network responds within 30 seconds.

## 2. Inference Service

For each telemetry message, `app.py`:

1. Validates the device binding and session token.
2. Loads the child's profile and today's latest peak flow (PEFR) reading.
3. Builds 15 features and runs `Nafas_RF_MultiClass_v2.joblib`.
4. Publishes the status to `nafas/{MAC}/alerts` and a training record to `nafas/datalake`.
5. Updates the child's latest telemetry in Firestore and logs attacks to history.

**Setup**

- Python 3.9+
- `pip install boto3 joblib firebase-admin google-cloud-firestore scikit-learn` (match the scikit-learn version used in training)
- AWS credentials with `iot:Publish` permission (region `us-east-1`)
- A Firestore database named `nafas`
- `firebase_credentials.json` and the model file in the working directory

The entry point is `handler(event, context)`. The event requires `device_id` (or `topic_device_id`) and `session_token`; sensor fields are `bpm`, `spo2`, `temp`, `hum`, `iaq`, `voc`, `x`, `y`, `z`.

## 3. Data and Model

| File | Description |
|---|---|
| `1st.csv`, `2nd.csv`, `3rd.csv` | Source asthma datasets (10,000 / 1,500 / 311 rows) |
| `Nafas.ipynb` | Merges and prepares the source data (binary labels) |
| `Nafas_CTGAN_MultiClass.csv` | Final synthetic training set: 11,000 rows, 15 features, 3 balanced classes |
| `train1.ipynb` | Tunes, evaluates, and saves the models (Google Colab) |

## Try the iOS App (TestFlight)

Scan the QR code below on your iPhone to install and test **Nafas** via Apple TestFlight:

<p align="center">
<img width="400" height="500" alt="Black and White Minimalist QR Code Instagram Post" src="https://github.com/user-attachments/assets/863911bf-3f61-440e-a22a-8fa6167ffef7" />
</p>

**Held-out test results (2,200 synthetic rows)**

| Model | Accuracy | Weighted F1 | Attack Recall |
|---|---|---|---|
| Random Forest (production) | 0.838 | 0.837 | 0.76 |
| XGBoost (baseline) | 0.841 | 0.840 | 0.76 |

## Security

- Device-to-cloud MQTT traffic is encrypted with mutual TLS.
- Telemetry is accepted only from bound devices with a valid session token.
- Never commit `firebase_credentials.json`, device certificates, or private keys.

## Limitations

- **Synthetic data:** Results do not reflect real-world accuracy. About one in four attacks was missed in testing.
- **Simulated features:** During data preparation, several sensor features were generated from the asthma label using hand-written rules.
- **Training/serving mismatch:** Categories in the training set do not consistently follow the thresholds used by the service.
- **Reproducibility:** The three-class CTGAN generation step is not included, data preparation is unseeded, and library versions are not pinned.
- **Default values:** Missing PEFR defaults to 350, and missing sensor fields default to healthy-looking values.

## Future Work

- Validate the model on real wristband data under appropriate ethical approval.
- Align training categories with the service rules and retrain.
- Improve attack recall.
- Add the CTGAN generation script, pinned dependencies, and dataset sources and licenses.
