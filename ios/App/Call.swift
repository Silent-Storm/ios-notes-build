import AVFoundation
import SwiftUI
import UIKit

/// A spoken conversation inside the app: he talks, she listens until he stops, thinks and answers aloud.
@MainActor
final class CallModel: ObservableObject {
    enum State: Equatable { case none, ringing, opening, listening, thinking, speaking, held, failed(String) }
    static let shared = CallModel()

    @Published private(set) var state: State = .none
    @Published private(set) var level: Float = 0
    @Published private(set) var began: Date?
    @Published private(set) var heardText = ""
    @Published private(set) var times: (hear: Double, think: Double, speak: Double)? // the last answer, for the numbers page
    @Published var loud = true { didSet { route() } }
    @Published var muted = false { didSet { listener.set(muted: muted) } }

    private let audio = AVAudioEngine()
    private let voice = AVAudioPlayerNode()
    private let listener = Listener()
    private var work: Task<Void, Never>?
    private var tapped = false
    private var watching: [NSObjectProtocol] = []
    private var heldAt: Date?
    private var fillers: [[Float]] = []
    private var queued = 0.0, startedAt = Date.distantPast // seconds of sound handed to the player, and since when
    private var interrupted = false, hummed = false

    /// `logged`: the call already stands in the chat, because it was planned there.
    func ring(logged: Bool = false) {
        guard state == .none else { return }
        guard PartsStore.shared.ready("calls") else { return }
        state = .ringing
        hers = true
        Ring.shared.start(hers: true)
        work = Task { [weak self] in // nobody rings for ever
            try? await Task.sleep(for: .seconds(40))
            guard !Task.isCancelled, let self, self.state == .ringing else { return }
            self.work = nil
            self.hangUp()
            ChatModel.shared.missedCall(logged: logged)
        }
    }
    private var hers = false

    func dial() {
        guard PartsStore.shared.ready("calls") else {
            ChatModel.shared.hint = Hint(text: "عشان تحكوا صوت بدها ملف السمع، مرة وحدة.", fix: .part("calls"))
            return
        }
        answer()
    }

    func answer() {
        if state == .ringing { work?.cancel(); work = nil } else { hers = false }
        guard work == nil else { return }
        Ring.shared.stop()
        if !hers { Ring.shared.start(hers: false) }
        state = .opening
        work = Task { [weak self] in await self?.run() }
    }

    func hangUp() {
        guard state != .none else { return }
        work?.cancel(); work = nil
        Ring.shared.stop()
        early?.cancel(); early = nil
        listener.stop()
        stopAudio()
        watching.forEach { NotificationCenter.default.removeObserver($0) }
        watching = []
        UIApplication.shared.isIdleTimerDisabled = false
        try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
        ChatModel.shared.callEnds(seconds: began.map { max(1, Int(Date().timeIntervalSince($0))) } ?? 0)
        Task { await Ears.shared.close() }
        began = nil; heldAt = nil; heardText = ""
        muted = false
        hers = false
        state = .none
    }

    /// He left the app: the call waits for him instead of ending.
    func hold() {
        guard state != .none, state != .ringing, began != nil else { hangUp(); return }
        if case .failed = state { hangUp(); return }
        work?.cancel(); work = nil
        listener.stop()
        stopAudio()
        try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
        heldAt = Date()
        state = .held
    }

    func resume() {
        guard state == .held, let since = heldAt else { return }
        heldAt = nil
        guard Date().timeIntervalSince(since) < 300 else { hangUp(); return }
        state = .opening
        work = Task { [weak self] in
            guard let self else { return }
            for _ in 0..<60 where ChatModel.shared.phase == .opening || ChatModel.shared.phase == .closed { try? await Task.sleep(for: .seconds(1)) }
            guard !Task.isCancelled else { return }
            do { try self.startAudio() } catch { self.fail("المايكروفون ما اشتغل: \(error.localizedDescription)"); return }
            if let words = await ChatModel.shared.callSay("back") { await self.speak(words) }
            await self.talk()
        }
    }

    /// He pressed "I am done": what he said so far is answered now.
    func finished() { listener.finishNow() }

