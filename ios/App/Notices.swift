import Foundation
import UserNotifications

/// Local notifications for messages that arrive while the app is closed. Nothing goes through a server.
final class Notices: NSObject, UNUserNotificationCenterDelegate {
    static let shared = Notices()
    private let center = UNUserNotificationCenter.current()

    /// What she wrote stays off the locked screen when he wants it that way.
    static var quiet: Bool { UserDefaults.standard.bool(forKey: "notice.quiet") }

    func start() {
        center.delegate = self; Ring.prepare()
        let answer = UNTextInputNotificationAction(identifier: "answer", title: "ردّ", options: [.authenticationRequired], textInputButtonTitle: "ابعت", textInputPlaceholder: "رسالة")
        center.setNotificationCategories([UNNotificationCategory(identifier: "talk", actions: [answer], intentIdentifiers: [], options: [])])
    }

    func askOnce() {
        center.getNotificationSettings { settings in
            guard settings.authorizationStatus == .notDetermined else { return }
            self.center.requestAuthorization(options: [.alert, .sound, .badge]) { _, _ in }
        }
    }

    func allowed() async -> Bool {
        let status = await center.notificationSettings().authorizationStatus
        return status == .authorized || status == .provisional
    }

    func plan(id: Int, text: String, at: Int, call: Bool = false) {
        let seconds = Double(at) - Date().timeIntervalSince1970
        guard seconds > 0.5 else { return }
        let content = UNMutableNotificationContent()
        content.title = Persona.name
        content.body = call ? text : Self.quiet ? "رسالة جديدة" : text
        content.sound = call ? UNNotificationSound(named: UNNotificationSoundName(Ring.file)) : .default
        if call { content.userInfo = ["call": id] } else { content.categoryIdentifier = "talk" }
        content.threadIdentifier = "room"
        let trigger = UNTimeIntervalNotificationTrigger(timeInterval: seconds, repeats: false)
        center.add(UNNotificationRequest(identifier: "m\(id)", content: content, trigger: trigger))
    }

    func cancel(_ ids: [Int]) {
        guard !ids.isEmpty else { return }
        center.removePendingNotificationRequests(withIdentifiers: ids.map { "m\($0)" })
    }

    func cancelAll() { center.removeAllPendingNotificationRequests(); clearDelivered() }
    /// Once a month, on the first evening: the month that ended waits for his eyes on the computer. Only when they are joined.
    @MainActor func monthly() {
        center.removePendingNotificationRequests(withIdentifiers: ["month"]); guard Home.shared.paired else { return }
        let c = UNMutableNotificationContent(); c.title = "ملخص الشهر"; c.body = "خلص شهر. افتح التطبيق وإنت بالبيت، وراجع الملخص على الكمبيوتر."; c.sound = .default
        center.add(UNNotificationRequest(identifier: "month", content: c, trigger: UNCalendarNotificationTrigger(dateMatching: DateComponents(day: 1, hour: 19), repeats: true)))
    }
    func clearDelivered() { center.removeAllDeliveredNotifications() }

    // While the chat is open the message simply appears there.
    func userNotificationCenter(_ center: UNUserNotificationCenter, willPresent notification: UNNotification,
                                withCompletionHandler done: @escaping (UNNotificationPresentationOptions) -> Void) {
        Task { @MainActor in ChatModel.shared.refresh() }
        done([])
    }

    // Her call arrives as a notification; touching it opens the call screen.
    func userNotificationCenter(_ center: UNUserNotificationCenter, didReceive response: UNNotificationResponse,
                                withCompletionHandler done: @escaping () -> Void) {
        if let written = (response as? UNTextInputNotificationResponse)?.userText {
            Task { @MainActor in ChatModel.shared.fromNotice(written); done() }
            return
        }
        if response.notification.request.content.userInfo["call"] != nil {
            Task { @MainActor in CallModel.shared.ring(logged: true) }
        }
        done()
    }
}
