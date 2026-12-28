import Foundation

struct ReplyStats {
    var status: room_status
    var raw: room_stats
}

private final class PieceBox {
    let send: (String) -> Void
    init(_ send: @escaping (String) -> Void) { self.send = send }
}

/// Runs the C engine on its own queue. Only `cancel` may be called while a reply is running.
final class Engine: @unchecked Sendable {
    private let queue = DispatchQueue(label: "room.engine", qos: .userInitiated)
    private let lock = NSLock()
    private var handle: OpaquePointer?

    /// Without the graphics chip it is slower, but iOS allows it in the background.
    func open(path: String, graphics: Bool = true) async throws -> String {
        try await withCheckedThrowingContinuation { (done: CheckedContinuation<String, Error>) in
            queue.async {
                self.closeNow()
                var options = room_default_options()
                if !graphics { options.n_gpu_layers = 0; options.n_ctx = 4096 }
                options.seed = UInt32.random(in: 1...UInt32.max - 1)
                var error = [CChar](repeating: 0, count: 128)
                guard let opened = room_open(path, "", options, &error, Int32(error.count)) else {
                    done.resume(throwing: EngineError(code: String(cString: error)))
                    return
                }
                self.lock.lock(); self.handle = opened; self.lock.unlock()
                var name = [CChar](repeating: 0, count: 128)
                _ = room_describe(opened, &name, Int32(name.count))
                done.resume(returning: String(cString: name))
            }
        }
    }

    /// Brings the engine in line with the mind, then answers.
    func reply(to text: String, plain: String, system: String, samples: [(user: String, reply: String)], turns: [(user: String, reply: String)], heat: Float = 0.8,
               onPiece: @escaping (String) -> Void) async -> ReplyStats {
        await withCheckedContinuation { (done: CheckedContinuation<ReplyStats, Never>) in
            queue.async {
                var stats = room_stats()
                guard let handle = self.handle else {
                    done.resume(returning: ReplyStats(status: ROOM_ERROR, raw: stats))
                    return
                }
                Self.withPairs(samples) { room_set_samples(handle, $0, $1, $2) }
                room_set_system(handle, system)
                Self.withPairs(turns) { room_set_history(handle, $0, $1, $2) }

                room_set_heat(handle, heat)
                let box = Unmanaged.passRetained(PieceBox(onPiece))
                let status = room_reply_as(handle, text, plain, Self.forward, box.toOpaque(), &stats)
                box.release()
                done.resume(returning: ReplyStats(status: status, raw: stats))
            }
        }
    }

    /// Several answers side by side. The conversation stays as it was; what she sends comes back with the next history.
    func drafts(to text: String, system: String, samples: [(user: String, reply: String)], turns: [(user: String, reply: String)], heats: [Float]) async -> (stats: ReplyStats, texts: [String]) {
        await withCheckedContinuation { (done: CheckedContinuation<(stats: ReplyStats, texts: [String]), Never>) in
            queue.async {
                var stats = room_stats()
                guard let handle = self.handle else { done.resume(returning: (ReplyStats(status: ROOM_ERROR, raw: stats), [])); return }
                Self.withPairs(samples) { room_set_samples(handle, $0, $1, $2) }
                room_set_system(handle, system)
                Self.withPairs(turns) { room_set_history(handle, $0, $1, $2) }
                let pages = Pages(heats.count), box = Unmanaged.passRetained(pages)
                let status = room_drafts(handle, text, heats, Int32(heats.count), Self.sort, box.toOpaque(), &stats)
                box.release()
                done.resume(returning: (ReplyStats(status: status, raw: stats), pages.texts))
            }
        }
    }

    private final class Pages { var texts: [String]; init(_ n: Int) { texts = Array(repeating: "", count: n) } }
    private static let sort: room_draft_cb = { which, piece, user in
        guard let piece, let user else { return }
        Unmanaged<Pages>.fromOpaque(user).takeUnretainedValue().texts[Int(which)] += String(cString: piece)
    }