    /// He cuts in: she stops at once and listens.
    func interrupt() {
        guard state == .speaking || state == .thinking else { return }
        interrupted = true
        ChatModel.shared.callEnough()
        voice.stop()
    }

    private func fail(_ why: String) { state = .failed(why) }

    private func run() async {
        guard await AVAudioApplication.requestRecordPermission() else { fail("اسمح للمايكروفون من إعدادات الآيفون."); return }
        for _ in 0..<150 where ChatModel.shared.phase == .opening { try? await Task.sleep(for: .seconds(1)) } // she may still be waking up
        guard !Task.isCancelled else { return }
        guard await ChatModel.shared.callStarts() else { fail("مشغولة هسا. جرّب بعد شوي."); return }
        guard await Ears.shared.open(PartsStore.files.first { $0.key == "ears" }!.url) else { fail("ملف المكالمات خربان. احذفه من الإعدادات ونزّله من جديد."); return }
        guard !Task.isCancelled else { return }
        await ChatModel.shared.callWarm() // the conversation is read while it rings
        let hello = await ChatModel.shared.callGreeting(hers: hers) // thought of while it still rings
        if fillers.isEmpty { for t in ["ممم"] { if let s = try? await Voice.shared.say(t) { fillers.append(s) } } }
        guard !Task.isCancelled else { return }
        Ring.shared.stop()
        do { try startAudio(); watch() } catch { fail("المايكروفون ما اشتغل: \(error.localizedDescription)"); return }
        began = Date()
        UIApplication.shared.isIdleTimerDisabled = true // a dark screen would end the call
        state = .thinking
        if let hello { await speak(hello) }
        await talk()
    }

    private func talk() async {
        var missed = 0, quiet = 0
        while !Task.isCancelled {
            state = .listening
            // Nobody sits on the phone in silence for ever: after a while she says something, twice at most, and then keeps him company.
            let waits = quiet == 0 ? 9.0 : 16.0
            let silence = quiet > 1 || muted ? nil : Task { @MainActor [weak self] in
                for _ in 0..<600 { // his breath or half a word starts the count again
                    guard let self, let since = self.listener.quietSince else { return }
                    let left = waits - Date().timeIntervalSince(since); if left <= 0 { break }
                    try? await Task.sleep(for: .seconds(max(0.3, left))); if Task.isCancelled { return }
                }
                guard let self, self.state == .listening, !self.muted else { return }
                self.listener.giveUp()
            }
            let caught = await listener.next(); silence?.cancel()
            guard !Task.isCancelled else { return }
            guard let sound = caught else {
                guard state == .listening, began != nil, quiet < 2 else { continue }
                quiet += 1; state = .thinking
                if let words = await ChatModel.shared.callSay(quiet == 1 ? "quiet" : "quiet2"), !Task.isCancelled { await speak(words) }
                continue
            }
            quiet = 0
            state = .thinking
            interrupted = false
            let t0 = Date()
            // What he said was already being understood while he was falling silent.
            let words: String
            if let early, listener.unchanged { words = await early.value } else { early?.cancel(); words = await Ears.shared.hear(sound) }
            early = nil
            guard !Task.isCancelled else { return }
            guard !words.isEmpty else { // she says so once, instead of a silence he cannot explain
                missed += 1
                if missed == 2 { missed = 0; if let words = await ChatModel.shared.callSay("again"), !Task.isCancelled { await speak(words) } }
                continue
            }
            missed = 0
            heardText = words
            let heard = Date().timeIntervalSince(t0), t1 = Date()
            var first: Double?
            queued = 0
            // Only when it really takes long she says so, like anyone on the phone, and not twice in a row.
            let hum = Task { @MainActor [weak self] in
                try? await Task.sleep(for: .milliseconds(2600))
                guard !Task.isCancelled, let self, self.state == .thinking, !self.interrupted, !self.hummed, !self.fillers.isEmpty else { return }
                self.hummed = true
                self.enqueue(self.fillers[0])
            }
            // Each sentence is spoken as soon as it is ready, while she still thinks about the next.
            let (lines, feed) = AsyncStream<String>.makeStream()
            let thinking = Task { @MainActor in await ChatModel.shared.callAnswer(to: words) { feed.yield($0) }; feed.finish() }
            for await line in lines {
                guard !Task.isCancelled, !interrupted else { break }
                if first == nil { first = Date().timeIntervalSince(t1) }
                let t2 = Date()
                guard let sound = try? await Voice.shared.say(line), !Task.isCancelled, !interrupted else { continue }
                hum.cancel()
                if first == nil || Date().timeIntervalSince(t1) < 2.6 { hummed = false }
                times = (heard, first ?? 0, Date().timeIntervalSince(t2))
                state = .speaking
                enqueue(sound)
            }
            hum.cancel()
            if Task.isCancelled { thinking.cancel(); return }
            await thinking.value
            await drain()
            if !interrupted { listener.reset() } // when he cut in, what he said over her is kept
        }
    }

