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

    /// Goes on with the page. What was read of it before is not read again.
    func page(_ text: String, special: Bool, stops: [String], heat: Float, limit: Int32, again: Float = 0.5, pace: Int32 = 0, onPiece: (@Sendable (String) -> Void)? = nil) async -> (stats: ReplyStats, text: String) {
        await withCheckedContinuation { (done: CheckedContinuation<(stats: ReplyStats, text: String), Never>) in
            queue.async {
                var stats = room_stats(), out = ""
                guard let handle = self.handle else { done.resume(returning: (ReplyStats(status: ROOM_ERROR, raw: stats), "")); return }
                let box = Unmanaged.passRetained(PieceBox { out += $0; onPiece?($0) })
                room_pace(handle, pace); room_set_again(handle, again); let job = Freeze.begins(["رد", "قراءة قبل الرد", "تفكير لبعدين"][Int(min(pace, 2))])
                let status = room_page(handle, text, special, stops.joined(separator: "\u{1f}"), heat, limit, Self.forward, box.toOpaque(), &stats)
                box.release(); Freeze.ends(job, "قرأت \(stats.prompt_tokens) كتبت \(stats.reply_tokens) من \(stats.context_used)")
                done.resume(returning: (ReplyStats(status: status, raw: stats), out))
            }
        }
    }

    /// Reads the page in advance, so the answer starts at once.
    func warm(_ text: String, special: Bool) async { _ = await page(text, special: special, stops: [], heat: 0.7, limit: 0, pace: 1) }

    /// Enough said: the answer ends here and the conversation stays in place.
    func enough() {
        lock.lock(); defer { lock.unlock() }
        if let handle { room_enough(handle) }
    }

    /// A separate task that never becomes part of the conversation.
    func ask(system: String, prompt: String, grammar: String?, temperature: Float, limit: Int32,
             onPiece: (@Sendable () -> Void)? = nil) async -> (status: room_status, text: String) {
        await withCheckedContinuation { (done: CheckedContinuation<(status: room_status, text: String), Never>) in
            queue.async {
                guard let handle = self.handle else { done.resume(returning: (ROOM_ERROR, "")); return }
                var text = ""
                let box = Unmanaged.passRetained(PieceBox { text += $0; onPiece?() })
                room_pace(handle, 2); let job = Freeze.begins("حفظ")
                let status = room_ask(handle, system, prompt, grammar, temperature, limit, Self.forward, box.toOpaque())
                box.release(); Freeze.ends(job, "")
                done.resume(returning: (status, text))
            }
        }
    }

    /// One look at a picture. The eyes are read from their file for this look only.
    func look(eyes: String, picture: (pixels: [UInt8], width: Int, height: Int), page: String, stops: [String], limit: Int32, pace: Int32 = 0) async -> (status: room_status, text: String) {
        await withCheckedContinuation { (done: CheckedContinuation<(status: room_status, text: String), Never>) in
            queue.async {
                guard let handle = self.handle else { done.resume(returning: (ROOM_ERROR, "")); return }
                var text = ""
                let box = Unmanaged.passRetained(PieceBox { text += $0 })
                room_pace(handle, pace); let job = Freeze.begins("صورة")
                let status = room_look(handle, eyes, picture.pixels, Int32(picture.width), Int32(picture.height), page, stops.joined(separator: "\u{1f}"), limit, Self.forward, box.toOpaque())
                box.release(); Freeze.ends(job, "")
                done.resume(returning: (status, text))
            }
        }
    }

    private static let forward: room_piece_cb = { piece, user in
        guard let piece, let user else { return }
        Unmanaged<PieceBox>.fromOpaque(user).takeUnretainedValue().send(String(cString: piece))
    }

    /// He is at the screen: what she does on the side waits where it is.
    func touched() {
        lock.lock(); defer { lock.unlock() }
        if let handle { room_touched(handle) }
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
