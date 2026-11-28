import Foundation
import UserNotifications

final class NafasNotificationManager: NSObject, UNUserNotificationCenterDelegate {
    static let shared = NafasNotificationManager()
    
    // Prevents notification spam if MQTT publishes the same alert every few seconds
    private var lastAlertStatus: String?
    private var lastAlertTime: Date = .distantPast
    private let cooldownSeconds: TimeInterval = 60

    private override init() {
        super.init()
    }

    func configure() {
        let center = UNUserNotificationCenter.current()
        center.delegate = self
        center.requestAuthorization(options: [.alert, .sound, .badge]) { granted, error in
            if let error = error {
                print("❌ [Notifications] Permission error: \(error.localizedDescription)")
            }
        }
    }

    /// Call this inside NafasMQTTManager whenever `latestMLAlert` updates
    /// Call this inside NafasMQTTManager whenever `latestMLAlert` updates
        @MainActor
        func handleMLAlert(status: String, userId: String) {
            let normalized = status.trimmingCharacters(in: .whitespacesAndNewlines).lowercased()
            guard normalized == "attack" || normalized == "warning" else {
                lastAlertStatus = normalized
                return
            }

            // Skip duplicate pushes within the 60-second cooldown window
            let now = Date()
            if normalized == lastAlertStatus && now.timeIntervalSince(lastAlertTime) < cooldownSeconds {
                return
            }
            lastAlertStatus = normalized
            lastAlertTime = now

            let isArabic = UserDefaults.standard.string(forKey: "nafas_language") == "Arabic"
            let defaultName = isArabic ? "طفلك" : "Your child"
            let childName = NafasStore.shared.children
                .first(where: { $0.id.uuidString == userId })?.name ?? defaultName

            if normalized == "attack" {
                sendSystemNotification(
                    title: isArabic ? "🚨 تنبيه نوبة ربو" : "🚨 Asthma Attack Alert",
                    body: isArabic
                        ? "تظهر على \(childName) علامات ضيق تنفس حاد. يرجى فحص المؤشرات الحيوية فوراً."
                        : "\(childName) shows critical respiratory distress. Check vitals immediately.",
                    isCritical: true
                )
            } else {
                sendSystemNotification(
                    title: isArabic ? "⚠️ تنبيه مبكر للتنفس" : "⚠️ Early Respiratory Warning",
                    body: isArabic
                        ? "تظهر على \(childName) علامات تحذيرية مبكرة. يرجى تفقد البيئة المحيطة والتأكد من جاهزية البخاخ."
                        : "\(childName) is showing early warning signs. Review environment and inhaler readiness.",
                    isCritical: false
                )
            }
        }

    func sendSystemNotification(title: String, body: String, isCritical: Bool = false) {
        let content = UNMutableNotificationContent()
        content.title = title
        content.body = body
        content.sound = .default
        if #available(iOS 15.0, *) {
            content.interruptionLevel = isCritical ? .timeSensitive : .active
        }

        let request = UNNotificationRequest(
            identifier: UUID().uuidString,
            content: content,
            trigger: nil // Fires immediately
        )
        UNUserNotificationCenter.current().add(request)
    }

    // Allows banner + sound to appear even when Nafas is open in the foreground
    func userNotificationCenter(
        _ center: UNUserNotificationCenter,
        willPresent notification: UNNotification,
        withCompletionHandler completionHandler: @escaping (UNNotificationPresentationOptions) -> Void
    ) {
        completionHandler([.banner, .sound, .badge])
    }
}