    private var early: Task<String, Never>?
    /// He seems to be done: listening back starts now, and is thrown away if he goes on.
    private func maybeDone(_ sound: [Float]) {
        guard state == .listening else { return }
        early?.cancel()
        early = Task { await Ears.shared.hear(sound) }
    }

    private func enqueue(_ sound: [Float]) {
        if !audio.isRunning { restartAudio() }
        guard audio.isRunning, let buffer = Speaker.buffer(sound) else { return }
        let left = max(0, queued - Date().timeIntervalSince(startedAt))
        startedAt = Date(); queued = left + Double(sound.count) / 24_000
        if UserDefaults.standard.object(forKey: "cutin") as? Bool ?? true { listener.watch { @Sendable [weak self] in Task { @MainActor [weak self] in self?.interrupt() } } }
        voice.scheduleBuffer(buffer, completionHandler: nil)
        voice.play() // the player may still call itself playing after the sound engine was started anew
    }

    /// Waits until everything was heard, by the clock: the player's own callback never comes when a call is cut.
    private func drain() async {
        while !Task.isCancelled, !interrupted, Date().timeIntervalSince(startedAt) < queued + 0.2 {
            if !audio.isRunning { restartAudio() } // headphones came or went in the middle of a word
            try? await Task.sleep(for: .milliseconds(60))
        }
        queued = 0
        listener.unwatch()
    }

    private func startAudio() throws {
        let session = AVAudioSession.sharedInstance()
        try session.setCategory(.playAndRecord, mode: .voiceChat, options: [.allowBluetooth, .defaultToSpeaker])
        try session.setActive(true)
        route()
        if voice.engine == nil {
            audio.attach(voice)
            audio.connect(voice, to: audio.mainMixerNode, format: AVAudioFormat(standardFormatWithSampleRate: 24_000, channels: 1))
        }
        let input = audio.inputNode
        let format = input.outputFormat(forBus: 0)
        guard format.sampleRate > 0 else { throw MindError(errorDescription: "ما في مايكروفون") }
        listener.start(format, early: { @Sendable [weak self] sound in Task { @MainActor [weak self] in self?.maybeDone(sound) } }) { @Sendable [weak self] value in Task { @MainActor [weak self] in self?.level = value } }
        if tapped { input.removeTap(onBus: 0) }
        input.installTap(onBus: 0, bufferSize: 2048, format: format) { @Sendable [listener] buffer, _ in listener.take(buffer) }
        tapped = true
        audio.prepare()
        try audio.start()
        voice.stop() // a player left over from before the change would swallow the next words
        voice.play()
    }

    private func stopAudio() {
        if tapped { audio.inputNode.removeTap(onBus: 0); tapped = false }
        if voice.engine != nil { voice.stop() }
        audio.stop()
    }

