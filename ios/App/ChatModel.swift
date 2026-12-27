import Foundation
import SwiftUI

struct Message: Identifiable, Equatable {
    let id: Int
    let mine: Bool
    let text: String
    let at: Int
    let replyTo: Int?
    let media: String?
    let file: String?
    let edited: Bool
    let title, link, extraLink, source, before, about: String?
    let seconds: Double?
    var time: Date { Date(timeIntervalSince1970: Double(at)) }

    init?(_ j: JSON) {
        guard let id = j["id"] as? Int, let text = j["text"] as? String, let at = j["at"] as? Int else { return nil }
        self.id = id
        self.text = text
        self.at = at
        mine = (j["mine"] as? Int ?? 0) == 1
        replyTo = j["reply_to"] as? Int
        media = j["media"] as? String
        file = j["file"] as? String
        edited = (j["edited"] as? Int ?? 0) == 1
        let x = (j["extra"] as? String).flatMap { try? JSONSerialization.jsonObject(with: Data($0.utf8)) as? JSON } ?? [:]
        title = x["title"] as? String
        link = x["link"] as? String
        extraLink = x["extra_link"] as? String
        source = x["source"] as? String
        before = x["before"] as? String
        about = x["about"] as? String
        seconds = (x["seconds"] as? NSNumber)?.doubleValue
    }

    /// One line for quotes and search results.
    var short: String {
        switch media {
        case "photo": return "📷 " + (text.isEmpty ? "صورة" : text)
        case "voice": return "🎤 " + text
        case "link": return title ?? text
        case "call": return "📞 مكالمة"
        default: return text
        }
    }
}

struct Measure: Identifiable {
    let id = UUID()
    let question: String
    let answer: String
    let firstToken: Double
    let speed: Double
    let tokens: Int
    let memory: UInt64
    let heat: String
}

/// Runs the chat. The mind decides what she knows and when she writes; the engine only finds the words.
/// Every message is stored with the time it arrives, so a reply that is still on its way survives closing the app.
@MainActor
final class ChatModel: ObservableObject {
    static let shared = ChatModel()
    enum Phase: Equatable { case closed, opening, ready, failed(String) }

    @Published private(set) var phase: Phase = .closed
    @Published private(set) var messages: [Message] = []
    @Published private(set) var memories: [Memory] = []
    @Published private(set) var typing = false
    @Published private(set) var measures: [Measure] = []
    @Published private(set) var testing = false
    @Published private(set) var modelName = ""
    @Published private(set) var loadSeconds = 0.0
    @Published var showHelp = false
    @Published var problem: String?
    @Published private(set) var absence = "natural"
    @Published private(set) var initiative = "some"
    @Published private(set) var internet = true
    @Published private(set) var voiceNotes = true
    @Published private(set) var photos = true
    @Published private(set) var calls = true
    @Published private(set) var drawing: String?      // what the picture is waiting for, shown under her name
    @Published private(set) var updateTitle: String?
    @Published var replying: Message?
    @Published var editing: Message?

    private let engine = Engine()
    private let mind = Mind.shared
    private var answering: Task<Void, Never>?
    private var settling: Task<Void, Never>?
    private var clock: Task<Void, Never>?
    private var writing = false
    private var painting: Task<Void, Never>?
    private var brainFile: URL?
    private(set) var inCall = false
    private var active = true
    private var batteryAtStart: Int?
    private var lastDrawing = UserDefaults.standard.double(forKey: "photo.seconds") { didSet { UserDefaults.standard.set(lastDrawing, forKey: "photo.seconds") } }

    var waitingMemories: Int { memories.filter(\.waiting).count }

    init() {
        refresh()
        loadMemories()
        if let s = try? mind.call("settings") { readSettings(s) }
        if let info = try? mind.call("tune_info") { updateTitle = Self.title(info) }
        if !mind.works { problem = "ما قدرت أفتح ذاكرة \(Persona.name). سكّر التطبيق وافتحه مرة ثانية." }
    }

    // MARK: model

    func open(_ file: URL) async {
        guard phase != .opening, phase != .ready else { return }
        brainFile = file
        phase = .opening
        let start = Date()
        do {
            modelName = try await engine.open(path: file.path)
            loadSeconds = Date().timeIntervalSince(start)
            phase = .ready
            tellAbilities()
            answerIfNeeded()
            resumePhoto()
        } catch {
            phase = .failed(error.localizedDescription)
        }
    }

