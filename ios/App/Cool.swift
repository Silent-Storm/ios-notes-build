import Foundation
import UIKit

/// How much she may ask of the phone right now. Everything she thinks and draws happens on it, so a warm phone comes first.
@MainActor
enum Cool {
    /// 0 cool, 1 warm: nothing on the side; 2 hot: one draft, short thoughts; 3 very hot: only his answer.
    static var level: Int {
        #if DEBUG
        if let forced { return forced }
        #endif
        let p = ProcessInfo.processInfo
        var n: Int
        switch p.thermalState { case .nominal: n = 0; case .fair: n = 1; case .serious: n = 2; case .critical: n = 3; @unknown default: n = 1 }
        // Charging warms the phone by itself, and a low battery has better uses.
        UIDevice.current.isBatteryMonitoringEnabled = true
        let charging = UIDevice.current.batteryState == .charging
        if n > 0, charging { n += 1 }
        if p.isLowPowerModeEnabled || (!charging && (Device.battery ?? 100) < 15) { n = max(n, 2) }
        return min(n, 3)
    }
    static var forced: Int?

    /// Side work: learning beyond the last message, reading up on things, statuses, first messages.
    static var side: Bool { level < 2 }
    /// Drawing ahead for the album: only a cool phone with charge to spare.
    static var draws: Bool { level == 0 && (Device.battery ?? 100) >= 40 }
    static func drafts(_ wanted: Int) -> Int { level >= 2 ? 1 : level == 1 ? min(wanted, 2) : wanted }

    /// Waits until the phone has cooled, a minute at a time. False when the work was cancelled.
    static func untilCool(_ most: Int) async -> Bool {
        while level > most { guard await pause(60) else { return false } }
        return !Task.isCancelled
    }
}
