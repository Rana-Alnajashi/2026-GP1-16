import SwiftUI
import Firebase
import FirebaseAuth
import GoogleSignIn
import UserNotifications

@main
struct NafasApp: App {
    @UIApplicationDelegateAdaptor(AppDelegate.self) var delegate
    @AppStorage("nafas_language") private var language = "English"
    
    var body: some Scene {
        WindowGroup {
            SplashView()
                .environment(\.layoutDirection, language == "Arabic" ? .rightToLeft : .leftToRight)
                .environment(\.locale, Locale(identifier: language == "Arabic" ? "ar" : "en"))
                .onOpenURL { url in
                    if Auth.auth().canHandle(url) { return }
                    GIDSignIn.sharedInstance.handle(url)
                }
        }
    }
}

class AppDelegate: NSObject, UIApplicationDelegate {
    
    func application(_ application: UIApplication, didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey : Any]? = nil) -> Bool {
        FirebaseApp.configure()
        if UserDefaults.standard.bool(forKey: "hasRunBefore") == false {
            try? Auth.auth().signOut()
            UserDefaults.standard.set(true, forKey: "hasRunBefore")
        }
        NafasNotificationManager.shared.configure()
        application.registerForRemoteNotifications()
        return true
    }
    
    func application(_ application: UIApplication,
                     didRegisterForRemoteNotificationsWithDeviceToken deviceToken: Data) {
        let tokenString = deviceToken.map { String(format: "%02.2hhx", $0) }.joined()
        print("✅ [APNs] Device Token received: \(tokenString)")
        #if DEBUG
        Auth.auth().setAPNSToken(deviceToken, type: .sandbox)
        #else
        Auth.auth().setAPNSToken(deviceToken, type: .prod)
        #endif
    }

    func application(_ application: UIApplication,
                     didFailToRegisterForRemoteNotificationsWithError error: Error) {
        print("❌ [APNs] Failed to register for remote notifications: \(error)")
    }

    func application(_ application: UIApplication,
                     didReceiveRemoteNotification userInfo: [AnyHashable: Any],
                     fetchCompletionHandler completionHandler: @escaping (UIBackgroundFetchResult) -> Void) {
        print("📩 [APNs] Silent push received: \(userInfo)")
        if Auth.auth().canHandleNotification(userInfo) {
            print("✅ [FirebaseAuth] Silent push verified!")
            completionHandler(.noData)
            return
        }
        completionHandler(.newData)
    }

    func application(_ app: UIApplication, open url: URL,
                     options: [UIApplication.OpenURLOptionsKey: Any] = [:]) -> Bool {
        if Auth.auth().canHandle(url) {
            return true
        }
        return GIDSignIn.sharedInstance.handle(url)
    }
}