    func close() async {
        stopWork()
        brainFile = nil
        await engine.close()
        phase = .closed
    }

    // MARK: life of the app

    func becameActive() {
        active = true
        Notices.shared.clearDelivered()
        refresh()
        if phase == .closed, painting == nil, let brainFile { Task { await open(brainFile) }; return }
        if answering == nil { answerIfNeeded() }
        resumePhoto()
    }

    /// iOS does not let apps use the graphics chip in the background, so unfinished work stops and is redone later.
    func wentAway() {
        active = false
        stopWork()
    }

    private func stopWork() {
        testing = false
        if painting != nil { UserDefaults.standard.set(max(0, UserDefaults.standard.integer(forKey: "photo.tries") - 1), forKey: "photo.tries") }
        painting?.cancel(); Painter.shared.cancel()
        answering?.cancel(); answering = nil
        settling?.cancel(); settling = nil
        clock?.cancel(); clock = nil
        engine.cancel()
        writing = false
        typing = false
    }

    // MARK: conversation

    func send(_ raw: String) {
        let text = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !text.isEmpty else { return }
        if let old = editing { editing = nil; change(old, to: text); return }
        do {
            var said: JSON = ["text": text]
            if let replying { said["reply_to"] = replying.id }
            replying = nil
            let heard = try mind.call("heard", said)
            let wish = heard["wants"] as? String
            if wish == "photo", photos, !PartsStore.shared.ready("photos") { problem = "عشان تبعتلك صور لازم تنزّل ملفات الصور مرة وحدة: الإعدادات، بعدين «الصور والمكالمات»." }
            // A picture she was taking on her own can wait; one he asked for is finished first.
            if painting != nil, UserDefaults.standard.string(forKey: "photo.asked") == "" { dropPhoto() }
            Notices.shared.cancel(ids(heard["dropped"]))
            if heard["danger"] as? Bool == true { showHelp = true }
            let plan = heard["plan"] as? JSON
            Notices.shared.askOnce()
            refresh()
            startAnswer(wait: number(plan?["wait"]) ?? 1)
        } catch { problem = error.localizedDescription }
    }

    private func change(_ message: Message, to text: String) {
        do {
            let r = try mind.call("edit_message", ["id": message.id, "text": text])
            if r["danger"] as? Bool == true { showHelp = true }
            refresh()
            if r["answer"] as? Bool == true { startAnswer(wait: 1) }
        } catch { problem = error.localizedDescription }
    }

    /// The mind has to know what this phone can do right now, so she never promises a picture that cannot come.
    private func tellAbilities() {
        guard photosPossible != (try? mind.call("settings")["can_photo"] as? String) else { return }
        _ = try? mind.call("settings", ["can_photo": photosPossible])
    }
    private var photosPossible: String { photos && PartsStore.shared.ready("photos") ? "on" : "off" }

    private func answerIfNeeded() {
        tellAbilities()
        guard phase == .ready, active, !inCall, let next = try? mind.call("prepare"), next["waiting"] as? Bool == true else { return }
        startAnswer(wait: 0.5)
    }

    private func startAnswer(wait: Double) {
        answering?.cancel()
        settling?.cancel(); settling = nil
        engine.cancel()
        answering = Task { [weak self] in
            await self?.answer(wait: wait)
            guard !Task.isCancelled, let self else { return }
            self.answering = nil
            self.resumePhoto()
        }
    }

