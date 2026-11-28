import Foundation
import CocoaMQTT
import Combine
import Security

// 1. Define the struct to match your AWS Lambda JSON payload
struct NafasAlertPayload: Codable {
    let userId: String
    let deviceId: String?
    let sessionToken: String?
    let status: String
    let prediction: Int
    let metrics: Metrics

    struct Metrics: Codable {
        let heartRate: Double
        let spo2: Double
        let activityValue: Double
        let latestPefr: Double

        enum CodingKeys: String, CodingKey {
            case heartRate = "heart_rate"
            case spo2
            case activityValue = "activity_value"
            case latestPefr = "latest_pefr"
        }
    }

    enum CodingKeys: String, CodingKey {
        case userId = "user_id"
        case deviceId = "device_id"
        case sessionToken = "session_token"
        case status
        case prediction
        case metrics
    }
}

class NafasMQTTManager: ObservableObject {
    static let shared = NafasMQTTManager()

    private var mqttClient: CocoaMQTT?
    private var currentChildID: String?
    private var activeVitalsTopic: String?
    private var activeAlertsTopic: String?

    @Published var latestMLAlert: NafasAlertPayload?

    func connect(for childID: String, deviceID: String) {
        if mqttClient != nil {
            disconnect()
        }

        let cleanDeviceID = deviceID.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !cleanDeviceID.isEmpty else { return }

        self.currentChildID = childID
        let vitalsTopic = "nafas/\(cleanDeviceID)/vitals"
        let alertsTopic = "nafas/\(cleanDeviceID)/alerts"
        self.activeVitalsTopic = vitalsTopic
        self.activeAlertsTopic = alertsTopic

        let clientID = "NafasBand-iOS-\(UUID().uuidString.prefix(4))"

        mqttClient = CocoaMQTT(clientID: clientID, host: "a3pvlg4bqgjvl6-ats.iot.us-east-1.amazonaws.com", port: 8883)
        mqttClient?.enableSSL = true

        // ---------------------------------------------------------
        // AWS SECURITY: LOAD THE .P12 CERTIFICATE
        // ---------------------------------------------------------
        if let path = Bundle.main.path(forResource: "cer_nafas", ofType: "p12") {
            if let certData = try? Data(contentsOf: URL(fileURLWithPath: path)) {
                let options: [String: Any] = [kSecImportExportPassphrase as String: "123"]
                var rawItems: CFArray?
                let status = SecPKCS12Import(certData as CFData, options as CFDictionary, &rawItems)

                if status == errSecSuccess, let items = rawItems as? [[String: Any]], let firstItem = items.first {
                    if let identityObj = firstItem[kSecImportItemIdentity as String] {
                        let identity = identityObj as! SecIdentity
                        mqttClient?.sslSettings = [
                            kCFStreamSSLCertificates as String: [identity] as NSArray
                        ]
                        print("[MQTT Security] VIP Pass (.p12) loaded successfully!")
                    }
                } else {
                    print("[MQTT Security] ❌ ERROR: Wrong password or corrupted .p12 file.")
                }
            }
        } else {
            print("[MQTT Security] ❌ ERROR: .p12 file not found in Xcode! Check Target Membership.")
        }
        // ---------------------------------------------------------

        mqttClient?.didConnectAck = { mqtt, ack in
            if ack == .accept {
                print("[MQTT] ✅ Connected to AWS IoT Core!")
                mqtt.subscribe(vitalsTopic, qos: .qos1)
                mqtt.subscribe(alertsTopic, qos: .qos1)
                print("[MQTT] Subscribed to '\(vitalsTopic)' and '\(alertsTopic)'")
            } else {
                print("[MQTT] ❌ Connection Refused by AWS. Ack: \(ack)")
            }
        }

        mqttClient?.didReceiveMessage = { [weak self] _, message, _ in
            if message.topic == alertsTopic {
                print("[MQTT] 🚨 ML ALERT RECEIVED: \(message.string ?? "")")
                self?.handleIncomingAlert(message.string)
            } else if message.topic == vitalsTopic {
                print("[MQTT] 📥 RECEIVED DATA: \(message.string ?? "")")
                self?.handleIncomingData(message.string, for: childID, deviceID: cleanDeviceID)
            }
        }

        mqttClient?.connect()
    }

    func disconnect() {
        mqttClient?.disconnect()
        mqttClient = nil
        currentChildID = nil
        activeVitalsTopic = nil
        activeAlertsTopic = nil
        DispatchQueue.main.async {
            self.latestMLAlert = nil
        }
        print("[MQTT] Disconnected")
    }

    // MARK: - Publishing to AWS Broker
    func publish(topic: String, message: String) {
        guard let client = mqttClient, client.connState == .connected else {
            print("[MQTT] ❌ Cannot publish. Client is not connected to AWS.")
            return
        }

        client.publish(topic, withString: message, qos: .qos1)
        print("[MQTT] 🚀 Published to topic '\(topic)': \(message)")
    }

    // Decode the ML JSON, update the UI card, and trigger the system notification
        private func handleIncomingAlert(_ payload: String?) {
            guard let activeChildID = currentChildID,
                  let child = NafasStore.shared.children.first(where: { $0.id.uuidString == activeChildID }),
                  child.isConnected else { return }

            guard let payload = payload, let data = payload.data(using: .utf8) else { return }
            if payload.contains("\"command\":\"unbind\"") || payload.contains("\"command\": \"unbind\"") {
                return
            }
            do {
                let decodedAlert = try JSONDecoder().decode(NafasAlertPayload.self, from: data)
                let targetChildID = (decodedAlert.userId == "default_user") ? activeChildID : decodedAlert.userId
                Task { @MainActor in
                    self.latestMLAlert = decodedAlert
                    NafasNotificationManager.shared.handleMLAlert(
                        status: decodedAlert.status,
                        userId: targetChildID
                    )
                }
            } catch {
                print("[MQTT] ❌ Failed to decode ML Alert: \(error)")
            }
        }
    
