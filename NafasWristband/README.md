# Nafas Inference Service

Real-time asthma risk inference for the Nafas wristband. The service receives sensor telemetry from a wristband (via AWS IoT), verifies the device and session, enriches the reading with the child's profile and latest peak-flow (PEFR) value, runs a Random Forest classifier, and publishes the resulting status (`normal`, `warning`, or `attack`) back to the device and the app.

## How it works

```
ESP32 wristband
   │  telemetry (MQTT)
   ▼
AWS IoT Core ──► handler(event, context)  (app.py)
                    │
                    ├─ 1. Validate device + session token   (Firestore: devices/{MAC})
                    ├─ 2. Load child profile + today's PEFR (Firestore: parents/{uid}/children/{id})
                    ├─ 3. Build 15 features and run the Random Forest model
                    ├─ 4. Publish alert         ► nafas/{device_id}/alerts
                    ├─ 5. Publish training row  ► nafas/datalake
                    └─ 6. Write to Firestore    ► latest_telemetry + history
```

## Requirements

- Python 3.9+
- Packages: `boto3`, `joblib`, `firebase-admin`, `google-cloud-firestore`, and `scikit-learn` (needed to unpickle the model; use the same version the model was trained with)
- AWS credentials with permission to call `iot:Publish` on the IoT data endpoint (region `us-east-1`)
- A Firebase service account key saved as `firebase_credentials.json`
- The trained model file `Nafas_RF_MultiClass_v2.joblib`

Both `firebase_credentials.json` and the model file are loaded from the working directory, so they must be baked into the Docker image (or mounted) next to `app.py`.

> **Keep `firebase_credentials.json` out of version control.** Add it to `.gitignore`.

## Input event

The `handler` expects a dict (for example, the decoded IoT message):

| Field | Required | Default | Description |
|---|---|---|---|
| `device_id` / `topic_device_id` | yes | – | Wristband MAC address (normalized to upper case) |
| `session_token` | yes | – | Must match `activeSessionToken` on the device document |
| `bpm` | no | 75 | Heart rate |
| `spo2` | no | 98 | Blood oxygen saturation (%) |
| `temp` | no | 24.0 | Ambient temperature |
| `hum` | no | 45.0 | Ambient humidity |
| `iaq` | no | 50.0 | Indoor air quality index |
| `voc` | no | 50.0 | Volatile organic compounds |
| `x`, `y`, `z` | no | 0.0 | Accelerometer axes (combined into one magnitude) |

## Model features

The model receives 15 features, in this exact order:

| # | Feature | Source / rule |
|---|---|---|
| 1 | Age | Computed from the child's `birthDate` (defaults to 10) |
| 2 | BMI | `weight / height²` (height converted from cm if > 3) |
| 3 | IAQ category | `iaq ≤ 100` → 0, `≤ 200` → 1, otherwise 2 |
| 4 | Activity level | magnitude `< 1.15` → 0, `≤ 3.0` → 1, otherwise 2 |
| 5 | Latest PEFR | Most recent reading from today (defaults to 350 if none) |
| 6 | IAQ | Raw value, rounded |
| 7 | VOC | Raw value, 1 decimal |
| 8 | SpO₂ | Raw value |
| 9 | Activity value | `sqrt(x² + y² + z²)` |
| 10 | Temperature | Raw value |
| 11 | Humidity | Raw value |
| 12 | Heart rate | Rounded to an integer |
| 13 | PEFR zone | `≥ 320` → 0, `≥ 200` → 1, otherwise 2 |
| 14 | SpO₂ category | `≥ 97` → 1, otherwise 0 |
| 15 | Sex | Male = 1, otherwise 0 |

The categorical rules must stay in sync with the `.map()` dictionaries used in the training notebook. If you change one, retrain the model.

**Output classes:** `0 = normal`, `1 = warning`, `2 = attack`.

## Firestore data model

The service uses the Firestore database named **`nafas`**.

**`devices/{MAC}`**: read-only for this service

| Field | Purpose |
|---|---|
| `status` | Must be `"bound"` |
| `activeSessionToken` | Compared (constant-time) with the incoming token |
| `ownerUid` | Parent's user ID |
| `childId` | Child document ID |

**`parents/{ownerUid}/children/{childId}`**

- Profile fields read: `birthDate`, `weight`, `height`, `gender`
- Subcollection `peakFlows`: documents with `timestamp` and `value` (PEFR)
- Written by this service:
  - `latest_telemetry`: the most recent record (merged into the child document)
  - Subcollection `history`: attack records only (see below)

## MQTT topics published

| Topic | QoS | Payload |
|---|---|---|
| `nafas/{device_id}/alerts` | 1 | `user_id`, `device_id`, `session_token`, `status`, `prediction`, and `metrics` (heart rate, SpO₂, activity value, latest PEFR) |
| `nafas/datalake` | 0 | Full enriched training record, including raw sensor values, class probabilities, and whether PEFR was actually measured today |

A failure to publish to the data lake is logged and does not affect the rest of the pipeline.

## Behaviour and tuning

Configuration lives at the top of `app.py`:

| Setting | Default | Effect |
|---|---|---|
| `LOG_TO_HISTORY` | `{"attack"}` | Statuses saved to the app's history. Add `"warning"` to include warnings. |
| `HISTORY_COOLDOWN_SECONDS` | 300 | At most one history record per child per 5 minutes |
| `TELEMETRY_WRITE_SECONDS` | 10 | `latest_telemetry` is rewritten when the status changes, or at most every 10 seconds |
| `USER_CACHE` TTL | 300 s (hard-coded) | Child profile and PEFR are cached for 5 minutes |

"Today" for PEFR readings starts at midnight **Riyadh time (UTC+3)**.

All caches and throttles are in memory, so they are per process or container and reset on a cold start.

## Responses

| Code | Meaning |
|---|---|
| 200 | Inference completed |
| 400 | Device binding is missing the owner or child ID |
| 403 | Unknown device, device not bound, or invalid/stale session token |
| 404 | Child profile not found |
| 500 | Unexpected error during inference |

## Security

- Telemetry is accepted only from devices with `status == "bound"` and a matching session token.
- Token comparison uses `hmac.compare_digest` to avoid timing leaks.
- Firestore writes go only to the child document resolved from the verified device binding, never from client-supplied IDs.
- Unauthorized telemetry is dropped and logged as `[SECURITY]`.

## Running

The module exposes `handler(event, context)` (Lambda-style). To test locally:

```python
from app import handler

event = {
    "device_id": "AA:BB:CC:DD:EE:FF",
    "session_token": "<activeSessionToken from Firestore>",
    "bpm": 92, "spo2": 96, "temp": 25.1, "hum": 40,
    "iaq": 120, "voc": 80, "x": 0.4, "y": 0.2, "z": 1.0,
}
print(handler(event, None))
```

This talks to the real Firestore and AWS IoT, so use a test device and child.

## Notes and limitations

- When no PEFR has been logged today, the service falls back to **350** and flags `pefr_measured: false` in the data lake record. The model still sees 350, which lands in the "green" zone.
- Missing sensor fields fall back to the defaults above, which look like healthy readings. Make sure the firmware sends all fields.
- Age is calculated with the server's local date (`date.today()`), not Riyadh time. This only matters around birthdays.
- The model is loaded once at startup, so replacing `Nafas_RF_MultiClass_v2.joblib` requires a restart or redeploy.