    private func answer(wait: Double) async {
        // A short pause lets several quick messages be answered together.
        guard await pause(wait < 0.5 ? 0.8 : 1.4), phase == .ready else { return }
        // Long waits: the words are found now, while the app is open, and arrive later.
        let late = wait > 6
        if !late {
            guard await pause(wait) else { return }
            writing = true
            showTyping()
        }
        defer { writing = false; if !Task.isCancelled { refresh() } }
        do {
            let next = try mind.call("prepare")
            guard next["waiting"] as? Bool == true, let text = next["text"] as? String, let system = next["system"] as? String else { return }
            let wish = next["wants"] as? String ?? "", plain = next["plain"] as? String ?? ""
            if wish == "search", internet, try await share(asked: plain, at: Int(Date().timeIntervalSince1970) + (late ? Int(wait) : 0), kind: "chat") {
                writing = false; refresh(); settleLater(); return
            }
            guard !Task.isCancelled else { return }
            let turns = (next["turns"] as? [JSON] ?? []).map { (user: $0["user"] as? String ?? "", reply: $0["reply"] as? String ?? "") }
            UIApplication.shared.isIdleTimerDisabled = true
            defer { UIApplication.shared.isIdleTimerDisabled = false }

            var parts: [String] = []
            var shape: JSON = [:]
            for _ in 0..<2 where parts.isEmpty {
                let start = Date()
                let buffer = ReplyBuffer()
                let result = await engine.reply(to: text, system: system, samples: Self.samples(next), turns: turns) { buffer.append($0) }
                guard !Task.isCancelled, result.status != ROOM_CANCELLED else { return }
                if result.status == ROOM_TOO_LONG { problem = "رسالتك أطول من اللازم، قسّمها."; return }
                if result.status == ROOM_ERROR { problem = "صار خطأ بالعقل. جرّب تبعت مرة ثانية."; return }
                shape = try mind.call("shape", ["text": buffer.text])
                parts = shape["parts"] as? [String] ?? []
                if !late, let first = parts.first { // nobody types a sentence in half a second
                    guard await pause(typingTime(first) - Date().timeIntervalSince(start)) else { return }
                }
            }
            guard !parts.isEmpty else { problem = "ما طلع رد. ابعت مرة ثانية."; return }

            var at = Int(Date().timeIntervalSince1970) + (late ? Int(wait) : 0)
            var stored: [JSON] = []
            if shape["voice"] as? Bool == true, let note = await voiceNote(parts, at: at) {
                parts = [note["text"] as? String ?? ""]
                stored = [note]
            } else {
            for (i, part) in parts.enumerated() {
                if i > 0 { at += max(1, Int(typingTime(part).rounded())) }
                stored.append(["text": part, "at": at])
            }
            }
            guard !Task.isCancelled else { return }
            if let quote = shape["reply_to"] as? Int, !stored.isEmpty { stored[0]["reply_to"] = quote }
            let saved = ids(try mind.call("said", ["parts": stored])["ids"])
            for (i, id) in saved.enumerated() {
                let voice = stored[i]["media"] as? String == "voice"
                Notices.shared.plan(id: id, text: voice ? "🎤 رسالة صوتية" : parts[i], at: stored[i]["at"] as? Int ?? at)
            }
            writing = false
            refresh()
            if wish == "photo", photosPossible == "on" { rememberPhoto(plain) } else { settleLater() }
        } catch { problem = error.localizedDescription }
    }

    /// The whole reply as one recording. Nil when her voice fails, then the text is sent instead.
    private func voiceNote(_ parts: [String], at: Int) async -> JSON? {
        let text = parts.joined(separator: "\n")
        do {
            let sound = try await Voice.shared.say(parts.joined(separator: ". "))
            let file = try Media.save(sound: sound)
            return ["text": text, "at": at, "media": "voice", "file": file, "extra": ["seconds": Double(sound.count) / 24_000]]
        } catch { return nil }
    }

    // MARK: pictures

    /// Asked or on her own (empty text). The wish is remembered, so leaving the app only postpones it.
    private func rememberPhoto(_ asked: String) {
        UserDefaults.standard.removeObject(forKey: "photo.ready")
        UserDefaults.standard.set(asked, forKey: "photo.asked")
        UserDefaults.standard.set(0, forKey: "photo.tries")
    }

    private func dropPhoto() {
        UserDefaults.standard.removeObject(forKey: "photo.asked")
        UserDefaults.standard.removeObject(forKey: "photo.ready")
        painting?.cancel(); Painter.shared.cancel()
    }

    private func resumePhoto() {
        guard painting == nil, active, !inCall, phase == .ready, answering == nil, let asked = UserDefaults.standard.string(forKey: "photo.asked") else { return }
        let tries = UserDefaults.standard.integer(forKey: "photo.tries")
        // Drawing needs almost all the memory. If the phone closed the app twice over it, it is not tried a third time.
        guard tries < 2 else {
            dropPhoto()
            if !asked.isEmpty { problem = "الصورة وقفت مرتين وما كمّلت. سكّر التطبيقات الثانية، وضل فاتح \(Persona.name) وهي بتتصور، واطلبها كمان مرة." }
            return
        }
        UserDefaults.standard.set(tries + 1, forKey: "photo.tries")
        settling?.cancel(); settling = nil
        painting = Task { [weak self] in
            await self?.paint(asked)
            guard let self else { return }
            self.painting = nil
            self.drawing = nil
            guard self.active, let file = self.brainFile else { return }
            if self.phase == .closed { await self.open(file) }
            self.answerIfNeeded()
            if self.answering == nil { self.settleLater() }
        }
    }