    var isSendingUnbind = false

        // MARK: - Send Unbind Command & Disconnect
        func sendUnbindAndDisconnect(deviceID: String, sessionToken: String) async {
            isSendingUnbind = true
            defer { isSendingUnbind = false }

            let cleanDeviceID = deviceID.uppercased().trimmingCharacters(in: .whitespacesAndNewlines)
            guard !cleanDeviceID.isEmpty else {
                disconnect()
                return
            }

            let alertsTopic = "nafas/\(cleanDeviceID)/alerts"
            let unbindPayload = "{\"command\":\"unbind\",\"session_token\":\"\(sessionToken)\"}"

            // If not currently connected, reconnect briefly to deliver the unbind command
            if mqttClient == nil || mqttClient?.connState != .connected {
                await MainActor.run {
                    self.connect(for: self.currentChildID ?? "", deviceID: cleanDeviceID)
                }
                for _ in 0..<30 {
                    if mqttClient?.connState == .connected { break }
                    try? await Task.sleep(nanoseconds: 100_000_000) // wait up to 3s for TLS handshake
                }
            }

            if let client = mqttClient, client.connState == .connected {
                client.publish(alertsTopic, withString: unbindPayload, qos: .qos1)
                print("[MQTT] 🚀 Published UNBIND to '\(alertsTopic)': \(unbindPayload)")
                // Give TLS socket 600ms to flush the packet to AWS IoT Core before closing
                try? await Task.sleep(nanoseconds: 600_000_000)
            } else {
                print("[MQTT] ⚠️ Could not connect to publish UNBIND command")
            }

            disconnect()
        }
    
    // MARK: - Send Unbind Command & Disconnect
        func sendUnbindAndDisconnect(deviceID: String, sessionToken: String) {
            let cleanDeviceID = deviceID.uppercased().trimmingCharacters(in: .whitespacesAndNewlines)
            guard !cleanDeviceID.isEmpty else {
                disconnect()
                return
            }

            let alertsTopic = "nafas/\(cleanDeviceID)/alerts"
            let unbindPayload = "{\"command\":\"unbind\",\"session_token\":\"\(sessionToken)\"}"

            if let client = mqttClient, client.connState == .connected {
                client.publish(alertsTopic, withString: unbindPayload, qos: .qos1)
                print("[MQTT] 🚀 Published UNBIND to '\(alertsTopic)': \(unbindPayload)")
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) { [weak self] in
                    self?.disconnect()
                }
            } else {
                connect(for: currentChildID ?? "", deviceID: cleanDeviceID)
                let previousAck = mqttClient?.didConnectAck
                mqttClient?.didConnectAck = { [weak self] mqtt, ack in
                    previousAck?(mqtt, ack)
                    if ack == .accept {
                        mqtt.publish(alertsTopic, withString: unbindPayload, qos: .qos1)
                        print("[MQTT] 🚀 Published UNBIND after reconnect to '\(alertsTopic)'")
                        DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) {
                            self?.disconnect()
                        }
                    }
                }
            }
        }

    // Handling incoming telemetry only if child is still bound to this deviceID
    private func handleIncomingData(_ payload: String?, for childID: String, deviceID: String) {
        guard let payload = payload, let data = payload.data(using: .utf8) else { return }

        do {
            if let json = try JSONSerialization.jsonObject(with: data, options: []) as? [String: Any] {
                DispatchQueue.main.async {
                    guard let child = NafasStore.shared.children.first(where: { $0.id.uuidString == childID }),
                          child.isConnected,
                          child.deviceID?.uppercased() == deviceID.uppercased() else {
                        print("[MQTT] 🛑 Ignored telemetry for unbound child \(childID)")
                        return
                    }

                    let bpm = json["bpm"] as? Int ?? 0
                    let spo2 = json["spo2"] as? Int ?? 0
                    let iaq = json["iaq"] as? Double ?? 0.0

                    let bpStatus: VitalSnapshot.VitalStatus = bpm < 70 ? .low : (bpm > 110 ? .high : .normal)
                    let spo2Status: VitalSnapshot.VitalStatus = spo2 < 92 ? .low : .normal
                    let iaqStatus: VitalSnapshot.IAQStatus = iaq > 101 ? .poor : (iaq <= 100 ? .moderate : .good)

                    let existingVitals = NafasStore.shared.latestVitals[childID]

                    let newSnapshot = VitalSnapshot(
                        bp: "\(bpm)",
                        spO2: spo2,
                        iaq: Int(iaq),
                        peakFlow: existingVitals?.peakFlow ?? 0,
                        bpStatus: bpStatus,
                        spO2Status: spo2Status,
                        iaqStatus: iaqStatus,
                        peakZone: existingVitals?.peakZone ?? .green,
                        lastSync: self.getCurrentTime(),
                        deviceID: deviceID
                    )

                    NafasStore.shared.latestVitals[childID] = newSnapshot
                }
            }
        } catch {
            print("[MQTT] JSON Parsing error: \(error)")
        }
    }

    private func getCurrentTime() -> String {
        let df = DateFormatter()
        df.dateFormat = "hh:mm a"
        return df.string(from: Date())
    }
}
