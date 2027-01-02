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
    let edited, seen: Bool
    let reaction: String?
    let title, link, extraLink, source, before, about, preview: String?
    let more: [String]    // other pictures of the same find
    let seconds: Double?
    let status: String?   // the status this message answers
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
        seen = (j["seen"] as? Int ?? 0) == 1
        reaction = j["reaction"] as? String
        let x = (j["extra"] as? String).flatMap { try? JSONSerialization.jsonObject(with: Data($0.utf8)) as? JSON } ?? [:]
        title = x["title"] as? String
        link = x["link"] as? String
        extraLink = x["extra_link"] as? String
        source = x["source"] as? String
        before = x["before"] as? String
        about = x["about"] as? String
        preview = x["preview"] as? String
        more = x["more"] as? [String] ?? []
        seconds = (x["seconds"] as? NSNumber)?.doubleValue
        status = (x["status"] as? JSON).map { st in
            let words = st["text"] as? String ?? "", hers = st["mine"] as? Bool != true
            return (hers ? "حالتها: " : "حالتك: ") + (words.isEmpty ? "صورة" : words)
        }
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
    let thinking: Double   // seconds until she knows what she wants to say
    let writing: Double    // seconds for all her drafts together
    let speed: Double
    let tokens: Int
    let memory: UInt64
    let heat: String
}

/// Something the app has to say. It stands quietly in the chat, never in her name, with one way to put it right.
struct Hint: Equatable {
    enum Fix: Equatable { case none, part(String), again, phone, files, news(String) }
    let text: String
    var fix: Fix = .none
}

struct Status: Identifiable, Equatable {
    let id: Int
    let mine: Bool
    let kind, text: String
    let file, about, title, source, link, preview: String?
    let at: Int
    let seen: Bool
    var time: Date { Date(timeIntervalSince1970: Double(at)) }

    init?(_ j: JSON) {
        guard let id = j["id"] as? Int, let at = j["at"] as? Int else { return nil }
        self.id = id; self.at = at
        mine = (j["mine"] as? Int ?? 0) == 1
        kind = j["kind"] as? String ?? "text"
        text = j["text"] as? String ?? ""
        file = j["file"] as? String
        seen = (j["seen"] as? Int ?? 0) > 0
        let x = (j["extra"] as? String).flatMap { try? JSONSerialization.jsonObject(with: Data($0.utf8)) as? JSON } ?? [:]
        about = x["about"] as? String; title = x["title"] as? String; source = x["source"] as? String; link = x["link"] as? String; preview = x["preview"] as? String
    }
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
    @Published var hint: Hint?
    /// Plain trouble without a remedy; the ones that have one set `hint` themselves.
    var problem: String? { get { hint?.text } set { hint = newValue.map { Hint(text: $0) } } }
    @Published private(set) var presence = "متصلة"
    @Published private(set) var hers: [Status] = []
    @Published private(set) var his: [Status] = []
    @Published private(set) var statusesOn = true
    @Published private(set) var leaving: Message?      // deleted a moment ago, still to be brought back
    @Published private(set) var trialLeft = 0          // seconds until an update file settles
    @Published private(set) var absence = "natural"
    @Published private(set) var initiative = "some"
    @Published private(set) var internet = true
    @Published private(set) var voiceNotes = true
    @Published private(set) var photos = true
    @Published private(set) var calls = true
    @Published private(set) var updateTitle: String?
    @Published private(set) var hearing = false       // his recording is being turned into words
    @Published var replying: Message?
    @Published var editing: Message?

    private let engine = Engine()
    private let mind = Mind.shared
    private var answering: Task<Void, Never>?
    private var settling: Task<Void, Never>?
    private var resting = false
    private var clock: Task<Void, Never>?
    private var writing = false
    private var forgetting: Task<Void, Never>?
    private var warming: Task<Void, Never>?
    @Published private(set) var albumReady = 0
    private var brainFile: URL?
    /// Her own brain, trained from his books. Otherwise the older one talks, on the same page.
    var own: Bool { brainFile == ModelStore.shared.ownFile }
    @Published private(set) var busy: String?          // what she is really doing, shown under her name
    @Published private(set) var child = false          // a child said it has the phone
    private var childFrom = 0
    private(set) var inCall = false
    private var active = true
    private var batteryAtStart: Int?
    private var lastAnswer = 0.0

    var waitingMemories: Int { memories.filter(\.waiting).count }

    init() {
        refresh()
        loadMemories()
        if let s = try? mind.call("settings") { readSettings(s) }
        if let info = try? mind.call("tune_info") { readUpdate(info) }
        countAlbum()
        loadStatuses()
        let looking = UserDefaults.standard.integer(forKey: "eyes.open")
        if looking > 0 { // iOS closed the app over this picture: it is not opened a second time
            UserDefaults.standard.set(looking, forKey: "eyes.skip")
            UserDefaults.standard.set(0, forKey: "eyes.open")
            problem = "التطبيق سكّر وهي بتتطلع على صورتك، غالبًا لأن الذاكرة ما كفّت. سكّر التطبيقات الثانية وجرّب، وإذا تكررت احكيلي."
        }
        NotificationCenter.default.addObserver(forName: UIApplication.didReceiveMemoryWarningNotification, object: nil, queue: .main) { [weak self] _ in Task { @MainActor [weak self] in self?.lighten() } }
        if !mind.works { problem = "ما قدرت أفتح ذاكرة \(Persona.name). سكّر التطبيق وافتحه مرة ثانية." }
    }

    // MARK: model

