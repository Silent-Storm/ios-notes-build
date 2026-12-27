import Foundation

/// Her voice. The models are small and come with the app; the first sentence loads them.
final class Voice: @unchecked Sendable {
    static let shared = Voice()
    private let queue = DispatchQueue(label: "room.voice", qos: .userInitiated)
    private var handle: OpaquePointer?

    func say(_ text: String, speed: Float = 1) async throws -> [Float] {
        try await withCheckedThrowingContinuation { (done: CheckedContinuation<[Float], Error>) in
            queue.async {
                do { done.resume(returning: try self.speak(text, speed)) } catch { done.resume(throwing: error) }
            }
        }
    }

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