    /// Reads the conversation in advance, so the first answer of a call starts at once.
    func warm(system: String, samples: [(user: String, reply: String)], turns: [(user: String, reply: String)]) async {
        await withCheckedContinuation { (done: CheckedContinuation<Void, Never>) in
            queue.async {
                if let handle = self.handle {
                    Self.withPairs(samples) { room_set_samples(handle, $0, $1, $2) }
                    room_set_system(handle, system)
                    Self.withPairs(turns) { room_set_history(handle, $0, $1, $2) }
                    _ = room_warm(handle)
                }
                done.resume()
            }
        }
    }

    /// Enough said: the answer ends here and the conversation stays in place.
    func enough() {
        lock.lock(); defer { lock.unlock() }
        if let handle { room_enough(handle) }
    }

    private static func withPairs(_ pairs: [(user: String, reply: String)], _ use: ([UnsafePointer<CChar>?], [UnsafePointer<CChar>?], Int32) -> Void) {
        let users = pairs.map { strdup($0.user) }, replies = pairs.map { strdup($0.reply) }
        defer { (users + replies).forEach { free($0) } }
        use(users.map { UnsafePointer($0) }, replies.map { UnsafePointer($0) }, Int32(pairs.count))
    }

    /// A separate task that never becomes part of the conversation.
    func ask(system: String, prompt: String, grammar: String?, temperature: Float, limit: Int32,
             onPiece: (@Sendable () -> Void)? = nil) async -> (status: room_status, text: String) {
        await withCheckedContinuation { (done: CheckedContinuation<(status: room_status, text: String), Never>) in
            queue.async {
                guard let handle = self.handle else { done.resume(returning: (ROOM_ERROR, "")); return }
                var text = ""
                let box = Unmanaged.passRetained(PieceBox { text += $0; onPiece?() })
                let status = room_ask(handle, system, prompt, grammar, temperature, limit, Self.forward, box.toOpaque())
                box.release()
                done.resume(returning: (status, text))
            }
        }
    }

    /// One look at a picture. The eyes are read from their file for this look only.
    func look(eyes: String, picture: (pixels: [UInt8], width: Int, height: Int), prompt: String, grammar: String?, limit: Int32) async -> (status: room_status, text: String) {
        await withCheckedContinuation { (done: CheckedContinuation<(status: room_status, text: String), Never>) in
            queue.async {
                guard let handle = self.handle else { done.resume(returning: (ROOM_ERROR, "")); return }
                var text = ""
                let box = Unmanaged.passRetained(PieceBox { text += $0 })
                let status = room_look(handle, eyes, picture.pixels, Int32(picture.width), Int32(picture.height), prompt, grammar, limit, Self.forward, box.toOpaque())
                box.release()
                done.resume(returning: (status, text))
            }
        }
    }

    private static let forward: room_piece_cb = { piece, user in
        guard let piece, let user else { return }
        Unmanaged<PieceBox>.fromOpaque(user).takeUnretainedValue().send(String(cString: piece))
    }

    func cancel() {
        lock.lock(); defer { lock.unlock() }
        if let handle { room_cancel(handle) }
    }

    func close() async {
        cancel()
        await withCheckedContinuation { (done: CheckedContinuation<Void, Never>) in
            queue.async { self.closeNow(); done.resume() }
        }
    }

    private func closeNow() {
        lock.lock(); let old = handle; handle = nil; lock.unlock()
        if let old { room_close(old) }
    }
}

struct EngineError: LocalizedError {
    let code: String
    var errorDescription: String? {
        switch code {
        case "unsupported_model": return "هذا النموذج غير مدعوم في التجربة. استعمل Gemma 4 أو Qwen."
        case "context_failed": return "ما في ذاكرة كافية. سكّر التطبيقات الثانية وجرّب مرة ثانية."
        default: return "ما قدرت أفتح ملف النموذج. ممكن يكون ناقص، أو الذاكرة ما بتكفي."
        }
    }
}