    private func paint(_ asked: String) async {
        drawing = "عم تجهّز حالها للصورة…"
        do {
            // What to photograph is decided once, while the brain is still open.
            var plan = UserDefaults.standard.data(forKey: "photo.ready").flatMap { try? JSONSerialization.jsonObject(with: $0) as? JSON }
            if plan == nil {
                let task = try mind.call("photo", ["text": asked])
                if task["none"] as? Bool == true { dropPhoto(); return }
                plan = task["ready"] as? JSON
                if plan == nil, let system = task["system"] as? String, let prompt = task["prompt"] as? String {
                    let r = await engine.ask(system: system, prompt: prompt, grammar: task["grammar"] as? String, temperature: 0.9, limit: 200)
                    guard !Task.isCancelled, r.status == ROOM_OK || r.status == ROOM_TRUNCATED else { return }
                    plan = try mind.call("photo_ready", ["output": r.text, "text": asked])["ready"] as? JSON
                }
                if let plan { UserDefaults.standard.set(try JSONSerialization.data(withJSONObject: plan), forKey: "photo.ready") }
            }
            guard let plan, let prompt = plan["prompt"] as? String else { dropPhoto(); return }
            let hand = plan["kind"] as? String == "hand", word = plan["word"] as? String ?? ""
            await engine.close()
            phase = .closed
            var picture: UIImage?
            for _ in 0..<(hand ? 3 : 1) {
                guard !Task.isCancelled else { return }
                UIApplication.shared.isIdleTimerDisabled = true
                defer { UIApplication.shared.isIdleTimerDisabled = false }
                let start = Date()
                let image = try await Painter.shared.draw(prompt: prompt, hand: hand, seed: Int.random(in: 1...9_999_999)) { @Sendable [weak self] stage, done, total in
                    guard stage == "sampling", total > 0 else { return }
                    Task { @MainActor [weak self] in if self?.drawing != nil { self?.drawing = "عم تتصوّر… \(min(99, done * 100 / total))%" } }
                }
                lastDrawing = Date().timeIntervalSince(start)
                if hand {
                    guard let palm = Palm.find(image) else { continue }
                    picture = word.isEmpty ? image : Palm.write(word, on: image, at: palm)
                } else { picture = image }
                break
            }
            guard !Task.isCancelled else { return }
            dropPhotoPlan()
            let now = Int(Date().timeIntervalSince1970)
            guard let picture else {
                if !asked.isEmpty { problem = "الصورة ما زبطت: الأصابع طلعت غلط ثلاث مرات. اطلبها كمان مرة." }
                refresh(); return
            }
            let file = try Media.save(picture: picture)
            try mind.call("said", ["parts": [["text": plan["caption"] as? String ?? "", "at": now, "media": "photo", "file": file, "extra": ["about": plan["about"] ?? ""]] as JSON]])
            refresh()
        } catch is CancellationError {
        } catch { dropPhotoPlan(); problem = error.localizedDescription }
    }

    private func dropPhotoPlan() {
        UserDefaults.standard.removeObject(forKey: "photo.asked")
        UserDefaults.standard.removeObject(forKey: "photo.ready")
    }

    /// Once in a while, when the chat rests and the phone is cool, she takes a picture on her own.
    private func maybePhoto() -> Bool {
        guard photosPossible == "on", initiative != "off", UserDefaults.standard.string(forKey: "photo.asked") == nil,
              ProcessInfo.processInfo.thermalState == .nominal, !ProcessInfo.processInfo.isLowPowerModeEnabled, (Device.battery ?? 100) > 40 else { return false }
        let last = UserDefaults.standard.double(forKey: "photo.own"), now = Date().timeIntervalSince1970
        guard now - last > 20 * 3600, messages.count > 10, Double.random(in: 0...1) < 0.3 else { return false }
        UserDefaults.standard.set(now, forKey: "photo.own")
        rememberPhoto("")
        return true
    }

    // MARK: things from the internet

