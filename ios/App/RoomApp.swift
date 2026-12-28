import SwiftUI

@main
struct RoomApp: App {
    @UIApplicationDelegateAdaptor(AppDelegate.self) private var delegate
    @StateObject private var store = ModelStore.shared
    @StateObject private var chat = ChatModel.shared
    @StateObject private var parts = PartsStore.shared
    @StateObject private var call = CallModel.shared
    @StateObject private var lock = Lock.shared

    var body: some Scene {
        WindowGroup {
            RootView()
                .environmentObject(store)
                .environmentObject(chat)
                .environmentObject(parts)
                .environmentObject(call)
                .environmentObject(lock)
                .environment(\.layoutDirection, .rightToLeft)
                .environment(\.locale, Locale(identifier: "ar"))
        }
    }
}

final class AppDelegate: NSObject, UIApplicationDelegate {
    func application(_ application: UIApplication, didFinishLaunchingWithOptions options: [UIApplication.LaunchOptionsKey: Any]? = nil) -> Bool {
        Notices.shared.start()
        Demo.fill()
        if CommandLine.arguments.contains("-selftest") { Task { await SelfTest.run() } }
        return true
    }

    func application(_ application: UIApplication, handleEventsForBackgroundURLSession identifier: String,
                     completionHandler: @escaping () -> Void) {
        if identifier == "com.silentstorm.room.parts" { PartsStore.shared.backgroundDone = completionHandler } else { ModelStore.shared.backgroundDone = completionHandler }
    }
}
