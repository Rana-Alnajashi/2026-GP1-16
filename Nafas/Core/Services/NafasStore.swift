import Foundation
import Combine
import FirebaseAuth
import FirebaseFirestore

final class NafasStore: ObservableObject {
    static let shared = NafasStore()

    // MARK: - Published Properties
    @Published var children: [ChildModel] = []
    @Published var latestVitals: [String: VitalSnapshot] = [:]
    @Published var historyEntries: [String: [HistoryEntry]] = [:]
    @Published var peakFlowLogs: [String: [PeakFlowEntry]] = [:]

    private let db = Firestore.firestore(database: "nafas")
    private var historyListeners: [String: ListenerRegistration] = [:]
    private var peakFlowListeners: [String: ListenerRegistration] = [:]

    // MARK: - Private Init
    private init() {
        if Auth.auth().currentUser != nil {
            loadDataFromFirestore()
        }
    }

    // MARK: - Load Data from Firestore
    func loadDataFromFirestore() {
        guard let uid = Auth.auth().currentUser?.uid else { return }

        db.collection("parents").document(uid).collection("children").addSnapshotListener { [weak self] snapshot, _ in
            guard let documents = snapshot?.documents else { return }

            self?.children = documents.compactMap { doc -> ChildModel? in
                return try? doc.data(as: ChildModel.self)
            }

            for child in self?.children ?? [] {
                self?.listenToHistory(childID: child.id.uuidString)
                self?.listenToPeakFlows(childID: child.id.uuidString)
            }
        }
    }

    // MARK: - Peak Flow Listener
    func listenToPeakFlows(childID: String) {
        guard let uid = Auth.auth().currentUser?.uid else { return }
        peakFlowListeners[childID]?.remove()

        peakFlowListeners[childID] = db.collection("parents").document(uid)
            .collection("children").document(childID)
            .collection("peakFlows")
            .order(by: "timestamp", descending: true)
            .addSnapshotListener { [weak self] snapshot, error in
                if let error = error {
                    print("[PeakFlow] listener error: \(error.localizedDescription)")
                    return
                }

                guard let docs = snapshot?.documents else { return }

                let entries: [PeakFlowEntry] = docs.compactMap { doc in
                    try? doc.data(as: PeakFlowEntry.self)
                }

                DispatchQueue.main.async {
                    self?.peakFlowLogs[childID] = entries

                    if let latest = entries.first, var vitals = self?.latestVitals[childID] {
                        vitals.peakFlow = latest.value
                        vitals.peakZone = latest.value >= 240 ? .green : latest.value >= 160 ? .yellow : .red
                        self?.latestVitals[childID] = vitals
                    }
                }
            }
    }

    // MARK: - History Listener
    func listenToHistory(childID: String) {
        guard let uid = Auth.auth().currentUser?.uid else { return }
        historyListeners[childID]?.remove()

        let dateFmt = DateFormatter()
        dateFmt.setLocalizedDateFormatFromTemplate("EEE, d MMM yyyy")
        let timeFmt = DateFormatter()
        timeFmt.dateFormat = "hh:mm a"

        historyListeners[childID] = db.collection("parents").document(uid)
            .collection("children").document(childID)
            .collection("history")
            .order(by: "timestamp", descending: true)
            .limit(to: 200)
            .addSnapshotListener { [weak self] snapshot, error in
                if let error = error {
                    print("[History] listener error: \(error)")
                    return
                }
                guard let docs = snapshot?.documents else { return }

                func num(_ v: Any?) -> Double? { (v as? NSNumber)?.doubleValue }

                let entries: [HistoryEntry] = docs.compactMap { doc -> HistoryEntry? in
                    let d = doc.data()
                    guard let ts = (d["timestamp"] as? Timestamp)?.dateValue(),
                          (d["status"] as? String) == "attack" else { return nil }

                    return HistoryEntry(
                        date: dateFmt.string(from: ts),
                        time: timeFmt.string(from: ts),
                        bp: num(d["bpm"]).map { String(Int($0)) },
                        spO2: num(d["spo2"]).map { Int($0) },
                        iaq: num(d["iaq"]).map { Int($0) },
                        peakFlow: num(d["pefr"]).map { Int($0) }
                    )
                }
                DispatchQueue.main.async { self?.historyEntries[childID] = entries }
            }
    }

    // MARK: - Device Ownership Transfer (Claim & Unbind)