    /// Finds one thing and lets her write a line about it. False when nothing was found.
    private func share(asked: String, at: Int, kind: String) async throws -> Bool {
        let task = try mind.call("share", ["text": asked])
        guard task["none"] as? Bool == false, let what = task["kind"] as? String, let query = task["query"] as? String,
              let found = try? await Finder.find(kind: what, query: query, seed: task["seed"] as? Int ?? 0) else { return false }
        let interest = task["interest"] as? String ?? ""
        let shared = try mind.call("shared", ["found": found.json, "interest": interest, "asked": !asked.isEmpty])
        guard !Task.isCancelled, let system = shared["system"] as? String, let prompt = shared["prompt"] as? String else { return false }
        let r = await engine.ask(system: system, prompt: prompt, grammar: nil, temperature: 0.8, limit: 80)
        guard !Task.isCancelled, r.status == ROOM_OK || r.status == ROOM_TRUNCATED else { return false }
        let parts = try mind.call("shape", ["text": r.text])["parts"] as? [String] ?? []
        var extra: JSON = ["title": found.title, "link": found.link, "source": found.source, "interest": interest]
        extra["extra_link"] = found.extraLink
        var message: JSON = ["text": parts.prefix(2).joined(separator: "\n"), "at": at, "media": "link", "extra": extra]
        if let url = found.image, let data = await Finder.load(url), UIImage(data: data) != nil {
            let name = Media.newName("link", "jpg")
            try data.write(to: Media.url(name))
            message["file"] = name
        }
        guard !Task.isCancelled else { return false }
        for id in ids(try mind.call("said", ["parts": [message], "kind": kind])["ids"]) {
            Notices.shared.plan(id: id, text: parts.first ?? found.title, at: at)
        }
        return true
    }

    // MARK: calls

    func callStarts() async -> Bool {
        guard phase == .ready, painting == nil else { return false }
        inCall = true
        answering?.cancel(); answering = nil
        settling?.cancel(); settling = nil
        engine.cancel()
        return true
    }

    func callEnds(seconds: Int) {
        guard inCall else { return }
        inCall = false
        engine.cancel()
        if seconds > 0 { _ = try? mind.call("said", ["parts": [["text": "", "at": Int(Date().timeIntervalSince1970), "media": "call", "extra": ["seconds": seconds]] as JSON]]) }
        refresh()
        settleLater()
    }

    /// Her first words when a call opens.
    func callGreeting() async -> String? {
        guard let system = try? mind.call("prepare")["system"] as? String else { return nil }
        let r = await engine.ask(system: system, prompt: "فتحت المكالمة الصوتية بينكم هسا. احكي أول جملة، قصيرة ودافية، زي ما بترد البنت عالتلفون. بدون إيموجي.", grammar: nil, temperature: 0.9, limit: 40)
        guard r.status == ROOM_OK || r.status == ROOM_TRUNCATED else { return nil }
        return try? keepCallWords(r.text)
    }

    func callAnswer(to words: String) async -> String? {
        do {
            let heard = try mind.call("heard", ["text": words, "call": true])
            Notices.shared.cancel(ids(heard["dropped"]))
            if heard["danger"] as? Bool == true { showHelp = true }
            let next = try mind.call("prepare")
            guard let text = next["text"] as? String, let system = next["system"] as? String else { return nil }
            let turns = (next["turns"] as? [JSON] ?? []).map { (user: $0["user"] as? String ?? "", reply: $0["reply"] as? String ?? "") }
            let buffer = ReplyBuffer()
            let r = await engine.reply(to: text + "\n\n(إنتو هسا بمكالمة صوتية. ردّي بجملة أو جملتين محكيات، بدون إيموجي.)", system: system, samples: Self.samples(next), turns: turns) { buffer.append($0) }
            guard r.status == ROOM_OK || r.status == ROOM_TRUNCATED else { return nil }
            return try keepCallWords(buffer.text)
        } catch { return nil }
    }

    private func keepCallWords(_ raw: String) throws -> String? {
        let parts = try mind.call("shape", ["text": raw])["parts"] as? [String] ?? []
        guard !parts.isEmpty else { return nil }
        let text = parts.joined(separator: "\n")
        try mind.call("said", ["parts": [["text": text, "at": Int(Date().timeIntervalSince1970), "media": "callsaid"] as JSON]])
        return text
    }

    private func typingTime(_ text: String) -> Double { min(4, 0.8 + Double(text.count) * 0.045) }