    /// Headphones coming or going stop the sound engine, so it is started again. A real phone call puts this one on hold.
    private func watch() {
        guard watching.isEmpty else { return }
        let center = NotificationCenter.default
        watching = [
            center.addObserver(forName: .AVAudioEngineConfigurationChange, object: audio, queue: .main) { [weak self] _ in
                Task { @MainActor [weak self] in self?.restartAudio() }
            },
            center.addObserver(forName: AVAudioSession.interruptionNotification, object: nil, queue: .main) { [weak self] note in
                let kind = note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt
                Task { @MainActor [weak self] in
                    if kind == AVAudioSession.InterruptionType.began.rawValue { self?.hold() } else if UIApplication.shared.applicationState == .active { self?.resume() }
                }
            }]
    }

    private func restartAudio() {
        guard began != nil, heldAt == nil, !audio.isRunning else { return }
        stopAudio()
        do { try startAudio() } catch { work?.cancel(); fail("المايكروفون ما اشتغل: \(error.localizedDescription)") }
    }

    private func route() {
        guard state != .none else { return }
        try? AVAudioSession.sharedInstance().overrideOutputAudioPort(loud ? .speaker : .none)
    }

    private func speak(_ text: String) async {
        interrupted = false
        guard let sound = try? await Voice.shared.say(text.replacingOccurrences(of: "\n", with: ". ")), !Task.isCancelled else { return }
        state = .speaking
        queued = 0
        enqueue(sound)
        await drain()
        listener.reset()
    }

    var hears: Bool { state == .listening && !muted }

    /// Collects one utterance: starts when his voice rises above the room, ends after a short silence.
    final class Listener: @unchecked Sendable {
        private let lock = NSLock()
        private var converter: AVAudioConverter?
        private let format = AVAudioFormat(commonFormat: .pcmFormatFloat32, sampleRate: 16_000, channels: 1, interleaved: false)!
        private var cutter = Cutter()
        private var muted = false
        private var begun: [Float]?
        private var waiting: CheckedContinuation<[Float]?, Never>?
        private var show: ((Float) -> Void)?
        private var early: (([Float]) -> Void)?
        /// Nothing more was said since the early listen began.
        private var same = false
        var unchanged: Bool { lock.lock(); defer { lock.unlock() }; return same }

        func start(_ input: AVAudioFormat, early: @escaping @Sendable ([Float]) -> Void, show: @escaping @Sendable (Float) -> Void) {
            lock.lock(); defer { lock.unlock() }
            converter = AVAudioConverter(from: input, to: format)
            cutter = Cutter()
            self.show = show
            self.early = early
        }

        /// Since when nothing was heard while she waits for him. Nil when she is not waiting.
        private var still: Date?
        var quietSince: Date? { lock.lock(); defer { lock.unlock() }; return waiting == nil ? nil : cutter.hearing ? Date() : still }
        /// The silence has gone on long enough; whatever he has begun meanwhile is not thrown away.
        func giveUp() { lock.lock(); let busy = cutter.hearing; lock.unlock(); if !busy { finish(nil) } }

        /// While she speaks: does he talk over her? The phone takes her own voice out of the microphone; what is left of it is measured first.
        private var over: CutIn?, onCut: (() -> Void)?
        func watch(_ cut: @escaping @Sendable () -> Void) { lock.lock(); if over == nil { over = CutIn(); onCut = cut }; lock.unlock() }
        func unwatch() { lock.lock(); over = nil; onCut = nil; lock.unlock() }

        func next() async -> [Float]? {
            await withTaskCancellationHandler {
                await withCheckedContinuation { c in
                    lock.lock()
                    if Task.isCancelled { lock.unlock(); c.resume(returning: nil); return }
                    still = Date()
                    cutter.clear()
                    if let begun { _ = cutter.add(begun) } // the first words he said over her
                    begun = nil
                    same = false
                    waiting = c
                    lock.unlock()
                }
            } onCancel: { self.finish(nil) }
        }

        /// Everything he said until now, without waiting for the silence.
        func finishNow() {
            lock.lock(); let sound = waiting == nil ? nil : cutter.take(); lock.unlock()
            if let sound { finish(sound) }
        }
        func reset() { lock.lock(); cutter.clear(); begun = nil; lock.unlock() }
        func set(muted: Bool) { lock.lock(); self.muted = muted; cutter.clear(); lock.unlock() }
        func stop() { finish(nil) }
        private func finish(_ sound: [Float]?) {
            lock.lock(); let c = waiting; waiting = nil; lock.unlock()
            c?.resume(returning: sound)
        }

