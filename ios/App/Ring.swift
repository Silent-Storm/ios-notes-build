import AVFoundation
import CallKit
import UIKit

/// The sound of her call, made here: no sound file of anyone else is needed.
@MainActor
final class Ring {
    static let shared = Ring()
    nonisolated static let file = "ring.wav"
    private var player: AVAudioPlayer?
    private var shake: Timer?

    /// iOS looks for notification sounds in Library/Sounds.
    nonisolated static func prepare() {
        let folder = URL.libraryDirectory.appending(path: "Sounds", directoryHint: .isDirectory), target = folder.appending(path: file)
        guard !FileManager.default.fileExists(atPath: target.path) else { return }
        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        try? wav(incoming(seconds: 28)).write(to: target, options: .atomic)
    }

    /// A soft rising figure, twice, then a rest.
    nonisolated static func incoming(seconds: Double) -> [Float] {
        let rate = 22_050.0, notes: [(Double, Double)] = [(0, 659.26), (0.16, 830.61), (0.32, 987.77), (0.64, 659.26), (0.80, 830.61), (0.96, 1318.51)]
        return (0..<Int(seconds * rate)).map { i in
            let t = (Double(i) / rate).truncatingRemainder(dividingBy: 2.8)
            var v = 0.0
            for (start, f) in notes where t >= start && t < start + 1.1 {
                let x = t - start, fade = exp(-3.6 * x) * min(1, x * 160)
                v += fade * (sin(2 * .pi * f * x) + 0.35 * sin(4 * .pi * f * x) + 0.12 * sin(6 * .pi * f * x))
            }
            return Float(max(-1, min(1, v * 0.34)))
        }
    }

    /// What he hears while hers rings.
    nonisolated static func outgoing() -> [Float] {
        (0..<Int(4 * 22_050)).map { i in
            let t = Double(i) / 22_050
            guard t < 1 else { return 0 }
            return Float(0.10 * sin(2 * .pi * 425 * t) * min(1, min(t, 1 - t) * 60))
        }
    }

    nonisolated static func wav(_ sound: [Float]) -> Data {
        var d = Data("RIFF".utf8)
        func put<T: FixedWidthInteger>(_ v: T) { withUnsafeBytes(of: v.littleEndian) { d.append(contentsOf: $0) } }
        let bytes = UInt32(sound.count * 2)
        put(UInt32(36) + bytes); d.append(contentsOf: "WAVEfmt ".utf8); put(UInt32(16)); put(UInt16(1)); put(UInt16(1)); put(UInt32(22_050)); put(UInt32(44_100)); put(UInt16(2)); put(UInt16(16))
        d.append(contentsOf: "data".utf8); put(bytes)
        for v in sound { put(Int16(max(-1, min(1, v)) * 32_000)) }
        return d
    }

    func start(hers: Bool) {
        stop()
        try? AVAudioSession.sharedInstance().setCategory(hers ? .soloAmbient : .playback) // the side switch of the phone silences her ring like any other
        try? AVAudioSession.sharedInstance().setActive(true)
        player = try? AVAudioPlayer(data: Self.wav(hers ? Self.incoming(seconds: 2.8) : Self.outgoing()))
        player?.numberOfLoops = -1
        player?.play()
        guard hers else { return }
        AudioServicesPlaySystemSound(kSystemSoundID_Vibrate)
        shake = Timer.scheduledTimer(withTimeInterval: 2.8, repeats: true) { _ in AudioServicesPlaySystemSound(kSystemSoundID_Vibrate) }
    }

    func stop() {
        shake?.invalidate(); shake = nil
        player?.stop(); player = nil
    }
}

/// While she stays awake in the background her call can ring over the whole screen, like any other. He switches it on himself.
/// It is only the bell: when he answers, iOS opens the app and the call itself happens there.
@MainActor
final class BigRing: NSObject, CXProviderDelegate {
    static let shared = BigRing()
    static var wanted: Bool { UserDefaults.standard.bool(forKey: "bigring") }
    private var provider: CXProvider?
    private var current: UUID?
    private var giveUp: Task<Void, Never>?

    /// False when iOS did not allow it; then an ordinary notification rings.
    func ring() async -> Bool {
        guard Self.wanted, current == nil else { return false }
        if provider == nil {
            let c = CXProviderConfiguration()
            c.supportsVideo = true // a video call is answered inside the app, so iOS brings it to the front
            c.maximumCallsPerCallGroup = 1
            c.maximumCallGroups = 1
            c.supportedHandleTypes = [.generic]
            c.ringtoneSound = Ring.file
            c.includesCallsInRecents = false
            let p = CXProvider(configuration: c)
            p.setDelegate(self, queue: .main)
            provider = p
        }
        let id = UUID(), update = CXCallUpdate()
        update.remoteHandle = CXHandle(type: .generic, value: Persona.name)
        update.localizedCallerName = Persona.name
        update.hasVideo = true
        let ok: Bool = await withCheckedContinuation { done in provider?.reportNewIncomingCall(with: id, update: update) { error in done.resume(returning: error == nil) } }
        guard ok else { return false }
        current = id
        giveUp = Task { [weak self] in
            try? await Task.sleep(for: .seconds(35))
            guard !Task.isCancelled else { return }
            self?.finish(.unanswered)
            ChatModel.shared.missedCall(logged: false)
        }
        return true
    }

    private func finish(_ why: CXCallEndedReason) {
        giveUp?.cancel(); giveUp = nil
        if let current { provider?.reportCall(with: current, endedAt: nil, reason: why) }
        current = nil
    }

    nonisolated func providerDidReset(_ provider: CXProvider) { Task { @MainActor in self.current = nil } }

    nonisolated func provider(_ provider: CXProvider, perform action: CXAnswerCallAction) {
        action.fulfill()
        Task { @MainActor in
            self.giveUp?.cancel()
            for _ in 0..<60 where UIApplication.shared.applicationState != .active { try? await Task.sleep(for: .milliseconds(500)) }
            self.finish(.remoteEnded)
            guard UIApplication.shared.applicationState == .active else { return }
            try? await Task.sleep(for: .milliseconds(600)) // the sound goes from the system back to the app
            CallModel.shared.answer()
        }
    }

    nonisolated func provider(_ provider: CXProvider, perform action: CXEndCallAction) {
        action.fulfill()
        Task { @MainActor in self.giveUp?.cancel(); self.current = nil }
    }
}