    /// Shows what has arrived, and wakes up again when the next message is due.
    func refresh() {
        clock?.cancel()
        let arrived = ((try? mind.call("due"))?["arrived"] as? [JSON]) ?? []
        let now = Int(Date().timeIntervalSince1970)
        if active, arrived.contains(where: { $0["media"] as? String == "call" && now - ($0["at"] as? Int ?? 0) < 90 }) { CallModel.shared.ring() }
        let all = list("messages").compactMap(Message.init)
        messages = all.filter { $0.media != "callsaid" }
        let coming = list("upcoming").compactMap(Message.init)
        showTyping(coming.first)
        guard active, let next = coming.first else { return }
        let left = Double(next.at) - Date().timeIntervalSince1970
        let lead = typingTime(next.text)
        clock = Task { [weak self] in
            if left > lead {
                guard await pause(left - lead) else { return }
                self?.showTyping(next)
            }
            guard await pause(max(0.05, Double(next.at) - Date().timeIntervalSince1970)) else { return }
            self?.refresh()
        }
    }

    private func showTyping(_ next: Message? = nil) {
        let soon = next.map { $0.media != "call" && Double($0.at) - Date().timeIntervalSince1970 <= typingTime($0.text) + 0.1 } ?? false
        typing = writing || soon
    }

    // MARK: quiet work after the chat rests

    private func settleLater() {
        settling?.cancel()
        settling = Task { [weak self] in
            guard await pause(10) else { return }
            await self?.settle()
        }
    }

    /// Learns from what he wrote and prepares her next first message.
    private func settle() async {
        guard phase == .ready, active, !testing, !inCall, painting == nil, answering == nil else { return }
        do {
            let task = try mind.call("learn")
            if task["none"] as? Bool == false, let system = task["system"] as? String, let prompt = task["prompt"] as? String {
                let result = await engine.ask(system: system, prompt: prompt, grammar: task["grammar"] as? String, temperature: 0.1, limit: 220)
                guard !Task.isCancelled, result.status == ROOM_OK || result.status == ROOM_TRUNCATED else { return }
                try mind.call("learned", ["upto": task["upto"] ?? 0, "said": task["said"] ?? "", "output": result.text])
                loadMemories()
            }
            try await planFirstMessages()
            guard !Task.isCancelled, maybePhoto() else { return }
            settling = nil
            resumePhoto()
        } catch { problem = error.localizedDescription }
    }

    private func planFirstMessages() async throws {
        let plan = try mind.call("reach_out")
        Notices.shared.cancel(ids(plan["dropped"]))
        for task in plan["tasks"] as? [JSON] ?? [] {
            guard let at = task["at"] as? Int else { continue }
            let kind = task["kind"] as? String ?? ""
            if kind == "share" { _ = try await share(asked: "", at: at, kind: "later"); if Task.isCancelled { return }; continue }
            if kind == "call" {
                guard PartsStore.shared.ready("calls") else { continue }
                for id in ids(try mind.call("said", ["parts": [["text": "", "at": at, "media": "call", "extra": ["seconds": 0]] as JSON], "kind": "later"])["ids"]) {
                    Notices.shared.plan(id: id, text: "📞 بتتصل فيك… اضغط لترد", at: at, call: true)
                }
                continue
            }
            guard let system = task["system"] as? String, let prompt = task["prompt"] as? String else { continue }
            // A message she has nearly written before is not sent again.
            var text = ""
            for _ in 0..<3 {
                let result = await engine.ask(system: system, prompt: prompt, grammar: nil, temperature: 0.9, limit: 70)
                guard !Task.isCancelled, result.status == ROOM_OK else { return }
                if try mind.call("fresh", ["text": result.text])["fresh"] as? Bool == true { text = result.text; break }
            }
            guard !text.isEmpty else { continue }
            let parts = (try mind.call("shape", ["text": text])["parts"] as? [String] ?? []).prefix(2)
            guard !parts.isEmpty else { continue }
            let stored: [JSON] = parts.enumerated().map { i, part in
                var one: JSON = ["text": part, "at": at + i * 4]
                if i == 0, let memory = task["memory"] as? Int { one["note"] = "ask:\(memory)" }
                return one
            }
            let saved = ids(try mind.call("said", ["parts": stored, "kind": "later"])["ids"])
            for (i, id) in saved.enumerated() { Notices.shared.plan(id: id, text: parts[parts.startIndex + i], at: at + i * 4) }
        }
    }

