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
        return try Self.read(Self.ask(handle, try ready(command, arguments)))
    }
    /// The same, away from the screen: for the page, where all the old talk is searched.
    func quietly(_ command: String, _ arguments: JSON = [:]) async throws -> JSON {
        guard let handle else { throw MindError(errorDescription: "ما قدرت أفتح الذاكرة") }
        let text = try ready(command, arguments), at = Int(bitPattern: handle)
        let answer = await Task.detached(priority: .userInitiated) { OpaquePointer(bitPattern: at).flatMap { Self.ask($0, text) } }.value
        return try Self.read(answer)
    }
    private func ready(_ command: String, _ arguments: JSON) throws -> String {
        var request = arguments
        request["do"] = command
        request["now"] = Int(Date().timeIntervalSince1970)
        request["utc_offset"] = TimeZone.current.secondsFromGMT()
        let hijri = Self.hijri.dateComponents([.month, .day], from: Date())
        request["hijri_month"] = hijri.month
        request["hijri_day"] = hijri.day
        return String(decoding: try JSONSerialization.data(withJSONObject: request), as: UTF8.self)
    }
    /// The mind itself lets one caller in at a time.
    private nonisolated static func ask(_ handle: OpaquePointer, _ request: String) -> Data? {
        guard let raw = room_mind_call(handle, request) else { return nil }
        defer { room_mind_free(raw) }
        return Data(String(cString: raw).utf8)
    }
    private static func read(_ data: Data?) throws -> JSON {
        guard let data else { throw MindError(errorDescription: "ما في جواب من الذاكرة") }
        let answer = try JSONSerialization.jsonObject(with: data) as? JSON ?? [:]
        guard answer["ok"] as? Bool == true else {
            throw MindError(errorDescription: "خطأ بالذاكرة: \(answer["error"] as? String ?? "")")
        }
        return answer
    }
}
