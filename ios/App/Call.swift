import AVFoundation
import SwiftUI
import UIKit

/// A spoken conversation inside the app: he talks, she listens until he stops, thinks and answers aloud.
@MainActor
final class CallModel: ObservableObject {
    enum State: Equatable { case none, ringing, opening, listening, thinking, speaking, failed(String) }
    static let shared = CallModel()

    @Published private(set) var state: State = .none
    @Published private(set) var level: Float = 0
    @Published private(set) var began: Date?
    @Published var loud = true { didSet { route() } }
    @Published var muted = false { didSet { listener.set(muted: muted) } }

    private let audio = AVAudioEngine()
    private let voice = AVAudioPlayerNode()
    private let listener = Listener()
    private var work: Task<Void, Never>?
    private var tapped = false
    private var watching: [NSObjectProtocol] = []

    func ring() {
        guard state == .none else { return }
        guard PartsStore.shared.ready("calls") else { return }
        state = .ringing
        UINotificationFeedbackGenerator().notificationOccurred(.success)
    }

    func dial() {
        guard PartsStore.shared.ready("calls") else {
            ChatModel.shared.problem = "للمكالمات لازم تنزّل ملف (0.6 جيجا) مرة وحدة: الإعدادات، بعدين «الصور والمكالمات»."
            return
        }
        answer()
    }

    func answer() {
        guard work == nil else { return }
        state = .opening
        work = Task { [weak self] in await self?.run() }
    }

    func hangUp() {
        guard state != .none else { return }
        work?.cancel(); work = nil
        listener.stop()
        stopAudio()
        watching.forEach { NotificationCenter.default.removeObserver($0) }
        watching = []
        UIApplication.shared.isIdleTimerDisabled = false
        try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
        ChatModel.shared.callEnds(seconds: began.map { max(1, Int(Date().timeIntervalSince($0))) } ?? 0)
        Task { await Ears.shared.close() }
        began = nil
        muted = false
        state = .none
    }

    private func fail(_ why: String) { state = .failed(why) }

    private func run() async {
        guard await AVAudioApplication.requestRecordPermission() else { fail("اسمح للمايكروفون من إعدادات الآيفون."); return }
        for _ in 0..<150 where ChatModel.shared.phase == .opening { try? await Task.sleep(for: .seconds(1)) } // she may still be waking up
        guard !Task.isCancelled else { return }
        guard await ChatModel.shared.callStarts() else { fail("مشغولة هسا. جرّب بعد شوي."); return }
        guard await Ears.shared.open(PartsStore.files.first { $0.key == "ears" }!.url) else { fail("ملف المكالمات خربان. احذفه من الإعدادات ونزّله من جديد."); return }
        guard !Task.isCancelled else { return }
        do { try startAudio(); watch() } catch { fail("المايكروفون ما اشتغل: \(error.localizedDescription)"); return }
        guard !Task.isCancelled else { return }
        began = Date()
        UIApplication.shared.isIdleTimerDisabled = true // a dark screen would end the call
        state = .thinking
        if let hello = await ChatModel.shared.callGreeting() { await speak(hello) }
        while !Task.isCancelled {
            state = .listening
            guard let sound = await listener.next(), !Task.isCancelled else { continue }
            state = .thinking
            let words = await Ears.shared.hear(sound)
            guard !Task.isCancelled else { return }
            guard !words.isEmpty else { continue }
            if let reply = await ChatModel.shared.callAnswer(to: words), !Task.isCancelled { await speak(reply) }
        }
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
        listener.start(format) { @Sendable [weak self] value in Task { @MainActor [weak self] in self?.level = value } }
        if tapped { input.removeTap(onBus: 0) }
        input.installTap(onBus: 0, bufferSize: 2048, format: format) { @Sendable [listener] buffer, _ in listener.take(buffer) }
        tapped = true
        audio.prepare()
        try audio.start()
    }

    private func stopAudio() {
        if tapped { audio.inputNode.removeTap(onBus: 0); tapped = false }
        if audio.isRunning { voice.stop(); audio.stop() }
    }

    /// Headphones coming or going stop the sound engine, so it is started again. A real phone call ends this one.
    private func watch() {
        let center = NotificationCenter.default
        watching = [
            center.addObserver(forName: .AVAudioEngineConfigurationChange, object: audio, queue: .main) { [weak self] _ in
                Task { @MainActor [weak self] in self?.restartAudio() }
            },
            center.addObserver(forName: AVAudioSession.interruptionNotification, object: nil, queue: .main) { [weak self] note in
                guard note.userInfo?[AVAudioSessionInterruptionTypeKey] as? UInt == AVAudioSession.InterruptionType.began.rawValue else { return }
                Task { @MainActor [weak self] in self?.hangUp() }
            }]
    }

