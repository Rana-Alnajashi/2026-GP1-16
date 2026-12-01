/*
 * config.h - Central configuration for Nafas Wristband
 *
 * All tunable parameters in one place. Hardware pins, timing,
 * Firebase credentials, and BLE config.
 */

#ifndef CONFIG_H
#define CONFIG_H

// ======================== HARDWARE PINS ========================
#define I2C_SDA           21
#define I2C_SCL           22
#define VIBRATION_PIN     12
#define LED_BUILTIN_BLUE  2

// ======================== TIMING ========================
#define UPLOAD_INTERVAL_MS    15000   // Sensor upload interval
#define WIFI_CONNECT_TIMEOUT  15000   // Max ms to wait for WiFi connect per network
#define WIFI_SEARCH_TOTAL_TIMEOUT 30000   // 30 seconds max to find known WiFi before opening BLE
#define WIFI_RETRY_MAX        2       // Retries per network before trying next

// ======================== SENSOR CONFIG ========================
#define HR_BUFFER_SIZE        100     // MAX30102 sample buffer size
#define BPM_MIN_VALID         50      // Minimum plausible BPM
#define BPM_MAX_VALID         150     // Maximum plausible BPM
#define SPO2_MIN_VALID        70      // Minimum plausible SpO2%
#define IR_FINGER_THRESHOLD   50000   // IR value below this = no finger on sensor
#define HR_FILTER_SIZE        5       // Moving average window for BPM
#define SPO2_FILTER_SIZE      5       // Moving average window for SpO2

// ======================== BATTERY (simulated) ========================
#define BATTERY_CAPACITY_MAH  500     // Li-Po capacity in mAh
#define BATTERY_DRAW_MA       200     // Estimated average current draw (mA)

// ======================== BLE ========================
#define BLE_DEVICE_NAME   "NAFAS WRISTBAND"

// BLE Service and Characteristic UUIDs
#define BLE_SERVICE_UUID          "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define BLE_CHAR_SSID_UUID        "beb5483e-36e1-4688-b7f5-ea07361b26a8"
#define BLE_CHAR_PASSWORD_UUID    "1c95d5e3-d8f7-413a-bf3d-7a2e5d7be87e"
#define BLE_CHAR_STATUS_UUID      "d1a7e84c-5ef2-4d9a-b9c3-f8a6b3c21e07"
#define BLE_CHAR_DEVICE_ID_UUID   "e2b8f95d-6f03-4e0b-c0d4-09b7c4d32f08" // Read permanent MAC
#define BLE_CHAR_SESSION_UUID     "f3c90a6e-7014-4f1c-d1e5-1ac8d5e43019" // Write session_token

// ======================== NVS ========================
#define NVS_NAMESPACE      "wifi_creds"
#define NVS_MAX_NETWORKS   3          // Store up to 3 WiFi networks

// --- AWS MQTT CONFIGURATION ---
#define MQTT_BROKER         "a3pvlg4bqgjvl6-ats.iot.us-east-1.amazonaws.com"
#define MQTT_PORT           8883
#define MQTT_TOPIC_PREFIX   "nafas/"
#define MQTT_VITALS_SUFFIX  "/vitals"
#define MQTT_ALERTS_SUFFIX  "/alerts"


