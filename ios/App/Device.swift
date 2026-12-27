import Foundation
import UIKit

enum Device {
    /// Memory the system charges to this app, in bytes.
    static var footprint: UInt64 {
        var info = task_vm_info_data_t()
        var count = mach_msg_type_number_t(MemoryLayout<task_vm_info_data_t>.size / MemoryLayout<natural_t>.size)
        let result = withUnsafeMutablePointer(to: &info) {
            $0.withMemoryRebound(to: integer_t.self, capacity: Int(count)) {
                task_info(mach_task_self_, task_flavor_t(TASK_VM_INFO), $0, &count)
            }
        }
        return result == KERN_SUCCESS ? info.phys_footprint : 0
    }

    static var available: UInt64 { UInt64(os_proc_available_memory()) }

    static var heat: String {
        switch ProcessInfo.processInfo.thermalState {
        case .nominal: return "عادية"
        case .fair: return "دافية شوي"
        case .serious: return "سخن"
        case .critical: return "سخن كثير"
        @unknown default: return "غير معروفة"
        }
    }

    @MainActor static var battery: Int? {
        UIDevice.current.isBatteryMonitoringEnabled = true
        let level = UIDevice.current.batteryLevel
        return level < 0 ? nil : Int((level * 100).rounded())
    }

    static var machine: String {
        var system = utsname()
        uname(&system)
        return withUnsafeBytes(of: &system.machine) { raw in
            String(decoding: raw.prefix { $0 != 0 }, as: UTF8.self)
        }
    }

    static func gigabytes(_ bytes: UInt64) -> String {
        String(format: "%.2f GB", locale: Locale(identifier: "en_US_POSIX"), Double(bytes) / 1_000_000_000)
    }
}
