import Foundation

typealias JSON = [String: Any]

struct Memory: Identifiable, Equatable {
    let id: Int
    let kind: String
    let subject: String
    let text: String
    let waiting: Bool

    init?(_ j: JSON) {
        guard let id = j["id"] as? Int, let text = j["text"] as? String else { return nil }
        self.id = id
        self.text = text
        kind = j["kind"] as? String ?? ""
        subject = j["subject"] as? String ?? ""
        waiting = j["status"] as? String == "ask"
    }
}

struct MindError: LocalizedError {
    let errorDescription: String?
}

/// Swift side of room_mind: her memory lives in a protected folder on this device and is left out of iCloud backups.
@MainActor
final class Mind {
    static let shared = Mind()
    private static let hijri = Calendar(identifier: .islamicUmmAlQura)
    private var handle: OpaquePointer?

    private init() {
        var folder = URL.applicationSupportDirectory.appending(path: "Mind", directoryHint: .isDirectory)
        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true,
                                                 attributes: [.protectionKey: FileProtectionType.completeUnlessOpen])
        var values = URLResourceValues()
        values.isExcludedFromBackup = true
        try? folder.setResourceValues(values)
        handle = room_mind_open(folder.appending(path: "\(Persona.id).db").path)
        if let who = Persona.character { do { try call("base", ["id": Persona.id, "name": Persona.name, "character": who]) } catch { print(error) } }
    }

    var works: Bool { handle != nil }

    @discardableResult
    func call(_ command: String, _ arguments: JSON = [:]) throws -> JSON {
        guard let handle else { throw MindError(errorDescription: "ما قدرت أفتح الذاكرة") }
        var request = arguments
        request["do"] = command
        request["now"] = Int(Date().timeIntervalSince1970)
        request["utc_offset"] = TimeZone.current.secondsFromGMT()
        let hijri = Self.hijri.dateComponents([.month, .day], from: Date())
        request["hijri_month"] = hijri.month
        request["hijri_day"] = hijri.day
        let data = try JSONSerialization.data(withJSONObject: request)
        guard let raw = room_mind_call(handle, String(decoding: data, as: UTF8.self)) else {
            throw MindError(errorDescription: "ما في جواب من الذاكرة")
        }
        defer { room_mind_free(raw) }
        let answer = try JSONSerialization.jsonObject(with: Data(String(cString: raw).utf8)) as? JSON ?? [:]
        guard answer["ok"] as? Bool == true else {
            throw MindError(errorDescription: "خطأ بالذاكرة: \(answer["error"] as? String ?? "")")
        }
        return answer
    }
}