// 1. Amazon Root CA 1
static const char* root_ca = R"EOF(
-----BEGIN CERTIFICATE-----
MIIDQTCCAimgAwIBAgITBmyfz5m/jAo54vB4ikPmljZbyjANBgkqhkiG9w0BAQsF
ADA5MQswCQYDVQQGEwJVUzEPMA0GA1UEChMGQW1hem9uMRkwFwYDVQQDExBBbWF6
b24gUm9vdCBDQSAxMB4XDTE1MDUyNjAwMDAwMFoXDTM4MDExNzAwMDAwMFowOTEL
MAkGA1UEBhMCVVMxDzANBgNVBAoTBkFtYXpvbjEZMBcGA1UEAxMQQW1hem9uIFJv
b3QgQ0EgMTCCASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBALJ4gHHKeNXj
ca9HgFB0fW7Y14h29Jlo91ghYPl0hAEvrAIthtOgQ3pOsqTQNroBvo3bSMgHFzZM
9O6II8c+6zf1tRn4SWiw3te5djgdYZ6k/oI2peVKVuRF4fn9tBb6dNqcmzU5L/qw
IFAGbHrQgLKm+a/sRxmPUDgH3KKHOVj4utWp+UhnMJbulHheb4mjUcAwhmahRWa6
VOujw5H5SNz/0egwLX0tdHA114gk957EWW67c4cX8jJGKLhD+rcdqsq08p8kDi1L
93FcXmn/6pUCyziKrlA4b9v7LWIbxcceVOF34GfID5yHI9Y/QCB/IIDEgEw+OyQm
jgSubJrIqg0CAwEAAaNCMEAwDwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMC
AYYwHQYDVR0OBBYEFIQYzIU07LwMlJQuCFmcx7IQTgoIMA0GCSqGSIb3DQEBCwUA
A4IBAQCY8jdaQZChGsV2USggNiMOruYou6r4lK5IpDB/G/wkjUu0yKGX9rbxenDI
U5PMCCjjmCXPI6T53iHTfIUJrU6adTrCC2qJeHZERxhlbI1Bjjt/msv0tadQ1wUs
N+gDS63pYaACbvXy8MWy7Vu33PqUXHeeE6V/Uq2V8viTO96LXFvKWlJbYK8U90vv
o/ufQJVtMVT8QtPHRh8jrdkPSHCa2XV4cdFyQzR1bldZwgJcJmApzyMZFo6IQ6XU
5MsI+yMRQ+hDKXJioaldXgjUkK642M4UwtBV8ob2xJNDd2ZhwLnoQdeXeGADbkpy
rqXRfboQnoZsG4q5WTP468SQvvG5
-----END CERTIFICATE-----
)EOF";

// 2. Device Certificate (xxx-certificate.pem.crt)
static const char* device_cert = R"EOF(
-----BEGIN CERTIFICATE-----
MIIDWTCCAkGgAwIBAgIUW9G0FvtgnFTBzfthdKWSk/TiM/wwDQYJKoZIhvcNAQEL
BQAwTTFLMEkGA1UECwxCQW1hem9uIFdlYiBTZXJ2aWNlcyBPPUFtYXpvbi5jb20g
SW5jLiBMPVNlYXR0bGUgU1Q9V2FzaGluZ3RvbiBDPVVTMB4XDTI2MTAwNzE5MjEz
OVoXDTQ5MTIzMTIzNTk1OVowHjEcMBoGA1UEAwwTQVdTIElvVCBDZXJ0aWZpY2F0
ZTCCASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBALvsj7D2eAQra9r4sDJ5
cQ6KShBFn+C8495N2TotyXamYTyEIBagroC5e4xQDdLnVkcAfwdlBVh/cJDSLcSe
r987mDKiI+VI9fSbKHqb56Q8v9TNVipDOXGKTbWKdYkkKuWWqvMBm8AK0N9qgN4E
jnoKwNY5KWZ+6LIFfxCuVPrCHocsVI+JxRneftkLCpds3CwIC54s3C10ZUAoqKxA
IrL4gZJ3mra5kovyWV2Q2F1wWyI5mFs66/Xujy659QuEy06ZD5OXyVF+aaAUZguf
UvVwgL4sCXp8fbRcWR6kwu1SsuDgwGtvh1YsQfiW/rQUUKSVhE606CgjblTWqXx1
yqcCAwEAAaNgMF4wHwYDVR0jBBgwFoAUDrQoSdool2VjCA8ozklhP9h54oswHQYD
VR0OBBYEFGWCPn41EatFpzhh9PgLHiudICM2MAwGA1UdEwEB/wQCMAAwDgYDVR0P
AQH/BAQDAgeAMA0GCSqGSIb3DQEBCwUAA4IBAQBUMo8CRTKGvb/WF6TI8GXV8B2M
4m8GFSexkiRT9/o5/pGeIQ56HkDJKip4gqr/yFTbSH+JvHwbbONsCgbNzfB1eeOg
cPKetESYWqj+vkK3q5WrsHaL0v/8w64DOm/OGox7h9+8zURGgahx/gMBriVeXZT1
Ec7IwyxXLuBwUm0rHcscuX0UsGQl4M/zYXsdLD3AwaojN6ZhrncfWMDL8qxcHvaW
05ZXn+uDKiWSMz6+UyZyz/cHPmScMzeu1sV9Sox5OgQxROjM0/3luXWBTrpxVNOj
qTVtLrGd+oKTs2jT08+LrTb/WnrOR56heV17CCq0KDoxYNK2uzuGV2WPhMrh
-----END CERTIFICATE-----
)EOF";