    private func restartAudio() {
        guard began != nil, !audio.isRunning else { return }
        stopAudio()
        do { try startAudio() } catch { work?.cancel(); fail("المايكروفون ما اشتغل: \(error.localizedDescription)") }
    }

    private func route() {
        guard state != .none else { return }
        try? AVAudioSession.sharedInstance().overrideOutputAudioPort(loud ? .speaker : .none)
    }

    private func speak(_ text: String) async {
        guard let sound = try? await Voice.shared.say(text.replacingOccurrences(of: "\n", with: ". ")), let buffer = Speaker.buffer(sound), !Task.isCancelled else { return }
        if !audio.isRunning { restartAudio() }
        guard audio.isRunning else { return }
        state = .speaking
        voice.play()
        // Waiting by the clock instead of the player's callback, which never comes when the call is cut.
        voice.scheduleBuffer(buffer, completionHandler: nil)
        try? await Task.sleep(for: .seconds(Double(sound.count) / 24_000 + 0.25))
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
        private var waiting: CheckedContinuation<[Float]?, Never>?
        private var show: ((Float) -> Void)?

        func start(_ input: AVAudioFormat, show: @escaping @Sendable (Float) -> Void) {
            lock.lock(); defer { lock.unlock() }
            converter = AVAudioConverter(from: input, to: format)
            cutter = Cutter()
            self.show = show
        }

        func next() async -> [Float]? {
            await withTaskCancellationHandler {
                await withCheckedContinuation { c in
                    lock.lock()
                    if Task.isCancelled { lock.unlock(); c.resume(returning: nil); return }
                    cutter.clear()
                    waiting = c
                    lock.unlock()
                }
            } onCancel: { self.finish(nil) }
        }

        func reset() { lock.lock(); cutter.clear(); lock.unlock() }
        func set(muted: Bool) { lock.lock(); self.muted = muted; cutter.clear(); lock.unlock() }
        func stop() { finish(nil) }
        private func finish(_ sound: [Float]?) {
            lock.lock(); let c = waiting; waiting = nil; lock.unlock()
            c?.resume(returning: sound)
        }

        func take(_ buffer: AVAudioPCMBuffer) {
            lock.lock()
            guard let converter, waiting != nil, !muted,
                  let out = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: AVAudioFrameCount(Double(buffer.frameLength) * 16_000 / buffer.format.sampleRate) + 32) else { lock.unlock(); return }
            var given = false
            converter.convert(to: out, error: nil) { _, status in
                if given { status.pointee = .noDataNow; return nil }
                given = true; status.pointee = .haveData; return buffer
            }
            let done = cutter.add(Array(UnsafeBufferPointer(start: out.floatChannelData![0], count: Int(out.frameLength))))
            let level = cutter.level, show = self.show
            lock.unlock()
            show?(level)
            if let done { finish(done) }
        }
    }

    /// The listening rule by itself, so it can be tested without a microphone.
    struct Cutter {
        private(set) var level: Float = 0
        private var room: Float = 0.004, before: [Float] = [], sound: [Float] = [], rest: [Float] = []
        private var loudRun = 0, quietRun = 0, speaking = false
        private let block = 480 // 30 ms

        mutating func clear() { before = []; sound = []; rest = []; loudRun = 0; quietRun = 0; speaking = false }

        mutating func add(_ samples: [Float]) -> [Float]? {
            rest += samples
            while rest.count >= block {
                let b = Array(rest.prefix(block)); rest.removeFirst(block)
                let power = (b.reduce(0) { $0 + $1 * $1 } / Float(block)).squareRoot()
                level = min(1, power * 12)
                let loud = power > max(0.012, room * 3)
                if speaking {
                    sound += b
                    quietRun = loud ? 0 : quietRun + 1
                    if quietRun >= 27 || sound.count > 16_000 * 25 { // 0.8 s of silence
                        let done = sound
                        clear()
                        return done.count > 16_000 * 6 / 5 ? done : nil // shorter than 0.4 s of voice is a knock or a cough
                    }
                } else {
                    if !loud { room = room * 0.95 + power * 0.05 }
                    before += b
                    if before.count > 8_000 { before.removeFirst(before.count - 8_000) }
                    loudRun = loud ? loudRun + 1 : 0
                    if loudRun >= 5 { speaking = true; sound = before; before = []; quietRun = 0 }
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
            Text(Persona.name).font(.largeTitle.bold())
            Text(line).foregroundStyle(.secondary).multilineTextAlignment(.center)
            if let began = call.began { Text(began, style: .timer).font(.footnote.monospacedDigit()).foregroundStyle(.secondary) }
            Spacer()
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
        .background(Color(.systemBackground))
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