    func claimDevice(deviceMAC: String, for childID: String) async throws -> String {
        guard let uid = Auth.auth().currentUser?.uid else {
            throw NSError(domain: "NafasAuth", code: 401, userInfo: [NSLocalizedDescriptionKey: "not_authenticated"])
        }

        let cleanMAC = deviceMAC.uppercased().trimmingCharacters(in: .whitespacesAndNewlines)
        let deviceRef = db.collection("devices").document(cleanMAC)
        let newSessionToken = UUID().uuidString

        _ = try await db.runTransaction { transaction, errorPointer in
            let snapshot: DocumentSnapshot
            do {
                snapshot = try transaction.getDocument(deviceRef)
            } catch let fetchError as NSError {
                errorPointer?.pointee = fetchError
                return nil
            }

            if snapshot.exists, let data = snapshot.data() {
                let status = data["status"] as? String ?? "unbound"
                let currentOwner = data["ownerUid"] as? String ?? ""
                if status == "bound" && !currentOwner.isEmpty && currentOwner != uid {
                    let err = NSError(
                        domain: "NafasOwnership",
                        code: 403,
                        userInfo: [
                            NSLocalizedDescriptionKey: "This wristband is still bound to another account. Please unbind it first."
                        ]
                    )
                    errorPointer?.pointee = err
                    return nil
                }
            }

            transaction.setData([
                "deviceMAC": cleanMAC,
                "ownerUid": uid,
                "childId": childID,
                "activeSessionToken": newSessionToken,
                "status": "bound",
                "updatedAt": FieldValue.serverTimestamp()
            ], forDocument: deviceRef)

            return newSessionToken
        }

        return newSessionToken
    }

    func unbindDevice(for child: ChildModel) async {
            guard Auth.auth().currentUser?.uid != nil,
                  let rawDeviceID = child.deviceID, !rawDeviceID.isEmpty else { return }

            let cleanMAC = rawDeviceID.uppercased().trimmingCharacters(in: .whitespacesAndNewlines)
            let deviceRef = db.collection("devices").document(cleanMAC)

            // 1. Read active token to authenticate the remote NVS wipe command
            let doc = try? await deviceRef.getDocument()
            let currentToken = doc?.data()?["activeSessionToken"] as? String ?? ""

            // 2. Immediately revoke ownership in Firestore (stops all future data routing)
            try? await deviceRef.setData([
                "deviceMAC": cleanMAC,
                "ownerUid": "",
                "childId": "",
                "activeSessionToken": "",
                "status": "unbound",
                "updatedAt": FieldValue.serverTimestamp()
            ], merge: true)

            // 3. Send unbind command to wristband & wait for delivery BEFORE updating UI state
            await NafasMQTTManager.shared.sendUnbindAndDisconnect(deviceID: cleanMAC, sessionToken: currentToken)

            // 4. Detach wristband from child profile while keeping all historical records intact
            await MainActor.run {
                var updated = child
                updated.isConnected = false
                updated.deviceID = nil
                self.updateChild(updated)
                self.latestVitals.removeValue(forKey: child.id.uuidString)
            }
        }
    

    // MARK: - CRUD Operations
    func addChild(_ child: ChildModel) {
        guard let uid = Auth.auth().currentUser?.uid else { return }
        do {
            try db.collection("parents").document(uid).collection("children").document(child.id.uuidString).setData(from: child)
            if !children.contains(where: { $0.id == child.id }) {
                children.append(child)
            }
        } catch {
            print("Error saving child to Firestore: \(error)")
        }
    }

    func updateChild(_ child: ChildModel) {
        guard let uid = Auth.auth().currentUser?.uid else { return }
        do {
            try db.collection("parents").document(uid).collection("children").document(child.id.uuidString).setData(from: child)
            if let index = children.firstIndex(where: { $0.id == child.id }) {
                children[index] = child
            }
        } catch {
            print("Error updating child: \(error)")
        }
    }

    func deleteChild(_ childId: String) {
        guard let uid = Auth.auth().currentUser?.uid else { return }

        if let existingChild = children.first(where: { $0.id.uuidString == childId }),
           existingChild.isConnected,
           existingChild.deviceID != nil {
            Task {
                await self.unbindDevice(for: existingChild)
            }
        }

        db.collection("parents").document(uid).collection("children").document(childId).delete()

        historyListeners[childId]?.remove()
        historyListeners.removeValue(forKey: childId)

        peakFlowListeners[childId]?.remove()
        peakFlowListeners.removeValue(forKey: childId)

        children.removeAll { $0.id.uuidString == childId }
        latestVitals.removeValue(forKey: childId)
        historyEntries.removeValue(forKey: childId)
        peakFlowLogs.removeValue(forKey: childId)
    }

    func addPeakFlow(childID: String, entry: PeakFlowEntry) {
        guard let uid = Auth.auth().currentUser?.uid else { return }

        do {
            try db.collection("parents").document(uid)
                  .collection("children").document(childID)
                  .collection("peakFlows")
                  .addDocument(from: entry)
        } catch {
            print("Error saving Peak Flow to Firestore: \(error)")
        }
    }

    func addHistoryEntry(childID: String, entry: HistoryEntry) {
        if historyEntries[childID] == nil {
            historyEntries[childID] = []
        }
        historyEntries[childID]!.insert(entry, at: 0)
    }

    // MARK: - Helpers
    func vitals(for childID: String) -> VitalSnapshot? {
        latestVitals[childID]
    }
    func history(for childID: String) -> [HistoryEntry] {
        historyEntries[childID] ?? []
    }
    func peakFlows(for childID: String) -> [PeakFlowEntry] {
        peakFlowLogs[childID] ?? []
    }
}
