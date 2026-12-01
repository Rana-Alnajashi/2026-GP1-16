import hmac
import json
import math
import os
import time
import warnings
import boto3
import joblib
from datetime import datetime, date, timedelta, timezone
import firebase_admin
from firebase_admin import credentials, firestore
from google.cloud.firestore_v1.base_query import FieldFilter

# The model was fitted with column names but we pass plain lists (faster); the warning is harmless.
warnings.filterwarnings("ignore", message="X does not have valid feature names")

# --- 1. AWS & Firebase Clients Setup ---
iot = boto3.client('iot-data', region_name='us-east-1')

if not firebase_admin._apps:
    cred = credentials.Certificate('firebase_credentials.json')
    firebase_admin.initialize_app(cred)

# Target the specific database named "nafas"
db = firestore.client(database_id="nafas")

# Load model directly from the Docker container disk (No S3 latency)
print("Loading model from local disk...")
model = joblib.load('Nafas_RF_MultiClass_v2.joblib')

RIYADH = timezone(timedelta(hours=3))

# --- 2. Configuration ---
USER_CACHE = {}

# History logging controls
LOG_TO_HISTORY = {"attack"}           # add "warning" here to log warnings in the app history too
HISTORY_COOLDOWN_SECONDS = 300        # at most one history record per child per 5 minutes
LAST_HISTORY_LOG = {}

# latest_telemetry is rewritten only when the status changes or every N seconds
TELEMETRY_WRITE_SECONDS = 10
LAST_TELEMETRY = {}                   # child_id -> (last_write_time, last_status)


def validate_ownership(device_id: str, incoming_token: str):
    """
    Verifies that the wristband MAC is currently 'bound' in Firestore and that
    the incoming session_token matches activeSessionToken.
    """
    if not device_id or not incoming_token:
        return None

    doc = db.collection("devices").document(device_id.upper()).get()
    if not doc.exists:
        return None

    data = doc.to_dict()
    if data.get("status") != "bound":
        return None

    active_token = data.get("activeSessionToken", "")
    if not active_token or not hmac.compare_digest(active_token, incoming_token):
        return None

    return {
        "owner_uid": data.get("ownerUid", ""),
        "child_id": data.get("childId", ""),
        "session_token": active_token
    }


def get_user_profile_and_pefr(owner_uid: str, child_id: str):
    """Fetch demographics and PEFR directly from the verified owner's child path."""
    current_time = time.time()
    cache_key = f"{owner_uid}:{child_id}"

    # Use cache if data was fetched less than 5 minutes ago
    if cache_key in USER_CACHE and (current_time - USER_CACHE[cache_key]['last_fetched'] < 300):
        return USER_CACHE[cache_key]

    print(f"Cache miss or expired for {cache_key}. Fetching from Firestore...")

    doc_ref = db.collection("parents").document(owner_uid).collection("children").document(child_id)
    snap = doc_ref.get()
    if not snap.exists:
        print(f"Child {child_id} not found under parent {owner_uid}.")
        return None

    data = snap.to_dict()

    # Calculate Age
    dob_raw = data.get('birthDate')
    age = 10
    if dob_raw:
        dob = dob_raw.date()
        today = date.today()
        age = today.year - dob.year - ((today.month, today.day) < (dob.month, dob.day))

    # Calculate BMI
    weight = float(data.get('weight', 30.0))
    height = float(data.get('height', 130.0))
    if height > 3.0:  # Convert cm to meters
        height = height / 100.0
    bmi = round(weight / (height ** 2), 2) if height > 0 else 18.0

    # Map sex_m
    gender = str(data.get('gender', 'Male')).lower()
    sex_m = 1 if gender in ['male', 'm'] else 0

    # Fetch today's PEFR readings (day starts at midnight Riyadh time, not UTC)
    today_start = datetime.now(RIYADH).replace(hour=0, minute=0, second=0, microsecond=0)
    readings_ref = doc_ref.collection('peakFlows')
    query = readings_ref.where(filter=FieldFilter('timestamp', '>=', today_start)).stream()

    docs_list = list(query)
    if docs_list:
        docs_list.sort(key=lambda d: d.to_dict().get('timestamp').timestamp(), reverse=True)
        latest_pefr = float(docs_list[0].to_dict().get('value', 0.0))
        pefr_measured = True
    else:
        latest_pefr = 350.0
        pefr_measured = False

    profile = {
        "age": age,
        "BMI": bmi,
        "sex_m": sex_m,
        "latest_pefr": latest_pefr,
        "pefr_measured": pefr_measured,
        "doc_path": doc_ref.path,
        "last_fetched": current_time
    }

    USER_CACHE[cache_key] = profile
    return profile