    // MARK: memories and settings

    func search(_ text: String) -> [Message] {
        ((try? mind.call("find", ["text": text]))?["messages"] as? [JSON] ?? []).compactMap(Message.init)
    }
    func gallery() -> [Message] { list("gallery").compactMap(Message.init) }
    /// Loads enough older messages to show this one.
    func callWords(before m: Message) -> [Message] {
        let rows = (((try? mind.call("messages", ["before": m.id, "limit": 400]))?["messages"]) as? [JSON] ?? []).compactMap(Message.init)
        return Array(rows.reversed().prefix { $0.media == "callsaid" }.reversed())
    }
    func quoted(_ id: Int?) -> Message? {
        guard let id else { return nil }
        if let m = messages.first(where: { $0.id == id }) { return m }
        return (((try? mind.call("messages", ["before": id + 1, "limit": 1]))?["messages"]) as? [JSON])?.first.flatMap(Message.init)
    }

    func loadMemories() { memories = list("memories").compactMap(Memory.init) }

    @discardableResult
    func change(_ command: String, _ arguments: JSON) -> Bool {
        defer { loadMemories() }
        do {
            let answer = try mind.call(command, arguments)
            if answer["result"] as? String == "forbidden" {
                problem = "ما بحفظ كلمات سر ولا أرقام بطاقات أو هويات."
                return false
            }
            return true
        } catch { problem = error.localizedDescription; return false }
    }

    func set(_ key: String, _ value: String) {
        guard let s = try? mind.call("settings", [key: value]) else { return }
        readSettings(s)
        tellAbilities()
        if key == "initiative" {
            let old = list("upcoming").filter { $0["kind"] as? String == "later" }.compactMap { $0["id"] as? Int }
            Notices.shared.cancel(old)
            if value == "off" { _ = try? mind.call("reach_out") } else { settleLater() }
        }
    }

    private func readSettings(_ s: JSON) {
        absence = s["absence"] as? String ?? "natural"
        initiative = s["initiative"] as? String ?? "some"
        internet = s["internet"] as? String != "off"
        voiceNotes = s["voice"] as? String != "off"
        photos = s["photos"] as? String != "off"
        calls = s["calls"] as? String != "off"
    }

    func clearChat() {
        stopWork()
        dropPhoto()
        change("clear_chat", [:])
        Media.tidy()
        Notices.shared.cancelAll()
        refresh()
    }

    func wipe() {
        stopWork()
        dropPhoto()
        change("wipe", [:])
        Media.tidy()
        Notices.shared.cancelAll()
        measures = []
        if let s = try? mind.call("settings") { readSettings(s) }
        refresh()
    }

    func exportBackup(password: String) throws -> Data {
        let backup = try mind.call("export")["backup"] ?? [:]
        return try Backup.seal(JSONSerialization.data(withJSONObject: backup), password: password)
    }

    func importBackup(_ file: Data, password: String) throws {
        let backup = try JSONSerialization.jsonObject(with: Backup.open(file, password: password))
        stopWork()
        try mind.call("import", ["backup": backup])
        Notices.shared.cancelAll()
        loadMemories()
        if let s = try? mind.call("settings") { readSettings(s) }
        if let info = try? mind.call("tune_info") { updateTitle = Self.title(info) }
        refresh()
    }

    // MARK: updates by file

    private static func samples(_ next: JSON) -> [(user: String, reply: String)] {
        (next["samples"] as? [[String]] ?? []).filter { $0.count == 2 }.map { (user: $0[0], reply: $0[1]) }
    }

    /// A small file with a new character, examples, tastes or look. Memories and messages are not touched.
    func update(from data: Data) throws -> String {
        guard data.count < 300_000, let update = try? JSONSerialization.jsonObject(with: data) as? JSON else {
            throw MindError(errorDescription: "هذا مش ملف تحديث لـ\(Persona.name).")
        }
        do {
            let info = try mind.call("tune", ["update": update])
            updateTitle = Self.title(info)
            return updateTitle ?? ""
        } catch { throw MindError(errorDescription: error.localizedDescription.contains("needs a newer app") ? "هالتحديث بده نسخة أحدث من التطبيق." : "ما قدرت أستعمل ملف التحديث، وما تغيّر إشي.") }
    }

