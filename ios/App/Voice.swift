import Foundation

/// Her voice. The models are small and come with the app; the first sentence loads them.
final class Voice: @unchecked Sendable {
    static let shared = Voice()
    private let queue = DispatchQueue(label: "room.voice", qos: .userInitiated)
    private var handle: OpaquePointer?

    /// Late in the evening people speak lower.
    static var night: Bool { let h = Calendar.current.component(.hour, from: Date()); return h >= 22 || h < 6 }

    func say(_ text: String, speed: Float = 1, low: Bool = Voice.night) async throws -> [Float] {
        let sound = try await plain(text, speed: low ? speed * 0.94 : speed)
        return low ? Self.lower(sound) : sound
    }

    /// A little quieter, and with less of the bright edge.
    static func lower(_ sound: [Float]) -> [Float] {
        var held: Float = 0
        return sound.map { x in held += 0.62 * (x - held); return (0.45 * x + 0.55 * held) * 0.78 }
    }

    private func plain(_ text: String, speed: Float) async throws -> [Float] {
        try await withCheckedThrowingContinuation { (done: CheckedContinuation<[Float], Error>) in
            queue.async {
                do { done.resume(returning: try self.speak(text, speed)) } catch { done.resume(throwing: error) }
            }
        }
    }

    /// Longer things are said sentence by sentence with a breath between, so the voice stays clear to the end.
    func tell(_ text: String) async throws -> [Float] {
        var rest = text, sound: [Float] = []
        while !rest.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty {
            let cut = ChatModel.sentenceEnd(rest) ?? rest.endIndex
            let one = String(rest[..<cut]).trimmingCharacters(in: .whitespacesAndNewlines)
            rest = String(rest[cut...])
            guard one.contains(where: \.isLetter) else { continue }
            if !sound.isEmpty { sound += [Float](repeating: 0, count: 4_800) }
            sound += try await say(one)
        }
        return sound
    }

    /// Gives its memory back; the next sentence loads it again.
    func rest() { queue.async { if let h = self.handle { room_voice_close(h); self.handle = nil } } }

    private func speak(_ text: String, _ speed: Float) throws -> [Float] {
        var why = [CChar](repeating: 0, count: 256)
        if handle == nil {
            let base = Bundle.main.bundleURL
            handle = room_voice_open(base.appending(path: "voice/models").path, base.appending(path: "voice/scripts").path,
                                      base.appending(path: "python").path, &why, Int32(why.count))
            guard handle != nil else { throw MindError(errorDescription: "صوتها ما اشتغل: \(String(cString: why))") }
        }
        var count: Int32 = 0
        guard let raw = room_voice_speak(handle, text, speed, &count, &why, Int32(why.count)) else {
            throw MindError(errorDescription: "ما قدرت تحكي هالجملة: \(String(cString: why))")
        }
        defer { room_voice_free(raw) }
        return Array(UnsafeBufferPointer(start: raw, count: Int(count)))
    }
}