def handler(event, context):
    try:
        # 1. Extract hardware MAC address and session_token
        device_id = (event.get("device_id") or event.get("topic_device_id") or "").strip().upper()
        incoming_token = (event.get("session_token") or "").strip()

        # 2. Enforce Ownership & Session Token Isolation (replaces static config/active_child)
        ownership = validate_ownership(device_id, incoming_token)
        if not ownership:
            print(f"[SECURITY] Dropped unauthorized or stale telemetry for device {device_id}")
            return {"statusCode": 403, "body": json.dumps("Unauthorized or revoked session_token")}

        owner_uid = ownership["owner_uid"]
        user_id = ownership["child_id"]
        active_token = ownership["session_token"]

        if not owner_uid or not user_id:
            return {"statusCode": 400, "body": "Incomplete device binding in Firestore"}

        # 3. Retrieve verified child profile & PEFR
        profile = get_user_profile_and_pefr(owner_uid, user_id)
        if profile is None:
            return {"statusCode": 404, "body": f"Child {user_id} not found"}

        now = time.time()

        # 4. Extract hardware telemetry with safe defaults
        bpm = float(event.get('bpm', 75))
        spo2 = float(event.get('spo2', 98))
        temp = float(event.get('temp', 24.0))
        hum = float(event.get('hum', 45.0))
        iaqv = round(float(event.get('iaq', 50.0)))
        voc = round(float(event.get('voc', 50.0)), 1)

        # 5. Calculate activity_value magnitude
        x = float(event.get('x', 0.0))
        y = float(event.get('y', 0.0))
        z = float(event.get('z', 0.0))
        activity_val = round(math.sqrt(x**2 + y**2 + z**2), 2)

        # 6. Categorical rules: must match training notebook's .map() dictionaries
        if iaqv <= 100: iaqi = 0
        elif iaqv <= 200: iaqi = 1
        else: iaqi = 2

        spo2_cat = 1 if spo2 >= 97 else 0

        if activity_val < 1.15: activity_lvl = 0
        elif activity_val <= 3.0: activity_lvl = 1
        else: activity_lvl = 2

        pefr = profile['latest_pefr']
        if pefr >= 320: pefr_z = 0
        elif pefr >= 200: pefr_z = 1
        else: pefr_z = 2

        # 7. Assemble exact 15 features in a 2D array
        feature_values = [[
            profile['age'], profile['BMI'], iaqi, activity_lvl, profile['latest_pefr'],
            iaqv, voc, spo2, activity_val,
            temp, hum, int(round(bpm)), pefr_z, spo2_cat, profile['sex_m']
        ]]

        # 8. Run Random Forest inference
        prediction = int(model.predict(feature_values)[0])
        proba = model.predict_proba(feature_values)[0]
        print("features:", feature_values[0], "proba:", proba.round(3))
        status_map = {0: "normal", 1: "warning", 2: "attack"}
        status = status_map.get(prediction, "unknown")

        # 9. Publish alert to the device-specific topic (matches NafasMQTTManager & ESP32)
        iot.publish(
            topic=f"nafas/{device_id}/alerts",
            qos=1,
            payload=json.dumps({
                "user_id": user_id,
                "device_id": device_id,
                "session_token": active_token,
                "status": status,
                "prediction": prediction,
                "metrics": {
                    "heart_rate": bpm,
                    "spo2": spo2,
                    "activity_value": activity_val,
                    "latest_pefr": profile['latest_pefr']
                }
            })
        )

        # 10. Publish enriched training record to the S3 data lake
        try:
            training_record = {
                "timestamp": datetime.now(timezone.utc).isoformat(),
                "user_id": user_id,
                "device_id": device_id,
                "age": profile['age'],
                "bmi": profile['BMI'],
                "sex_m": profile['sex_m'],
                "bpm": bpm,
                "spo2": spo2,
                "temp": temp,
                "hum": hum,
                "iaq": iaqv,
                "voc": voc,
                "x": x,
                "y": y,
                "z": z,
                "activity_value": activity_val,
                "pefr": profile['latest_pefr'],
                "pefr_measured": profile['pefr_measured'],
                "proba": [round(float(p), 4) for p in proba],
                "prediction": prediction,
                "status": status
            }
            iot.publish(
                topic='nafas/datalake',
                qos=0,
                payload=json.dumps(training_record)
            )
        except Exception as lake_err:
            print(f"Failed to publish to data lake: {lake_err}")

        # 11. Write hot data to Firestore strictly under the verified owner's child document
        child_ref = db.document(profile['doc_path'])
        record = {
            "timestamp": firestore.SERVER_TIMESTAMP,
            "bpm": bpm,
            "spo2": spo2,
            "temp": temp,
            "hum": hum,
            "iaq": iaqv,
            "voc": voc,
            "activity": activity_val,
            "pefr": profile['latest_pefr'],
            "status": status,
            "prediction": prediction,
            "deviceId": device_id,
            "sessionToken": active_token
        }

        try:
            last_time, last_status = LAST_TELEMETRY.get(user_id, (0, None))
            if status != last_status or now - last_time >= TELEMETRY_WRITE_SECONDS:
                child_ref.set({"latest_telemetry": record}, merge=True)
                LAST_TELEMETRY[user_id] = (now, status)

            if status in LOG_TO_HISTORY and now - LAST_HISTORY_LOG.get(user_id, 0) >= HISTORY_COOLDOWN_SECONDS:
                child_ref.collection("history").add(record)
                LAST_HISTORY_LOG[user_id] = now

        except Exception as db_err:
            print(f"Failed to write to Firebase: {db_err}")

        return {"statusCode": 200, "body": f"Inference complete: {status} for user: {user_id}"}

    except Exception as e:
        print(f"Error during inference: {e}")
        return {"statusCode": 500, "body": str(e)}