// 3. Private Key (xxx-private.pem.key)
static const char* device_private_key = R"EOF(
-----BEGIN RSA PRIVATE KEY-----
MIIEowIBAAKCAQEAu+yPsPZ4BCtr2viwMnlxDopKEEWf4Lzj3k3ZOi3JdqZhPIQg
FqCugLl7jFAN0udWRwB/B2UFWH9wkNItxJ6v3zuYMqIj5Uj19JsoepvnpDy/1M1W
KkM5cYpNtYp1iSQq5Zaq8wGbwArQ32qA3gSOegrA1jkpZn7osgV/EK5U+sIehyxU
j4nFGd5+2QsKl2zcLAgLnizcLXRlQCiorEAisviBkneatrmSi/JZXZDYXXBbIjmY
Wzrr9e6PLrn1C4TLTpkPk5fJUX5poBRmC59S9XCAviwJenx9tFxZHqTC7VKy4ODA
a2+HVixB+Jb+tBRQpJWETrToKCNuVNapfHXKpwIDAQABAoIBAGlWsTUA80VjEZIs
1Jd2e2krG1kDrhrLxu9Vs+5ovAVGPjst1M7aQvblAdwlA5q1Eie6n3oFpnl09iQ3
rHAKg4seXLIFMRnVTAlQ79/KhI4Lf3xJnYMTK5/5ZpXchwXYwDLxweF1hVigt3SE
vre01iiS3oU2hX5upQElE5TGI9xq/KGokG+fUVPleCjfhFonb+1FOuYdgsgKmR2U
czAJBAnXn+KqSBz6fGE+nrhsK19CqFcuLFI9ydsEgq7gmYJd3ao+8xq/OBkTPJSq
/Wo9t7fdSOBo0KANts4Gl1OszQvciCGD7lPKaPYseordpV5q5EglRRi86lsY7VZA
QZZFLAECgYEA8cMvd2GfZ6vYuYtjLOp0IMGTAYjnsTdJclnVpwvgTjhi+ENPyEVL
pxKS1RNE8xiOsVTRtR92qK/1vafk3lWBLQTjIhrvOBfzIgk8eRdMU1FwdtyyGC/i
2VfLF+OpAaYYvetZHZcYK7yj2v3TD2x/7WJqvxXsUoa4535foEs1hSUCgYEAxv21
J/AJIcF8xE+4f52AsJFVijoeFNijlPYP/ZTOEslVBcfy5ZH4AD4XRCEwcMkFSi4H
h1sjgm51CyXOVyLlg3jJWMbNdBDhNJRWdiwbdXSUGmYJNembtnQ5IkYavxlyAz6W
sH1sV5TsaUUT4JbaY8t3Y5AvJC5TuOf8qu5OFNsCgYEAvhdkmQ+PUOqT68AnaMeo
K6FIv2owEu2PuHPeRAxYf+hiGSaD8spZo7I89YDDNAlZGSHCChIFMLm6FTeQAylj
+kvfc4+ODKL4LwjoHaYuA00DitIYzl/IlHAtZklBN+Sri5kjZtrIzIr0o1n0vCnp
pHM/z6OjP3hiptJ8ygKYwGkCgYB7Bb0qvL6YjOua3oJ8+x3li2Rr+bRBRRIU9O87
4fRpLumOkmg7v7uoQrrVlwNApzbK/pwO9ayFZc6cnrnrqxpj5pfsd7PrTsg8Xnz5
wBkVy4YIsA5/szZeXYo5A0hj3tJa6SX2ZQRHPT3PczJvxjOsQM1F040hfDaseVf/
QScqwwKBgAbW9GjjG/++RC4/Gha/UeJk6nlmpmDy7vir7Dgrs202+M6qQwiRcSpe
OG0/40va37fqO1Y0UDDISqAS3wW4bbUFJPm6GOFLyNGwNdCYjn/iRfaFrT9eKgHH
SptmguI60J+8UhTZp2wu0T6BHjTeef4Lto6pN628vDwt48k8XZ/a
-----END RSA PRIVATE KEY-----
)EOF";

#endif // CONFIG_H