        func take(_ buffer: AVAudioPCMBuffer) {
            lock.lock()
            guard let converter, waiting != nil || over != nil, !muted,
                  let out = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: AVAudioFrameCount(Double(buffer.frameLength) * 16_000 / buffer.format.sampleRate) + 32) else { lock.unlock(); return }
            var given = false
            converter.convert(to: out, error: nil) { _, status in
                if given { status.pointee = .noDataNow; return nil }
                given = true; status.pointee = .haveData; return buffer
            }
            let heard = Array(UnsafeBufferPointer(start: out.floatChannelData![0], count: Int(out.frameLength)))
            if waiting == nil {
                var call: (() -> Void)?
                if var o = over { if let start = o.add(heard) { begun = start; call = onCut; over = nil; onCut = nil } else { over = o } }
                lock.unlock(); call?(); return
            }
            let done = cutter.add(heard)
            if cutter.hearing { still = Date() }
            let level = cutter.level, show = self.show, pause = cutter.pause, early = self.early
            if pause != nil { same = true } else if cutter.goesOn { same = false }
            lock.unlock()
            if done == nil, let pause { early?(pause) }
            show?(level)
            if let done { finish(done) }
        }
    }

    /// Talking over her, as a rule by itself. Her own echo comes first and sets the bar; only a clearly louder voice that lasts a third of a second counts.
    struct CutIn {
        private var rest: [Float] = [], kept: [Float] = [], echo: Float = 0, blocks = 0, run = 0
        private let block = 480 // 30 ms
        mutating func add(_ samples: [Float]) -> [Float]? {
            rest += samples
            while rest.count >= block {
                let b = Array(rest.prefix(block)); rest.removeFirst(block)
                let power = (b.reduce(0) { $0 + $1 * $1 } / Float(block)).squareRoot()
                kept += b; if kept.count > 14_400 { kept.removeFirst(kept.count - 14_400) } // the last nine tenths of a second
                blocks += 1
                let bar = max(0.022, echo * 2.8)
                if blocks > 14, power > bar { run += 1 } else { run = max(0, run - 2); echo = blocks <= 14 ? max(echo, power) : max(power, echo * 0.985) }
                if run >= 11 { return kept }
            }
            return nil
        }
    }

    /// The listening rule by itself, so it can be tested without a microphone.
    /// The noise of the place is the quietest it has been lately, so a fan or a street does not count as speech.
    struct Cutter {
        private(set) var level: Float = 0
        private var before: [Float] = [], sound: [Float] = [], rest: [Float] = [], recent: [Float] = []
        private var loudRun = 0, quietRun = 0, voiced = 0, speaking = false, room: Float = 0.004
        private let block = 480 // 30 ms
        var hearing: Bool { speaking }
        /// What was said, at the moment it has been quiet for a third of a second; and whether his voice came back after that.
        private(set) var pause: [Float]?, goesOn = false

        mutating func clear() { before = []; sound = []; rest = []; loudRun = 0; quietRun = 0; voiced = 0; speaking = false }

        mutating func take() -> [Float]? {
            let all = speaking ? sound : before
            clear()
            return all.count > 4_800 ? all : nil
        }

        mutating func add(_ samples: [Float]) -> [Float]? {
            pause = nil; goesOn = false
            rest += samples
            while rest.count >= block {
                let b = Array(rest.prefix(block)); rest.removeFirst(block)
                let power = (b.reduce(0) { $0 + $1 * $1 } / Float(block)).squareRoot()
                recent.append(power)
                if recent.count > 100 { recent.removeFirst() } // three seconds
                // While he speaks his own soft sounds are not the noise of the room, unless it goes on suspiciously long.
                if !speaking || sound.count > 16_000 * 8 { let sorted = recent.sorted(); room = sorted[sorted.count / 10] }
                level = min(1, max(0, power - room) * 12)
                let loud = power > max(0.009, room * 2.4)
                if speaking {
                    sound += b
                    if loud { voiced += 1; if quietRun >= 11 { goesOn = true }; quietRun = 0 } else { quietRun += 1; if quietRun == 11, voiced >= 8 { pause = sound } }
                    if quietRun >= (voiced < 40 ? 30 : 25) || sound.count > 16_000 * 25 { // 0.75 s without speech, a little more after only a word or two
                        let done = sound, enough = voiced >= 8
                        clear()
                        return enough ? done : nil // shorter than a quarter of a second of voice is a knock or a cough
                    }
                } else {
                    before += b
                    if before.count > 8_000 { before.removeFirst(before.count - 8_000) }
                    loudRun = loud ? loudRun + 1 : 0
                    if loudRun >= 4 { speaking = true; voiced = loudRun; sound = before; before = []; quietRun = 0 }
                }
            }
            return nil
        }
    }
}