    func open(_ file: URL) async {
        guard phase != .opening, phase != .ready else { return }
        brainFile = file
        phase = .opening
        let start = Date()
        lookWho()
        do {
            // Right after a picture the memory is not free yet, so it is tried again quietly before anything is said.
            var last: Error?
            modelName = ""
            for attempt in 0..<6 {
                if attempt > 0 { guard await pause(Double(attempt) * 1.5), active else { phase = .closed; return } }
                do { modelName = try await engine.open(path: file.path); last = nil; break } catch { last = error }
            }
            if let last { throw last }
            loadSeconds = Date().timeIntervalSince(start)
            phase = .ready
            tellAbilities()
            await sayHello()
            answerIfNeeded()
            tickStatuses(); Sky.shared.look(); expectSoon()
            if ModelStore.shared.waitingNumber != nil { Task { await self.tryNew() } }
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

    /// Another brain took its place on the phone: the talk goes on with it.
    func changed() async {
        stopWork(); await engine.close(); phase = .closed; brainFile = nil
        if active { await open(ModelStore.shared.talk) }
    }

    // MARK: life of the app

    /// The phone runs short of memory: everything on the side stops, and what can be loaded again is let go. The talk itself goes on.
    private(set) var lightened = 0
    func lighten() {
        lightened += 1
        URLCache.shared.removeAllCachedResponses();
                if settling != nil { settling?.cancel(); settling = nil; if answering == nil { engine.cancel() } }
        if !inCall { Task { await Ears.shared.close() }; if answering == nil { Voice.shared.rest() } }
    }

    /// The lock was opened with his face: it is him.
    func itsHim() { _ = try? mind.call("guard", ["clear": true]); if child { child = false; refresh() } }
    private func lookWho() {
        let g = try? mind.call("guard"), kid = g?["guard"] as? Int == 2
        childFrom = kid ? g?["from"] as? Int ?? 0 : 0
        if kid != child { child = kid; if kid { hint = nil } }
    }
    /// Danger: one small line, not again within half a day.
    private func worry(_ heard: JSON) {
        guard heard["danger"] as? Bool == true, Date().timeIntervalSince1970 - UserDefaults.standard.double(forKey: "help.at") > 43_200 else { return }
        UserDefaults.standard.set(Date().timeIntervalSince1970, forKey: "help.at"); showHelp = true
    }

    // MARK: her words

    private typealias Words = (parts: [String], feels: [String], tos: [Int?], marks: [JSON], plain: String, wants: String, status: room_status)

    /// The one road all her words take: the page as it stands, and what she writes on it. Nothing is added to his message and nothing in hers is changed.
    /// Empty only when it was one of the three limits, or nothing at all; then she writes again.
    private func write(_ kind: String, hint: String = "", at: Int? = nil, with brain: Engine? = nil) async -> Words? {
        var ask: JSON = ["raw": own, "kind": kind, "hint": hint]; ask["at"] = at
        guard let page = try? await mind.quietly("page", ask), !Task.isCancelled, page["waiting"] as? Bool == true, let text = page["text"] as? String else { return nil }
        var last: Words = ([], [], [], [], page["plain"] as? String ?? "", page["wants"] as? String ?? "", ROOM_OK)
        for turn in 0..<4 {
            let r = await (brain ?? engine).page(text, special: page["special"] as? Bool ?? false, stops: page["stops"] as? [String] ?? [], heat: Float(page["heat"] as? Double ?? 0.7) + Float(turn) * 0.1, limit: Int32(page["limit"] as? Int ?? 260), again: Float(page["again"] as? Double ?? 0.5))
            guard !Task.isCancelled, r.stats.status != ROOM_CANCELLED else { return nil }
            speed = r.stats.raw; last.status = r.stats.status
            guard r.stats.status == ROOM_OK || r.stats.status == ROOM_TRUNCATED, let done = try? mind.call("page_done", ["raw": own, "text": r.text]) else { return last }
            last.parts = done["parts"] as? [String] ?? []; last.feels = done["feels"] as? [String] ?? []; last.tos = (done["tos"] as? [Any] ?? []).map { $0 as? Int }; last.marks = done["marks"] as? [JSON] ?? []
            if done["again"] as? Bool != true { break }
        }
        return last
    }
    private var speed = room_stats()

    // MARK: a new brain

    /// It stands beside the old one until it has shown that it opens, answers, and sees with her eyes. Only then the old one is deleted; otherwise the new one is, and he is told.
    func tryNew() async {
        let store = ModelStore.shared
        guard store.waitingNumber != nil, active, !inCall, !trying else { return }
        trying = true; defer { trying = false }
        let tries = UserDefaults.standard.integer(forKey: "brain.tries"); UserDefaults.standard.set(tries + 1, forKey: "brain.tries")
        stopWork(); await engine.close(); phase = .opening; brainFile = nil; problem = nil
        UIApplication.shared.isIdleTimerDisabled = true; defer { UIApplication.shared.isIdleTimerDisabled = false }
        var why: String? = "ما فتح"
        for i in 0..<(tries >= 2 ? 0 : 3) { if i > 0 { try? await Task.sleep(for: .seconds(Double(i) * 2)) }; if (try? await engine.open(path: store.newFile.path)) != nil { why = nil; break } }
        if tries >= 2 { why = "التطبيق سكّر مرتين وهو بيفتحه، غالبًا الذاكرة ما كفّت"; await engine.close() } // iOS closed the app over it: not a third time
        if why == nil {
            why = "فتح، بس ما طلع منه حكي"
            for i in 0..<4 {
                let r = await engine.page("# الأربعاء المسا.\nهو: السلام عليكم\n\(Persona.name):", special: false, stops: ["\nهو:", "\n#", "\n\n"], heat: 0.6 + Float(i) * 0.1, limit: 60)
                if Self.talks(r.text) { why = nil; break }
            }
        }
        if why == nil, let eyes = PartsStore.files.first(where: { $0.key == "eyes" }), eyes.ready {
            let f = UIGraphicsImageRendererFormat(); f.scale = 1
            let test = UIGraphicsImageRenderer(size: CGSize(width: 448, height: 448), format: f).image { c in UIColor.white.setFill(); c.fill(CGRect(x: 0, y: 0, width: 448, height: 448)); UIColor.red.setFill(); c.cgContext.fillEllipse(in: CGRect(x: 90, y: 90, width: 268, height: 268)) }
            if await describe(test) == nil { why = "بيحكي، بس عينها ما اشتغلت معه" }
        }
        await engine.close(); phase = .closed
        if !active, why != nil { UserDefaults.standard.set(tries, forKey: "brain.tries"); return } // he left in the middle: that says nothing about the brain, it is tried again when he is back
        UserDefaults.standard.set(0, forKey: "brain.tries")
                if let why { store.refuse(why) } else { store.accept(); _ = try? mind.call("fresh_page", ["brain": true]) } // a new brain begins on a clean page; what was said stays on the screen and is still found when it fits
        if active { await open(store.talk) }
        Home.shared.look() // the computer hears which one she has now
    }
    private var trying = false
    /// Real words, not one thing over and over.
    nonisolated static func talks(_ t: String) -> Bool {
        let w = t.split(whereSeparator: { $0.isWhitespace }).map(String.init); guard t.unicodeScalars.filter({ (0x621...0x64A).contains($0.value) }).count >= 2 else { return false }
        return w.count < 6 || Set(w).count * 3 > w.count
    }

    func becameActive() {
        active = true
        Awake.shared.stop()
        Notices.shared.clearDelivered()
        refresh()
        if ModelStore.shared.waitingNumber != nil { Task { await tryNew() }; return }
        if phase == .closed, let brainFile { Task { await open(brainFile) }; return }
        if answering == nil { answerIfNeeded() }
        tickStatuses()
    }

    /// iOS does not let apps use the graphics chip in the background, so unfinished work stops and is redone later.
    func wentAway() {
        active = false
        commitDelete()
        stopWork()
        if let brainFile, phase == .ready || phase == .closed { Awake.shared.start(brainFile) }
    }

    /// Messages the mind has put down for later ring at their time.
    private func plan(_ list: Any?) {
        for one in list as? [JSON] ?? [] {
            if let id = one["id"] as? Int, let text = one["text"] as? String, let at = one["at"] as? Int { Notices.shared.plan(id: id, text: text, at: at) }
        }
    }

    /// He answered from the notification, without opening the app.
    func fromNotice(_ text: String) {
        let text = text.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !text.isEmpty else { return }
        if UIApplication.shared.applicationState == .active { send(text); return }
        guard let heard = try? mind.call("heard", ["text": text]) else { return }
        Notices.shared.cancel(ids(heard["dropped"])); plan(heard["planned"])
        worry(heard); lookWho()
        if Awake.shared.possible, Awake.shared.working { Awake.shared.soon() } // otherwise she answers when he is back
        refresh()
    }

    /// She rang and nobody picked up.
    func missedCall(logged: Bool) { plan((try? mind.call("missed", ["logged": logged]))?["planned"]); refresh() }

    /// Frees the graphics memory before staying awake in the background.
    func rest() async {
        await engine.close()
        if phase == .ready { phase = .closed }
        if active, let brainFile { await open(brainFile) } // he was back before she had lain down
    }

    /// While the app stays awake: an answer she still owes him, or what she expects next. Written without the graphics chip.
    /// True when something is waiting to arrive after this.
    func think(_ quiet: Engine, _ file: URL) async -> Bool {
        guard !active else { return true }
        let owed = (try? mind.call("page", ["raw": own]))?["waiting"] as? Bool == true
        if !owed, !list("upcoming").isEmpty { return true }
        guard (try? await quiet.open(path: file.path, graphics: false)) != nil else { return false }
        defer { Task { await quiet.close() } }
        if owed, let w = await write("reply", with: quiet), !active {
            _ = try? mind.call("seen"); let at = Int(Date().timeIntervalSince1970) + 2
            if let e = sign(w), w.parts.isEmpty { Notices.shared.plan(id: 900_000_000 + at % 1_000_000, text: "\(e) على رسالتك", at: at) }
            let stored: [JSON] = w.parts.enumerated().map { i, part in var one: JSON = ["text": part, "at": at + i * 5]; if i < w.tos.count, let to = w.tos[i] { one["reply_to"] = to }; return one }
            if !stored.isEmpty { for (i, id) in ids((try? mind.call("said", ["parts": stored, "kind": "chat"]))?["ids"]).enumerated() { Notices.shared.plan(id: id, text: w.parts[i], at: at + i * 5) } }
            if let p = w.marks.first(where: { $0["kind"] as? String == "photo" }) { sendPicture(p["what"] as? String ?? "", at: at + w.parts.count * 5 + 3) }
        }
        guard !active else { return true }
        await expect(with: quiet)
        return !list("upcoming").isEmpty
    }
    /// When the last thing she had waiting arrives.
    var lastWaiting: Date? { list("upcoming").compactMap { $0["at"] as? Int }.max().map { Date(timeIntervalSince1970: Double($0)) } }


    private func stopWork() {
        testing = false
        answering?.cancel(); answering = nil
        settling?.cancel(); settling = nil
                clock?.cancel(); clock = nil
        engine.cancel()
        warming?.cancel(); warming = nil
        writing = false
        typing = false
    }

    // MARK: conversation

    /// The very first words are hers.
    private func sayHello() async {
        guard messages.isEmpty, let task = try? mind.call("hello"), task["none"] as? Bool == false else { return }
        writing = true; showTyping(); defer { writing = false; showTyping() }
        guard let w = await write("first"), messages.isEmpty, !w.parts.isEmpty else { return }
        let now = Int(Date().timeIntervalSince1970)
        _ = try? mind.call("said", ["parts": w.parts.enumerated().map { ["text": $1, "at": now + $0 * 3] as JSON }, "kind": "first"])
        refresh()
    }

    /// He has begun to write: she drops what she was doing on the side and reads the conversation, so his message is all that is new.
    func touched() { engine.touched() }
    func heIsWriting() {
        TouchWatch.last = Date(); engine.touched()
        guard phase == .ready, active, answering == nil, warming == nil, !inCall, !testing else { return }
                if settling != nil { settling?.cancel(); settling = nil; engine.cancel() }
        warming = Task { [weak self] in
            guard let self else { return }
            guard let page = try? await self.mind.quietly("page", ["raw": self.own, "kind": "warm"]), let text = page["text"] as? String else { if !Task.isCancelled { self.warming = nil }; return }
            guard !Task.isCancelled else { return }
            await self.engine.warm(text, special: page["special"] as? Bool ?? false)
            guard !Task.isCancelled else { return }
            guard await pause(45) else { return } // once for one message is enough
            self.warming = nil
            self.expectSoon() // he changed his mind
        }
    }

    /// What he has not sent yet is still there tomorrow, in the same locked folder as the rest.
    var draft: String { get { (try? mind.call("draft"))?["text"] as? String ?? "" } set { _ = try? mind.call("draft", ["text": newValue]) } }

    /// His picture. She looks at it before she answers.
    func send(picture: UIImage, words: String) {
        do { send(words, with: ["media": "photo", "file": try Media.save(his: picture)]) } catch { problem = error.localizedDescription }
    }

    /// His voice. It becomes words on this phone first, so she can answer it.
    func send(voice file: String, seconds: Double) async {
        guard let ears = PartsStore.files.first(where: { $0.key == "ears" }), ears.ready else {
            try? FileManager.default.removeItem(at: Media.url(file))
            hint = Hint(text: "عشان تسمع تسجيلاتك بدها ملف السمع، مرة وحدة.", fix: .part("calls"))
            return
        }
        hearing = true
        defer { hearing = false }
        let sound = await Task.detached { Recorder.sound(file) }.value
        guard await Ears.shared.open(ears.url) else { hint = Hint(text: "ملف السمع خربان. احذفه ونزّله من جديد.", fix: .files); return }
        var words: [String] = [] // long recordings are heard in pieces of half a minute
        for start in stride(from: 0, to: sound.count, by: 16_000 * 28) {
            let w = await Ears.shared.hear(Array(sound[start..<min(sound.count, start + 16_000 * 28)]))
            if !w.isEmpty { words.append(w) }
        }
        if !inCall { await Ears.shared.close() }
        guard !words.isEmpty else { try? FileManager.default.removeItem(at: Media.url(file)); problem = "ما انسمع كلام بالتسجيل. جرّب مرة ثانية."; return }
        send(words.joined(separator: " "), with: ["media": "voice", "file": file, "extra": ["seconds": seconds]])
    }

    func send(_ raw: String, with more: JSON = [:]) {
        let text = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !text.isEmpty || more["media"] != nil else { return }
        if let old = editing, more.isEmpty { editing = nil; change(old, to: text); return }
        do {
            var said: JSON = more
            said["text"] = text
            if let replying { said["reply_to"] = replying.id }
            replying = nil
            hint = nil
            warming?.cancel(); warming = nil
            let heard = try mind.call("heard", said)
            plan(heard["planned"])
            Notices.shared.cancel(ids(heard["dropped"]))
            worry(heard)
            if let n = heard["news"] as? String, !n.isEmpty { hint = Hint(text: "عصبك مكتوب فيه غير هيك. أحدّثه: «\(n)»؟", fix: .news(n)) }
            let plan = heard["plan"] as? JSON
            Notices.shared.askOnce()
            lookWho()
            refresh()
            startAnswer(wait: number(plan?["wait"]) ?? 1)
        } catch { problem = error.localizedDescription }
    }

    /// ❤️ or 👎 on a message; the same again takes it back.
    func react(_ message: Message, _ value: String) {
        _ = try? mind.call("react", ["id": message.id, "value": message.reaction == value ? "" : value])
        UIImpactFeedbackGenerator(style: .light).impactOccurred()
        refresh()
    }

    /// Gone from the screen at once, gone for good a few seconds later.
    func delete(_ message: Message) {
        commitDelete()
        leaving = message
        if message.mine, !message.seen { answering?.cancel(); engine.cancel(); answering = nil; writing = false; typing = false } // she had not read it yet
        if replying?.id == message.id { replying = nil }
        withAnimation { refresh() }
        forgetting = Task { [weak self] in guard await pause(5) else { return }; self?.commitDelete() }
    }
    func undoDelete() { forgetting?.cancel(); forgetting = nil; leaving = nil; withAnimation { refresh() }; answerIfNeeded() }
    private func commitDelete() {
        forgetting?.cancel(); forgetting = nil
        guard let message = leaving else { return }
        leaving = nil
        guard let r = try? mind.call("delete_message", ["id": message.id]) else { return }
        Notices.shared.cancel([message.id] + ids(r["dropped"]))
        if let file = r["file"] as? String { try? FileManager.default.removeItem(at: Media.url(file)) }
        refresh()
        if active, answering == nil { answerIfNeeded() }
    }

    // MARK: the two profiles
    var profile: [String: String] { get { (try? mind.call("profile"))?["his"] as? [String: String] ?? [:] } set { _ = try? mind.call("profile", ["his": newValue]); objectWillChange.send() } }
    func know(name: String) {
        let kept = memories.first { $0.subject == "الاسم" }, text = "اسمه \(name)"
        guard kept?.text != text else { return }
        if let kept { change("edit_memory", ["id": kept.id, "text": text]) } else { change("add_memory", ["kind": "شخصي", "subject": "الاسم", "text": text]) }
    }
    var herProfile: [String: String] { (try? mind.call("profile"))?["hers"] as? [String: String] ?? [:] }
    /// The nerves, as the computer sent them. They outlive every clearing; a new one starts a fresh page.
    func take(nerve: JSON) { _ = try? mind.call("nerve", ["nerve": nerve]); UserDefaults.standard.set((nerve["news_sites"] as? [JSON]) ?? [], forKey: "sites"); HerNerve.keep(nerve); _ = try? mind.call("fresh_page"); objectWillChange.send() }
    var nerve: JSON { (try? mind.call("nerve"))?["nerve"] as? JSON ?? [:] }
    /// One line he agreed to add to his own nerve.
    func learn(_ line: String) {
        var n = nerve, his = n["his"] as? JSON ?? [:], lines = his["lines"] as? [String] ?? []
        let head = line.split(separator: " ").first.map(String.init) ?? ""; if ["ساكن", "عمره"].contains(head) { lines.removeAll { $0.hasPrefix(head) } }
        lines.append(line); his["lines"] = lines; n["his"] = his; take(nerve: n); Home.shared.mine(his)
    }
    /// What stood before her when she wrote this one, word for word.
    func sheet(of id: Int) -> String { (try? mind.call("page_of", ["id": id]))?["text"] as? String ?? "" }
    /// How his lines are understood: each thing by its name, and what stays in his own words.
    var myThings: [(name: String, value: String)] { let h = (try? mind.call("halves"))?["his"] as? JSON ?? [:]; return (h["facts"] as? [JSON] ?? []).map { ($0["name"] as? String ?? "", $0["value"] as? String ?? "") } + (h["rest"] as? [String] ?? []).map { ("بكلامك", $0) } }
    var aboutMe: String { get { ((nerve["his"] as? JSON)?["lines"] as? [String] ?? []).joined(separator: "\n") } set {
        var n = nerve, his = n["his"] as? JSON ?? [:]; his["lines"] = newValue.split(separator: "\n").map { $0.trimmingCharacters(in: .whitespaces) }.filter { !$0.isEmpty }; n["his"] = his; take(nerve: n); Home.shared.mine(his) } }
    func clearMemories() { stopWork(); change("clear_memories", [:]); refresh() }
    func clearAlbum() { for p in album() { try? FileManager.default.removeItem(at: Media.url(p.file)) }; change("clear_album", [:]); countAlbum(); Home.shared.again() }
    /// What came from the computer.
    func take(_ kind: String, _ value: Any) { _ = try? mind.call(kind == "words" ? "limits" : "profile", [kind == "words" ? "words" : "hers": value]); objectWillChange.send() }
    /// Pictures of his own from the computer: she knows them by what stands under them.
    func take(his picture: Data, id: String) { try? picture.write(to: Media.url("mine-\(id).jpg"), options: .atomic) }
    func take(hisList l: [JSON]) {
        let keep = Set(l.compactMap { $0["file"] as? String })
        for f in hisPictures() where !keep.contains(f.file) { try? FileManager.default.removeItem(at: Media.url(f.file)) }
        _ = try? mind.call("his_pics", ["list": l]); objectWillChange.send()
    }
    func hisPictures() -> [(file: String, about: String)] { ((try? mind.call("his_list"))?["list"] as? [JSON] ?? []).compactMap { r in (r["file"] as? String).map { ($0, r["about"] as? String ?? "") } } }
    // A month read over on his computer.
    struct Gone: Identifiable { let id: String; let count: Int; let until: Date }
    struct Recap: Identifiable { let id: Int; let month: String, text: String }
    func wholeMonths() -> [String] { ((try? mind.call("month_list"))?["months"] as? [JSON] ?? []).compactMap { $0["month"] as? String } }
    func talk(of month: String) -> Data? { (try? mind.call("month_talk", ["month": month])).flatMap { try? JSONSerialization.data(withJSONObject: $0) } }
    func take(month j: JSON) throws {
        let r = try mind.call("month_apply", ["month": j["month"] ?? "", "items": j["items"] ?? [], "drop": j["drop"] ?? []])
        if let n = r["refused"] as? Int, n > 0 { problem = "في سطر بالملخص فيه كلمة سر أو رقم بطاقة أو هوية، وما انحفظ." }
        refresh(); objectWillChange.send()
    }
    func goneMonths() -> [Gone] { ((try? mind.call("month_list"))?["bin"] as? [JSON] ?? []).compactMap { r in guard let m = r["month"] as? String, let n = r["n"] as? Int, let g = r["gone"] as? Int else { return nil }; return Gone(id: m, count: n, until: Date(timeIntervalSince1970: Double(g) + 30 * 86400)) } }
    func recaps() -> [Recap] { ((try? mind.call("month_list"))?["recap"] as? [JSON] ?? []).compactMap { r in guard let i = r["id"] as? Int, let m = r["month"] as? String, let t = r["text"] as? String else { return nil }; return Recap(id: i, month: m, text: t) } }
    func dropRecap(_ id: Int) { _ = try? mind.call("recap_drop", ["id": id]) }
    func bringBack(_ month: String) { guard (try? mind.call("month_undo", ["month": month])) != nil else { return }; Home.shared.bringBack(month); refresh() }
    func take(abouts l: [JSON]) { _ = try? mind.call("album_abouts", ["list": l]) }
    /// Pictures that came without a word under them: she looks at them when nothing else is going on, and what she saw goes back to the computer, where he may change it.
    private func lookAtNew() async {
        for r in (try? mind.call("album_blank"))?["files"] as? [JSON] ?? [] {
            guard !Task.isCancelled, phase == .ready, active, !inCall, answering == nil, Cool.level < 2, await quiet(20) else { return }
            var tried = UserDefaults.standard.dictionary(forKey: "eyes.tried") as? [String: Int] ?? [:]
            guard let f = r["file"] as? String, tried[f, default: 0] < 2, PartsStore.files.first(where: { $0.key == "eyes" })?.ready == true, let image = UIImage(contentsOfFile: Media.url(f).path) else { continue }
            guard let about = await describe(image, pace: 2) else {
                guard !Task.isCancelled else { return }
                tried[f, default: 0] += 1; UserDefaults.standard.set(tried, forKey: "eyes.tried"); continue // twice without an answer: not again after every word
            }
            _ = try? mind.call("album_abouts", ["list": [["file": f, "about": about]]]); Home.shared.saw(f, about)
            guard await pause(4) else { return }
        }
    }
    func take(picture: Data, about: String, id: String) {
        let name = "home-\(id).jpg"; guard (try? picture.write(to: Media.url(name), options: .atomic)) != nil else { return }
        _ = try? mind.call("album_add", ["file": name, "about": about, "tag": "home"]); countAlbum()
    }
    /// What he took away on the computer goes away here too; what she already sent him stays in the chat.
    func keepPictures(_ ids: [String]) {
        for p in album() where p.file.hasPrefix("home-") && !ids.contains(p.file) { dropFromAlbum(p.file) }
    }
    func givenPictures() -> [String] { (try? mind.call("album"))?["given"] as? [String] ?? [] }
    func held() -> [Any] { (try? mind.call("limits"))?["held"] as? [Any] ?? [] }

    func moments() -> JSON { (try? mind.call("moments")) ?? [:] }

    /// What is in the picture he sent, looked at once by her own brain and kept with it.
    private func look() async {
        guard let m = messages.last(where: { $0.mine }), m.media == "photo", m.about == nil, m.id != UserDefaults.standard.integer(forKey: "eyes.skip"), let file = m.file else { return }
        busy = "بتشوف صورتك…"; defer { busy = nil }
        UserDefaults.standard.set(m.id, forKey: "eyes.open") // if the phone closes the app over it, the next start knows why
        _ = await sees(file, id: m.id)
        UserDefaults.standard.set(0, forKey: "eyes.open")
    }

    /// Her eyes, the words written on it, and whether it resembles something he once gave a name. All of it on this phone.
    private func sees(_ file: String, id: Int? = nil) async -> String? {
        guard let whole = UIImage(contentsOfFile: Media.url(file).path) else { return nil }
        let known = ((try? mind.call("named"))?["named"] as? [JSON] ?? []).compactMap { r in (r["file"] as? String).flatMap { f in (r["name"] as? String).map { (f, $0) } } }
        let side = await Task.detached { (Alike.words(whole), Alike.nearest(file, whole, among: known)) }.value
        guard !Task.isCancelled else { return nil }
        var more: JSON = ["written": side.0]; more["like"] = side.1; more["id"] = id
        return await describe(whole, more)
    }
    private func describe(_ whole: UIImage, _ more: JSON = [:], pace: Int32 = 0) async -> String? {
        guard let eyes = PartsStore.files.first(where: { $0.key == "eyes" }), eyes.ready else { return nil }
        let picture = await Task.detached { () -> (pixels: [UInt8], width: Int, height: Int)? in
            let k = min(1, 896 / max(whole.size.width, whole.size.height, 1)), size = CGSize(width: (whole.size.width * k).rounded(), height: (whole.size.height * k).rounded())
            let format = UIGraphicsImageRendererFormat(); format.scale = 1
            return UIGraphicsImageRenderer(size: size, format: format).image { _ in whole.draw(in: CGRect(origin: .zero, size: size)) }.cgImage.map(Alike.pixels)
        }.value
        guard let picture else { return nil }
        for turn in 0..<2 { // she only repeated one of the examples: asked once more with others
            guard !Task.isCancelled, let page = try? mind.call("look", ["turn": turn]), let text = page["text"] as? String else { return nil }
            let r = await engine.look(eyes: eyes.url.path, picture: picture, page: text, stops: page["stops"] as? [String] ?? [], limit: Int32(page["limit"] as? Int ?? 90), pace: pace)
            guard !Task.isCancelled, r.status == ROOM_OK || r.status == ROOM_TRUNCATED else { return nil }
            if let d = try? mind.call("look_done", ["turn": turn, "output": r.text].merging(more) { $1 }), let about = d["about"] as? String, !about.isEmpty { return about }
        }
        return nil
    }

    private func change(_ message: Message, to text: String) {
        do {
            let r = try mind.call("edit_message", ["id": message.id, "text": text])
            worry(r)
            Notices.shared.cancel(ids(r["dropped"])); plan(r["planned"])
            refresh()
            if r["answer"] as? Bool == true { startAnswer(wait: 1) }
        } catch { problem = error.localizedDescription }
    }

    /// The mind has to know what this phone can do right now, so she never promises a picture that cannot come.
    private func tellAbilities() {
        guard photosPossible != (try? mind.call("settings")["can_photo"] as? String) else { return }
        _ = try? mind.call("settings", ["can_photo": photosPossible])
    }
    /// Nothing decides for her: a picture goes only when she writes it herself.
    private var photosPossible: String { "off" }

    private func answerIfNeeded() {
        tellAbilities()
        guard phase == .ready, active, !inCall, leaving == nil || leaving?.mine == false, let next = try? mind.call("page", ["raw": own]), next["waiting"] as? Bool == true else { if phase == .ready, active, answering == nil { commentLater(6) }; return }
        startAnswer(wait: 0.5)
    }

    func tryAgain() { answerIfNeeded() }

    private func startAnswer(wait: Double) {
        answering?.cancel()
        settling?.cancel(); settling = nil
                engine.cancel()
        answering = Task { [weak self] in
            await self?.answer(wait: wait)
            guard !Task.isCancelled, let self else { return }
            self.answering = nil
        }
    }



    private func answer(wait: Double) async {
        // A short pause lets several quick messages be answered together.
        guard await pause(wait < 0.5 ? 0.6 : min(wait, 6)), phase == .ready else { return }
        _ = try? mind.call("seen") // she has it in front of her now
        refresh()
        defer { writing = false; busy = nil; if !Task.isCancelled { refresh() } }
        await look()
        guard !Task.isCancelled, phase == .ready else { return }
        UIApplication.shared.isIdleTimerDisabled = true
        defer { UIApplication.shared.isIdleTimerDisabled = false }
        writing = true; showTyping()
        let start = Date()
        guard let w = await write("reply") else { return }
        if w.status == ROOM_TOO_LONG { problem = "رسالتك أطول من اللازم، قسّمها."; return }
        sign(w)
        guard !w.parts.isEmpty || !w.marks.isEmpty else { hint = Hint(text: "ما طلع الرد هالمرة.", fix: .again); return }
        lastAnswer = Date().timeIntervalSince(start)
        do {
            if let first = w.parts.first { guard await pause(typingTime(first) - Date().timeIntervalSince(start)) else { return } } // nobody types a sentence in half a second
            func does(_ what: String) -> JSON? { w.marks.first { $0["kind"] as? String == what } }
            var at = Int(Date().timeIntervalSince1970), stored: [JSON] = []
            if !w.parts.isEmpty {
                if voiceNotes, w.wants == "voice" || does("voice") != nil {
                    busy = "بتسجّل…"; if let note = await voiceNote(w.parts, at: Int(Date().timeIntervalSince1970)) { stored = [note] }; busy = nil
                }
                if stored.isEmpty { for (i, part) in w.parts.enumerated() { if i > 0 { at += max(1, Int(typingTime(part).rounded())) }; var one: JSON = ["text": part, "at": at]; if i < w.tos.count, let to = w.tos[i] { one["reply_to"] = to }; if i < w.feels.count, !w.feels[i].isEmpty { one["extra"] = ["feel": w.feels[i]] }; stored.append(one) } }
            }
            guard !Task.isCancelled else { return }
            if !stored.isEmpty {
                let told = try mind.call("said", ["parts": stored])
                plan(told["planned"])
                for (i, id) in ids(told["ids"]).enumerated() { Notices.shared.plan(id: id, text: stored[i]["media"] as? String == "voice" ? "🎤 رسالة صوتية" : w.parts[min(i, w.parts.count - 1)], at: stored[i]["at"] as? Int ?? at) }
            }
            writing = false
            refresh()
            // Things she does, because she wrote so, or because he asked for them in plain words.
            if internet, !child {
                if let m = does("song") ?? does("video"), let what = m["what"] as? String, !what.isEmpty { busy = "بتدوّر…"; if try await !share(find: (m["kind"] as? String == "video" ? "video" : "song", what), at: at + 1) { hint = Hint(text: "ما لقت «\(what)» عالنت.") } }
                else if let m = does("search"), let what = m["what"] as? String, !what.isEmpty { busy = "بتدوّر…"; if try await !share(find: ("fact", what), at: at + 1) { hint = Hint(text: "ما لقت إشي عن «\(what)».") } }
                else if w.wants == "search" { let q = Finder.topic(w.plain); if !q.isEmpty { busy = "بتدوّر…"; if try await !share(find: ("fact", q), at: at + 1) { hint = Hint(text: "ما لقت إشي عن «\(q)».") } } }
                busy = nil
            }
            guard !Task.isCancelled else { return }
            if !child, photos, let p = does("photo") { sendPicture(p["what"] as? String ?? "", at: at + 2, by: w.plain.contains("صور") ? "asked" : "she", said: w.parts.joined(separator: " ")) }
            if let st = does("status"), !child, statusesOn, let what = st["what"] as? String, !what.isEmpty { _ = try? mind.call("status_put", ["text": what]); loadStatuses() }
            if let f = does("face"), !child, let p = try? mind.call("pic_pick", ["text": f["what"] as? String ?? ""]), let file = p["file"] as? String { // she feels like another picture of herself
                try? FileManager.default.removeItem(at: Home.facePicture); try? FileManager.default.copyItem(at: Media.url(file), to: Home.facePicture); HerFace.fresh(); countAlbum(); objectWillChange.send()
            }
            settleLater()
        } catch { problem = error.localizedDescription }
    }

    /// The sign she wrote for his message: any emoji, and only when she wrote one.
    @discardableResult private func sign(_ w: Words) -> String? {
        guard !child, let e = w.marks.first(where: { $0["kind"] as? String == "react" })?["what"] as? String, !e.isEmpty else { return nil }
        _ = try? mind.call("touch", ["emoji": e]); withAnimation { refresh() }; return e
    }

    /// She writes without commas; her voice still has to breathe. Only what the voice reads is touched.
    nonisolated static func breathe(_ t: String) -> String {
        var out: [String] = [], run = 0
        for w in t.split(separator: " ").map(String.init) {
            if run >= 4, ["بس", "لأنه", "لإنه", "عشان", "وبعدين", "بعدين", "يعني", "ولما", "إذا", "وإذا", "مع", "لحد"].contains(w), let l = out.last, !"،.!?؟,".contains(l.last ?? " ") { out[out.count - 1] = l + "،"; run = 0 }
            out.append(w); run = "،.!?؟,".contains(w.last ?? " ") ? 0 : run + 1
        }
        return out.joined(separator: " ")
    }


    /// She wrote that she sends a picture: one she has that fits, else her wish goes to the painter at home and the picture comes when it is done.
    private func sendPicture(_ what: String, at: Int, by: String = "she", said: String = "") {
        guard photos, let p = try? mind.call("pic_pick", ["text": what]), !child else { return }
        if p["none"] as? Bool == false, let file = p["file"] as? String, FileManager.default.fileExists(atPath: Media.url(file).path) { give(file, p["about"] as? String ?? "", at: at); countAlbum(); return }
        guard Home.shared.paired else { return }
        Home.shared.wish(what, by: by, said: said)
    }
    private func give(_ file: String, _ about: String, at: Int) {
        let one: JSON = ["text": "", "at": at, "media": "photo", "file": file, "extra": ["about": about]]
        for id in ids((try? mind.call("said", ["parts": [one], "kind": "chat"]))?["ids"]) { Notices.shared.plan(id: id, text: "📷 صورة", at: at) }
        refresh()
    }
    /// The picture she had wished for is painted.
    func arrived(picture: Data, about: String) -> Bool {
        guard !child, !inCall, let image = UIImage(data: picture), let file = try? Media.save(picture: image) else { return false }
        if hint?.text == "الصورة بتوصل بعدين." { hint = nil }
        give(file, about, at: Int(Date().timeIntervalSince1970)); return true
    }
    func countAlbum() { albumReady = (try? mind.call("album"))?["ready"] as? Int ?? 0; tellAbilities() }
    func album() -> [(file: String, about: String)] { ((try? mind.call("album"))?["files"] as? [JSON] ?? []).compactMap { r in (r["file"] as? String).map { (file: $0, about: r["about"] as? String ?? "") } } }
    func dropFromAlbum(_ file: String) { _ = try? mind.call("album_drop", ["file": file]); try? FileManager.default.removeItem(at: Media.url(file)); countAlbum() }

    /// The whole reply as one recording. Nil when her voice fails, then the text is sent instead.
    private func voiceNote(_ parts: [String], at: Int) async -> JSON? {
        let text = parts.joined(separator: "\n")
        do {
            let sound = try await Voice.shared.tell(parts.map(Self.breathe).joined(separator: ". "))
            let file = try Media.save(sound: sound)
            return ["text": text, "at": at, "media": "voice", "file": file, "extra": ["seconds": Double(sound.count) / 24_000]]
        } catch { return nil }
    }

    // MARK: things from the internet

    /// Finds one thing and puts it in the chat. What she has to say about it she says herself. False when nothing was found.
    private func share(find: (kind: String, query: String), at: Int) async throws -> Bool {
        let several: [Found] = []
        guard let found = try? await Finder.find(kind: find.kind, query: find.query, seed: 0) else { return false }
        guard !Task.isCancelled else { return false }
        _ = try mind.call("shared", ["found": found.json, "interest": "", "asked": true])
        var extra: JSON = ["title": found.title, "link": found.link, "source": found.source, "about": String(found.more.prefix(300))]
        extra["extra_link"] = found.extraLink
        if let url = found.preview, let data = await Finder.load(url) { // thirty seconds of the song, played right here
            let name = Media.newName("song", "m4a")
            if (try? data.write(to: Media.url(name))) != nil { extra["preview"] = name }
        }
        var message: JSON = ["text": "", "at": at, "media": "link", "extra": extra]
        if let url = found.image, let data = await Finder.load(url), UIImage(data: data) != nil {
            let name = Media.newName("link", "jpg")
            try data.write(to: Media.url(name))
            message["file"] = name
        }
        if several.count > 1 { // a few to choose from
            var more: [String] = []
            for f in several.dropFirst().prefix(3) { if let url = f.image, let data = await Finder.load(url), UIImage(data: data) != nil { let name = Media.newName("link", "jpg"); if (try? data.write(to: Media.url(name))) != nil { more.append(name) } } }
            extra["more"] = more; message["extra"] = extra
        }
        guard !Task.isCancelled else { return false }
        for id in ids(try mind.call("said", ["parts": [message], "kind": "chat"])["ids"]) {
            Notices.shared.plan(id: id, text: found.title, at: at)
        }
        return true
    }

    // MARK: calls

    func callStarts() async -> Bool {
        guard phase == .ready else { return false }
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
    func callGreeting(hers: Bool) async -> String? { await callSay(hers ? "هي اتصلت فيه، وهو رد" : "هو اتصل فيها، وهي ردت") }

    /// She says something by herself: at the beginning, or when it went quiet. The situation is told, not the words.
    func callSay(_ what: String) async -> String? {
        let now = ["quiet": "هو ساكت بالمكالمة", "quiet2": "لسا ساكت", "again": "ما انسمع منيح", "back": "رجع الصوت"][what] ?? what
        guard let w = await write("first", hint: now), !w.parts.isEmpty else { return nil }
        let text = w.parts.prefix(2).joined(separator: "\n")
        _ = try? mind.call("said", ["parts": [["text": text, "at": Int(Date().timeIntervalSince1970), "media": "callsaid"] as JSON]])
        return text
    }

    /// Reads the conversation while the phone still rings.
    func callWarm() async {
        guard let page = try? await mind.quietly("page", ["raw": own, "kind": "warm"]), !Task.isCancelled, let text = page["text"] as? String else { return }
        await engine.warm(text, special: page["special"] as? Bool ?? false)
    }

    /// Her answer, handed over sentence by sentence while she still thinks about the rest.
    func callAnswer(to words: String, say: @escaping @MainActor (String) -> Void) async {
        do {
            let heard = try mind.call("heard", ["text": words, "call": true])
            Notices.shared.cancel(ids(heard["dropped"])); plan(heard["planned"])
            worry(heard)
            var said: [String] = []
            func give(_ raw: String) {
                for line in (try? mind.call("page_done", ["raw": own, "text": raw]))?["parts"] as? [String] ?? [] { said.append(line); say(line) }
            }
            let page = try mind.call("page", ["raw": own])
            guard let text = page["text"] as? String else { return }
            let (stream, feed) = AsyncStream<String>.makeStream(), engine = self.engine
            let special = page["special"] as? Bool ?? false, stops = page["stops"] as? [String] ?? []
            let work = Task { () -> Void in
                _ = await engine.page(text, special: special, stops: stops, heat: 0.7, limit: 260) { feed.yield($0) }
                feed.finish()
            }
            var rest = ""
            for await piece in stream {
                rest += piece
                while let cut = Self.sentenceEnd(rest, first: said.isEmpty) { give(String(rest[..<cut])); rest = String(rest[cut...]) }
                if Task.isCancelled { engine.cancel() }
            }
            await work.value
            if !Task.isCancelled, !rest.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty { give(rest) }
            guard !said.isEmpty else { return }
            try mind.call("said", ["parts": [["text": said.joined(separator: " "), "at": Int(Date().timeIntervalSince1970), "media": "callsaid"] as JSON]])
        } catch {}
    }

    /// Where the first whole sentence ends, if there is one. Very short ones wait for the next.
    /// Her first words go out already at a comma, so he hears her sooner.
    nonisolated static func sentenceEnd(_ text: String, first: Bool = false) -> String.Index? {
        var i = text.startIndex
        while i < text.endIndex {
            if ".!?؟\n".contains(text[i]) || (first && "،,…".contains(text[i])) {
                let end = text.index(after: i)
                if text[..<end].split(whereSeparator: { $0 == " " || $0 == "\n" }).count >= (first ? 2 : 3) { return end }
            }
            i = text.index(after: i)
        }
        return nil
    }

    func callEnough() { engine.enough() }


    private func typingTime(_ text: String) -> Double { min(4, 0.8 + Double(text.count) * 0.045) }

    /// Shows what has arrived, and wakes up again when the next message is due.
    func refresh() {
        clock?.cancel()
        let arrived = ((try? mind.call("due"))?["arrived"] as? [JSON]) ?? []
        let now = Int(Date().timeIntervalSince1970)
        if active, arrived.contains(where: { $0["media"] as? String == "call" && now - ($0["at"] as? Int ?? 0) < 90 }) { CallModel.shared.ring(logged: true) }
        if active, !arrived.isEmpty, phase == .ready, answering == nil, settling == nil || resting, list("upcoming").isEmpty { settleLater() }
        if let p = (try? mind.call("presence"))?["text"] as? String, p != presence { presence = p }
        let all = list("messages").compactMap(Message.init).filter { $0.id != leaving?.id }
        let shown = all.filter { $0.media != "callsaid" && (!child || $0.id >= childFrom) }
        if active, let last = shown.last, !last.mine, let before = messages.last?.id, last.id > before, !messages.isEmpty { UIImpactFeedbackGenerator(style: .soft).impactOccurred() }
        messages = shown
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

    /// As soon as she has said what she had to say, she wonders what comes next. His first letter stops it; his next word starts it over.
    private func settleLater() {
        settling?.cancel(); resting = false
        settling = Task { [weak self] in guard await self?.quiet(4) == true else { return }; await self?.settle() }
    }
    /// True once he has left the screen and the keys alone for that long.
    private func quiet(_ seconds: Double) async -> Bool {
        repeat { guard await pause(min(seconds, max(1, seconds - Date().timeIntervalSince(TouchWatch.last)))) else { return false } } while Date().timeIntervalSince(TouchWatch.last) < seconds
        return !Task.isCancelled
    }
    private func expectSoon() { if settling == nil || resting, answering == nil { settleLater() } }
    private func settle() async {
        guard phase == .ready, active, !testing, !inCall, !child, answering == nil, Cool.side else { settling = nil; return }
        await expect(with: engine)
        guard !Task.isCancelled else { return }
        Sky.shared.look()
        resting = true; let rested = await quiet(150); if !Task.isCancelled { resting = false }
        if rested { await lookAtNew() } // her eyes are heavy, they open when the talk rests
        guard !Task.isCancelled else { return }
        settling = nil
    }

    /// What she would write, and when: both are hers. Each waits in the chat and as a notice; all of it goes when he speaks.
    private func expect(with brain: Engine) async {
        guard initiative != "off", let page = try? await mind.quietly("expect"), !Task.isCancelled, page["none"] as? Bool == false, let text = page["text"] as? String else { return }
        let r = await brain.page(text, special: false, stops: page["stops"] as? [String] ?? [], heat: 0.7, limit: Int32(page["limit"] as? Int ?? 420), pace: 2)
        guard !Task.isCancelled, r.stats.status == ROOM_OK || r.stats.status == ROOM_TRUNCATED, var done = try? mind.call("expect_done", ["text": r.text]) else { return }
        Notices.shared.cancel(ids(done["dropped"]))
        if let more = done["more"] as? String, !more.isEmpty { // she named a time and stopped: her line is opened for her, as in every reply
            let w = await brain.page(text.dropLast() + more, special: false, stops: page["stops"] as? [String] ?? [], heat: 0.7, limit: 200, pace: 2)
            guard !Task.isCancelled, w.stats.status == ROOM_OK || w.stats.status == ROOM_TRUNCATED, let d = try? mind.call("expect_done", ["text": more.dropFirst() + w.text]) else { return }
            done = d
        }
        Notices.shared.cancel(ids(done["dropped"]))
        for part in done["parts"] as? [JSON] ?? [] {
            guard let at = part["at"] as? Int else { continue }
            var one: JSON = ["text": part["text"] as? String ?? "", "at": at], said = part["text"] as? String ?? "", ring = false
            if let f = part["feel"] as? String, !f.isEmpty { one["extra"] = ["feel": f] }
            if let m = part["mark"] as? JSON {
                switch m["kind"] as? String {
                case "call": guard calls, PartsStore.shared.ready("calls") else { continue }; one["media"] = "call"; one["extra"] = ["seconds": 0]; said = "📞 بتتصل فيك… اضغط لترد"; ring = true
                case "photo":
                    guard photos, let p = try? mind.call("pic_pick", ["text": m["what"] as? String ?? ""]), p["none"] as? Bool == false, let f = p["file"] as? String else { if let w = m["what"] as? String { Home.shared.wish(w) }; continue }
                    one["media"] = "photo"; one["file"] = f; one["extra"] = ["about": p["about"] as? String ?? ""]; said = "📷 صورة"; countAlbum()
                default: continue
                }
            }
            for id in ids((try? mind.call("said", ["parts": [one], "kind": "later"]))?["ids"]) { Notices.shared.plan(id: id, text: said, at: at, call: ring) }
        }
        refresh()
    }

    private func remember() async -> Bool? {
        for _ in 0..<(Cool.side ? 6 : 1) { // every message of his is read, also when many came at once
            guard let task = try? mind.call("learn"), task["none"] as? Bool == false else { break }
            guard let system = task["system"] as? String, let prompt = task["prompt"] as? String else { continue }
            let r = await engine.ask(system: system, prompt: prompt, grammar: task["grammar"] as? String, temperature: 0.1, limit: 220)
            guard !Task.isCancelled, r.status == ROOM_OK || r.status == ROOM_TRUNCATED else { return nil }
            _ = try? mind.call("learned", ["upto": task["upto"] ?? 0, "said": task["said"] ?? "", "output": r.text]); loadMemories()
        }
        return true
    }

    // MARK: statuses

    func loadStatuses() {
        guard let all = try? mind.call("statuses") else { return }
        hers = (all["hers"] as? [JSON] ?? []).compactMap(Status.init); his = (all["his"] as? [JSON] ?? []).compactMap(Status.init)
    }

    /// What she has put up since he was last here. Songs are looked up before they show.
    private func tickStatuses() {
        guard let t = try? mind.call("status_tick") else { return }
        for f in t["files"] as? [JSON] ?? [] { if let n = f["file"] as? String { try? FileManager.default.removeItem(at: Media.url(n)) } }
        for f in t["files"] as? [String] ?? [] { try? FileManager.default.removeItem(at: Media.url(f)) }
        countAlbum(); loadStatuses()
        let need = t["need"] as? [JSON] ?? []
        guard !need.isEmpty, internet else { return }
        Task { [weak self] in
            for one in need {
                guard let id = one["id"] as? Int, let query = one["query"] as? String, let found = try? await Finder.find(kind: "song", query: query, seed: id % 7) else { continue }
                var extra: JSON = ["title": found.title, "link": found.link, "source": found.source]
                if let url = found.preview, let data = await Finder.load(url) { let name = Media.newName("song", "m4a"); if (try? data.write(to: Media.url(name))) != nil { extra["preview"] = name } }
                _ = try? self?.mind.call("status_song", ["id": id, "extra": extra])
            }
            self?.loadStatuses()
        }
    }

    func see(_ s: Status) { guard !s.mine, !s.seen else { return }; _ = try? mind.call("status_see", ["id": s.id]) }
    func answer(_ s: Status, _ text: String) { send(text, with: ["status": ["text": s.kind == "song" ? (s.title ?? "") : s.text, "about": s.about ?? "", "kind": s.kind, "mine": false] as JSON]) }
    func dropStatus(_ s: Status) {
        if let f = (try? mind.call("status_drop", ["id": s.id]))?["file"] as? String { try? FileManager.default.removeItem(at: Media.url(f)) }
        loadStatuses()
    }

    /// His own, for her eyes only. She looks at it after a little while and says something about it.
    func post(_ text: String, picture: UIImage?) {
        do {
            var one: JSON = ["text": text]
            if let picture { one["file"] = try Media.save(his: picture) }
            let r = try mind.call("status_add", one)
            worry(r)
            loadStatuses()
            guard let id = r["id"] as? Int else { return }
            UserDefaults.standard.set((UserDefaults.standard.array(forKey: "status.owed") as? [Int] ?? []) + [id], forKey: "status.owed")
            commentLater(1)
        } catch { problem = error.localizedDescription }
    }
    private func commentLater(_ seconds: Double) { Task { [weak self] in guard await pause(seconds) else { return }; await self?.comment() } }
    private func comment() async {
        var owed = UserDefaults.standard.array(forKey: "status.owed") as? [Int] ?? []
        guard let id = owed.first, active, phase == .ready, !inCall, answering == nil else { return }
        owed.removeFirst(); UserDefaults.standard.set(owed, forKey: "status.owed")
        guard let s = his.first(where: { $0.id == id }) else { return }
        settling?.cancel(); settling = nil; engine.cancel()
        var about = ""
        if let file = s.file { about = await sees(file) ?? "" }
        guard let task = try? mind.call("status_comment", ["id": id, "about": about]), task["none"] as? Bool == false,
              let w = await write("first", hint: "شافت حالته: " + (s.text.isEmpty ? (about.isEmpty ? "صورة" : about) : s.text)), active, answering == nil, let first = w.parts.first else { return }
        let parts = w.parts
        writing = true; showTyping()
        let ok = await pause(typingTime(first)); writing = false
        guard ok else { return }
        let now = Int(Date().timeIntervalSince1970)
        _ = try? mind.call("said", ["parts": parts.prefix(2).enumerated().map { i, t in var p: JSON = ["text": t, "at": now + i * 2]; if i == 0 { p["extra"] = task["extra"] }; return p }, "kind": "status"])
        _ = try? mind.call("status_said", ["id": id])
        refresh(); settleLater()
        if !owed.isEmpty { commentLater(20) }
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
        if key == "initiative", value == "off" { Notices.shared.cancel(ids((try? mind.call("let_go"))?["dropped"])) } else if key == "initiative" { expectSoon() }
        if key == "statuses" { tickStatuses() }
    }

    // MARK: his appointments

    struct Plan: Identifiable { let id: Int; let text: String; let at: Date?; let timed: Bool }
    func plans() -> [Plan] {
        ((try? mind.call("plans"))?["plans"] as? [JSON] ?? []).compactMap { p in (p["id"] as? Int).map { Plan(id: $0, text: p["what"] as? String ?? "", at: (p["at"] as? Int).map { Date(timeIntervalSince1970: Double($0)) }, timed: (p["timed"] as? Int ?? 0) == 1) } }
    }
    func dropPlan(_ id: Int) { Notices.shared.cancel(ids((try? mind.call("plan_drop", ["id": id]))?["dropped"])) }
    private func syncPlans() { guard let r = try? mind.call("plans_sync") else { return }; Notices.shared.cancel(ids(r["dropped"])); plan(r["planned"]) }

    private func readSettings(_ s: JSON) {
        statusesOn = s["statuses"] as? String != "off"
        absence = s["absence"] as? String ?? "natural"
        initiative = s["initiative"] as? String ?? "some"
        internet = s["internet"] as? String != "off"
        voiceNotes = s["voice"] as? String != "off"
        photos = s["photos"] as? String != "off"
        calls = s["calls"] as? String != "off"
    }

    func clearChat() {
        stopWork()
        Home.shared.forgetWishes()
        change("clear_chat", [:])
        Media.tidy()
        Notices.shared.cancelAll(); Notices.shared.monthly()
        syncPlans()
        refresh()
        Task { await sayHello() }
    }

    func wipe() {
        stopWork()
        Home.shared.forgetWishes()
        change("wipe", [:]); Home.shared.again()
        Media.tidy()
        Notices.shared.cancelAll(); Notices.shared.monthly()
        measures = []
        if let s = try? mind.call("settings") { readSettings(s) }
        loadStatuses()
        refresh()
        Task { await sayHello() }
    }

    /// Everything, pictures included, written straight into a file.
    func exportBackup(password: String) throws -> (url: URL, pictures: Int, missing: Int) {
        let backup = try mind.call("export")["backup"] as? JSON ?? [:]
        let names = ((try mind.call("files")["files"] as? [JSON]) ?? []).compactMap { $0["file"] as? String }
        let there = names.filter { FileManager.default.fileExists(atPath: Media.url($0).path) }
        let url = URL.temporaryDirectory.appending(path: "\(Persona.id)-backup.\(Persona.id)")
        try? FileManager.default.removeItem(at: url)
        try Backup.write(JSONSerialization.data(withJSONObject: backup), files: there.map { ($0, Media.url($0)) }, to: url, password: password)
        return (url, there.count, names.count - there.count)
    }

    func importBackup(_ file: URL, password: String) throws {
        let fresh = URL.temporaryDirectory.appending(path: "back-\(UUID().uuidString)", directoryHint: .isDirectory)
        try FileManager.default.createDirectory(at: fresh, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: fresh) }
        guard var backup = try JSONSerialization.jsonObject(with: Backup.read(file, password: password, into: fresh)) as? JSON else { throw MindError(errorDescription: "الملف خربان") }
        stopWork()
        let media = backup.removeValue(forKey: "media") as? [String: String] ?? [:]
        try mind.call("import", ["backup": backup])
        for name in (try? FileManager.default.contentsOfDirectory(atPath: fresh.path)) ?? [] where !FileManager.default.fileExists(atPath: Media.url(name).path) { try? FileManager.default.moveItem(at: fresh.appending(path: name), to: Media.url(name)) }
        for (name, text) in media where !name.contains("/") && !FileManager.default.fileExists(atPath: Media.url(name).path) { // files from before 0.5.2
            if let data = Data(base64Encoded: text) { try? data.write(to: Media.url(name), options: .atomic) }
        }
        countAlbum()
        Notices.shared.cancelAll(); Notices.shared.monthly()
        loadMemories()
        if let s = try? mind.call("settings") { readSettings(s) }
        if let info = try? mind.call("tune_info") { readUpdate(info) }
        syncPlans(); loadStatuses()
        refresh()
    }

    // MARK: updates by file


    /// A small file with a new character, examples, tastes or look. Memories and messages are not touched.
    func update(from data: Data) throws -> String {
        guard data.count < 300_000, let update = try? JSONSerialization.jsonObject(with: data) as? JSON else {
            throw MindError(errorDescription: "هذا مش ملف تحديث لـ\(Persona.name).")
        }
        do {
            let info = try mind.call("tune", ["update": update])
            readUpdate(info)
            return updateTitle ?? ""
        } catch { throw MindError(errorDescription: error.localizedDescription.contains("needs a newer app") ? "هالتحديث بده نسخة أحدث من التطبيق." : "ما قدرت أستعمل ملف التحديث، وما تغيّر إشي.") }
    }

    /// Back to exactly what was before the file, while it is still on trial.
    func undoUpdate() { if let info = try? mind.call("tune_back") { readUpdate(info) } }
    func checkUpdate() { if let info = try? mind.call("tune_info") { readUpdate(info) } }
    private func readUpdate(_ info: JSON) { updateTitle = Self.title(info); trialLeft = info["trial_left"] as? Int ?? 0 }
    /// "يوم و5 ساعات"
    var trialText: String {
        let h = max(1, (trialLeft + 1800) / 3600), d = h / 24, r = h % 24
        let hours = r == 0 ? "" : r == 1 ? "ساعة" : r == 2 ? "ساعتين" : r <= 10 ? "\(r) ساعات" : "\(r) ساعة"
        return (d == 0 ? "" : d == 1 ? "يوم" : "يومين") + (d > 0 && r > 0 ? " و" : "") + hours
    }

    private static func title(_ info: JSON) -> String? {
        guard let version = info["version"] as? Int, version > 0 else { return nil }
        return "\(info["title"] as? String ?? "") (\(version))"
    }

    // MARK: speed test, outside the conversation

    static let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? ""
    static let questions = ["مرحبا", "اليوم تعبت كثير بالشغل", "سيارتي وقفت بنص الطريق وما حدا وقف يساعدني"]

    /// The same road an ordinary message takes. Nothing of it enters the chat.
    func runTest() async {
        guard phase == .ready, !testing, answering == nil else { return }
        settling?.cancel(); warming?.cancel(); warming = nil; engine.cancel()
        testing = true
        measures = []
        batteryAtStart = Device.battery
        await callWarm() // as it is when he has begun to type
        for question in Self.questions where testing {
            guard let page = try? mind.call("page", ["raw": own, "kind": "sample", "text": question]), let text = page["text"] as? String else { break }
            let start = Date()
            let r = await engine.page(text, special: page["special"] as? Bool ?? false, stops: page["stops"] as? [String] ?? [], heat: 0.7, limit: 80)
            guard r.stats.status == ROOM_OK || r.stats.status == ROOM_TRUNCATED else { break }
            measures.append(Measure(question: question, answer: r.text, thinking: r.stats.raw.first_token_ms / 1000, writing: Date().timeIntervalSince(start), speed: r.stats.raw.tokens_per_second,
                                    tokens: Int(r.stats.raw.reply_tokens), memory: Device.footprint, heat: Device.heat))
        }
        testing = false
        settleLater()
    }

    func stopTest() { testing = false; engine.cancel() }

    var report: String {
        var lines = [
            "تقرير \(Persona.name) \(Self.version)",
            "الجهاز: \(Device.machine) — iOS \(UIDevice.current.systemVersion)",
            "النموذج: \(modelName)",
            "وقت فتح النموذج: \(Self.number(loadSeconds)) ث",
            "الذاكرة: مستعمل \(Device.gigabytes(Device.footprint))، متاح \(Device.gigabytes(Device.available))",
            "الحرارة: \(Device.heat)"
        ]
        if lastAnswer > 0 { lines.append("آخر رد حقيقي: \(Self.number(lastAnswer)) ث من رسالتك لحد ما عرفت شو بدها تحكي") }
        if let t = CallModel.shared.times { lines.append("آخر رد بمكالمة: سمعت \(Self.number(t.hear))، فكّرت \(Self.number(t.think))، جهّزت الصوت \(Self.number(t.speak)) ث") }
        if let start = batteryAtStart, let now = Device.battery { lines.append("البطارية: من \(start)% إلى \(now)%") }
        for (i, m) in measures.enumerated() {
            lines.append("\n\(i + 1)) \(m.question)\n\(m.answer)")
            lines.append("[تفكير \(Self.number(m.thinking)) ث، كتابة ثلاث ردود \(Self.number(m.writing)) ث، السرعة \(Self.number(m.speed)) رمز/ث، \(m.tokens) رمز، \(Device.gigabytes(m.memory))، الحرارة \(m.heat)]")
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
func pause(_ seconds: Double) async -> Bool {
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