    func resetUpdate() { if let info = try? mind.call("tune_reset") { updateTitle = Self.title(info) } }

    private static func title(_ info: JSON) -> String? {
        guard let version = info["version"] as? Int, version > 0 else { return nil }
        return "\(info["title"] as? String ?? "") (\(version))"
    }

    // MARK: speed test, outside the conversation

    static let questions = ["السلام عليكم", "اليوم تعبت كثير بالشغل", "احكيلي نكتة"]

    func runTest() async {
        guard phase == .ready, !testing, answering == nil, let system = try? mind.call("prepare")["system"] as? String else { return }
        settling?.cancel()
        testing = true
        measures = []
        batteryAtStart = Device.battery
        for question in Self.questions where testing {
            let start = Date()
            let timer = PieceTimer()
            let result = await engine.ask(system: system, prompt: question, grammar: nil, temperature: 0.7, limit: 120, onPiece: timer.tick)
            guard result.status == ROOM_OK || result.status == ROOM_TRUNCATED else { break }
            measures.append(Measure(question: question, answer: result.text, firstToken: timer.first(since: start), speed: timer.speed,
                                    tokens: timer.count, memory: Device.footprint, heat: Device.heat))
        }
        testing = false
        settleLater()
    }

    func stopTest() { testing = false; engine.cancel() }

    var report: String {
        var lines = [
            "تقرير \(Persona.name) 0.4.0",
            "الجهاز: \(Device.machine) — iOS \(UIDevice.current.systemVersion)",
            "النموذج: \(modelName)",
            "وقت فتح النموذج: \(Self.number(loadSeconds)) ث",
            "الذاكرة: مستعمل \(Device.gigabytes(Device.footprint))، متاح \(Device.gigabytes(Device.available))",
            "الحرارة: \(Device.heat)",
            "آخر صورة أخذت: \(lastDrawing > 0 ? Self.number(lastDrawing) + " ث" : "ما رسمت لسا")"
        ]
        if let start = batteryAtStart, let now = Device.battery { lines.append("البطارية: من \(start)% إلى \(now)%") }
        for (i, m) in measures.enumerated() {
            lines.append("\n\(i + 1)) \(m.question)\n\(m.answer)")
            lines.append("[أول كلمة \(Self.number(m.firstToken)) ث، السرعة \(Self.number(m.speed)) رمز/ث، \(m.tokens) رمز، \(Device.gigabytes(m.memory))، الحرارة \(m.heat)]")
        }
        return lines.joined(separator: "\n")
    }

    static func number(_ value: Double) -> String {
        String(format: "%.1f", locale: Locale(identifier: "en_US_POSIX"), value)
    }

    // MARK: small helpers

    private func list(_ command: String) -> [JSON] {
        let answer = try? mind.call(command)
        return (answer?[command == "memories" ? "memories" : "messages"] as? [JSON]) ?? []
    }
    private func ids(_ value: Any?) -> [Int] {
        if let plain = value as? [Int] { return plain }
        return (value as? [JSON] ?? []).compactMap { $0["id"] as? Int }
    }
    private func number(_ value: Any?) -> Double? { (value as? NSNumber)?.doubleValue }
}

/// False when the task was cancelled meanwhile.
private func pause(_ seconds: Double) async -> Bool {
    if seconds > 0 { try? await Task.sleep(for: .seconds(seconds)) }
    return !Task.isCancelled
}

/// Collects the pieces that arrive on the engine's queue.
private final class ReplyBuffer: @unchecked Sendable {
    private let lock = NSLock()
    private var value = ""
    func append(_ piece: String) { lock.lock(); value += piece; lock.unlock() }
    var text: String { lock.lock(); defer { lock.unlock() }; return value }
}

private final class PieceTimer: @unchecked Sendable {
    private let lock = NSLock()
    private var times: [Date] = []
    func tick() { lock.lock(); times.append(Date()); lock.unlock() }
    var count: Int { lock.lock(); defer { lock.unlock() }; return times.count }
    func first(since start: Date) -> Double { lock.lock(); defer { lock.unlock() }; return times.first?.timeIntervalSince(start) ?? 0 }
    var speed: Double {
        lock.lock(); defer { lock.unlock() }
        guard let a = times.first, let b = times.last, times.count > 1, b > a else { return 0 }
        return Double(times.count - 1) / b.timeIntervalSince(a)
    }
}
