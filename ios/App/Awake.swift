import AVFoundation
import LocalAuthentication
import SwiftUI
import UIKit

/// Keeps the app awake after he leaves it, when he switched that on: a silent sound holds it open, and now and then she may write.
/// Off by default. It stops by itself when the battery is low or the phone is hot, and iOS may end it at any time.
@MainActor
final class Awake {
    static let shared = Awake()
    private var player: AVAudioPlayer?
    private var work: Task<Void, Never>?
    private let quiet = Engine()

    static var wanted: Bool { UserDefaults.standard.bool(forKey: "awake") }
    private var allowed: Bool {
        let p = ProcessInfo.processInfo
        return Self.wanted && (Device.battery ?? 100) >= 30 && !p.isLowPowerModeEnabled && p.thermalState != .serious && p.thermalState != .critical
    }

    /// She will be able to finish her answer after he has left.
    var possible: Bool { allowed }
    var working: Bool { work != nil }
    private var hurry = false
    func soon() { hurry = true }

    func start(_ file: URL) {
        guard work == nil, allowed, let sound = Self.silence() else { return }
        do {
            try AVAudioSession.sharedInstance().setCategory(.playback, mode: .default, options: [.mixWithOthers])
            try AVAudioSession.sharedInstance().setActive(true)
            player = try AVAudioPlayer(data: sound)
            player?.numberOfLoops = -1
            guard player?.play() == true else { player = nil; return }
        } catch { player = nil; return }
        work = Task { [weak self] in
            await ChatModel.shared.rest() // the graphics memory is given back; writing here uses the ordinary chip
            var first = true
            while let self, !Task.isCancelled {
                // Whether she writes then depends on what is on her mind, not on the minute. An answer he sent from a notification is read at once.
                for _ in 0..<(first ? 1 : 48) { do { try await Task.sleep(for: .seconds(5)) } catch { return }; if self.hurry { break } }
                first = false; self.hurry = false
                guard self.allowed else { self.stop(); return }
                await ChatModel.shared.moment(self.quiet, file)
            }
        }
    }

    func stop() {
        guard work != nil || player != nil else { return }
        work?.cancel(); work = nil
        quiet.cancel()
        player?.stop(); player = nil
        try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
    }

    /// Two seconds of nothing, as a small wav.
    private static func silence() -> Data? {
        let count: UInt32 = 16_000
        var d = Data("RIFF".utf8)
        func put<T: FixedWidthInteger>(_ v: T) { withUnsafeBytes(of: v.littleEndian) { d.append(contentsOf: $0) } }
        put(UInt32(36) + count * 2); d.append(contentsOf: "WAVEfmt ".utf8); put(UInt32(16)); put(UInt16(1)); put(UInt16(1)); put(UInt32(8000)); put(UInt32(16_000)); put(UInt16(2)); put(UInt16(16))
        d.append(contentsOf: "data".utf8); put(count * 2); d.append(Data(count: Int(count) * 2))
        return d
    }
}

/// The door: his face, or the phone's code. The talk is covered as soon as he leaves.
@MainActor
final class Lock: ObservableObject {
    static let shared = Lock()
    @Published private(set) var closed = Lock.wanted
    @Published private(set) var problem: String?
    private var asking = false

    static var wanted: Bool { UserDefaults.standard.object(forKey: "lock") as? Bool ?? true }

    /// Minutes away from the app before it locks again. 0 locks at once; one minute unless he chose otherwise.
    static var patience: Int { UserDefaults.standard.object(forKey: "lock.minutes") as? Int ?? 1 }
    private var left: Date?

    func close() {
        guard Self.wanted else { return }
        if Self.patience == 0 { closed = true } else { left = Date() }
    }

    func shut() { if Self.wanted { closed = true } }
    func back() {
        if let left, Self.wanted, Date().timeIntervalSince(left) > Double(Self.patience) * 60 { closed = true }
        left = nil
    }

    func open() async {
        guard closed, !asking else { return }
        guard Self.wanted else { closed = false; return }
        asking = true
        defer { asking = false }
        let context = LAContext()
        var error: NSError?
        guard context.canEvaluatePolicy(.deviceOwnerAuthentication, error: &error) else { closed = false; return } // a phone without any code has no lock to use
        do { if try await context.evaluatePolicy(.deviceOwnerAuthentication, localizedReason: "لتفتح محادثتكم") { closed = false; problem = nil; ChatModel.shared.itsHim() } } catch { problem = "ما انفتح. جرّب مرة ثانية." }
    }
}

struct LockView: View {
    @EnvironmentObject private var lock: Lock
    var body: some View {
        VStack(spacing: 16) {
            Spacer()
            Text(Persona.name).font(.system(.largeTitle, design: .rounded).bold()).foregroundStyle(.white)
            if lock.closed || Demo.page == "lock" { Button("افتح") { Task { await lock.open() } }.buttonStyle(.borderedProminent).controlSize(.large).tint(Look.mine) }
            if let problem = lock.problem { Text(problem).font(.footnote).foregroundStyle(.white.opacity(0.8)) }
            Spacer(); Spacer()
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .background { Backdrop(name: "lock") }
        .environment(\.colorScheme, .dark)
    }
}