struct CallView: View {
    @EnvironmentObject private var call: CallModel

    var body: some View {
        VStack(spacing: 18) {
            Spacer()
            Face().frame(width: 150, height: 150).clipShape(Circle())
                .overlay(Circle().stroke(Color.accentColor.opacity(call.hears ? 0.3 + Double(call.level) * 0.7 : 0.15), lineWidth: 4 + CGFloat(call.hears ? call.level * 10 : 0)))
                .accessibilityHidden(true)
            Text(Persona.name).font(.system(.largeTitle, design: .rounded).bold())
            Text(line).foregroundStyle(.secondary).multilineTextAlignment(.center)
            if let began = call.began { Text(began, style: .timer).font(.footnote.monospacedDigit()).foregroundStyle(.secondary) }
            if !call.heardText.isEmpty, call.state != .ringing { Text("«\(call.heardText)»").font(.footnote).foregroundStyle(.secondary).multilineTextAlignment(.center).lineLimit(3) }
            Spacer()
            if call.state == .listening, !call.muted {
                Button("خلصت") { call.finished() }.buttonStyle(.bordered).controlSize(.large)
            } else if call.state == .speaking || call.state == .thinking {
                Button("استني شوي") { call.interrupt() }.buttonStyle(.bordered).controlSize(.large)
            }
            HStack(spacing: 44) {
                if call.state == .ringing {
                    round("phone.down.fill", .red, "ارفض") { call.hangUp() }
                    round("phone.fill", .green, "رد") { call.answer() }
                } else {
                    round(call.muted ? "mic.slash.fill" : "mic.fill", call.muted ? .orange : .gray, call.muted ? "افتح المايك" : "سكّر المايك") { call.muted.toggle() }
                    round("phone.down.fill", .red, "سكّر") { call.hangUp() }
                    round(call.loud ? "speaker.wave.3.fill" : "speaker.fill", call.loud ? Color.accentColor : .gray, "السماعة") { call.loud.toggle() }
                }
            }.padding(.bottom, 40)
        }
        .padding().frame(maxWidth: .infinity, maxHeight: .infinity)
        .background { Backdrop(name: "call", dim: 0.25) }
        .environment(\.colorScheme, .dark)
        .environment(\.layoutDirection, .rightToLeft)
        .interactiveDismissDisabled()
    }

    private var line: String {
        switch call.state {
        case .ringing: return "بتتصل فيك…"
        case .opening: return "عم يتصل…"
        case .listening: return call.muted ? "المايك مسكّر" : "سامعتك"
        case .thinking: return "…"
        case .speaking: return "بتحكي"
        case .held: return "المكالمة معلّقة"
        case .failed(let why): return why
        case .none: return ""
        }
    }

    private func round(_ icon: String, _ color: Color, _ label: String, _ action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Image(systemName: icon).font(.title2).foregroundStyle(.white).frame(width: 68, height: 68).background(color, in: Circle())
        }.accessibilityLabel(label)
    }

    private struct Face: View {
        var body: some View {
            if let url = Persona.face, let image = UIImage(contentsOfFile: url.path) {
                Image(uiImage: image).resizable().scaledToFill()
            } else { Circle().fill(.quaternary) }
        }
    }
}
