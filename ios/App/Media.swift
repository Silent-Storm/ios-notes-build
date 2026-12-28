import AVFoundation
import Photos
import UIKit

/// Pictures and recordings of both. They sit inside the app, behind its lock; sharing a file out is his choice, one at a time.
enum Media {
    static let folder: URL = {
        var url = URL.applicationSupportDirectory.appending(path: "Media", directoryHint: .isDirectory)
        try? FileManager.default.createDirectory(at: url, withIntermediateDirectories: true, attributes: [.protectionKey: FileProtectionType.completeUntilFirstUserAuthentication])
        moveIn(from: URL.documentsDirectory.appending(path: "صور وتسجيلات \(Persona.name)", directoryHint: .isDirectory), to: url)
        var values = URLResourceValues()
        values.isExcludedFromBackup = true
        try? url.setResourceValues(values)
        return url
    }()

    /// Until 0.4.1 they lay in the Files app, open to anyone holding the phone. Each one is moved by itself; what cannot be moved stays where it was.
    static func moveIn(from old: URL, to new: URL) {
        let files = FileManager.default
        guard let names = try? files.contentsOfDirectory(atPath: old.path) else { return }
        for name in names where !name.hasPrefix(".") {
            let target = new.appending(path: name)
            if !files.fileExists(atPath: target.path) { try? files.moveItem(at: old.appending(path: name), to: target) }
        }
        if ((try? files.contentsOfDirectory(atPath: old.path)) ?? ["?"]).allSatisfy({ $0.hasPrefix(".") }) { try? files.removeItem(at: old) }
    }

    static func url(_ name: String) -> URL { folder.appending(path: name) }

    static func newName(_ kind: String, _ type: String) -> String {
        let f = DateFormatter()
        f.locale = Locale(identifier: "en_US_POSIX")
        f.dateFormat = "yyyy-MM-dd-HHmmss"
        return "\(kind)-\(f.string(from: Date()))-\(Int.random(in: 100...999)).\(type)"
    }

    /// Writes 24 kHz sound as a small m4a file.
    static func save(sound: [Float]) throws -> String {
        let name = newName("voice", "m4a")
        let settings: [String: Any] = [AVFormatIDKey: kAudioFormatMPEG4AAC, AVSampleRateKey: 24_000, AVNumberOfChannelsKey: 1, AVEncoderBitRateKey: 48_000]
        let file = try AVAudioFile(forWriting: url(name), settings: settings, commonFormat: .pcmFormatFloat32, interleaved: false)
        guard let buffer = Speaker.buffer(sound) else { throw MindError(errorDescription: "صوت فاضي") }
        try file.write(from: buffer)
        return name
    }

    /// A picture of his, made small enough to keep and to look at.
    static func save(his picture: UIImage) throws -> String {
        let most: CGFloat = 1600, k = min(1, most / max(picture.size.width, picture.size.height, 1))
        let size = CGSize(width: (picture.size.width * k).rounded(), height: (picture.size.height * k).rounded())
        let format = UIGraphicsImageRendererFormat(); format.scale = 1
        return try save(picture: UIGraphicsImageRenderer(size: size, format: format).image { _ in picture.draw(in: CGRect(origin: .zero, size: size)) })
    }

    /// The outline of a recording, for drawing it: a few dozen heights between 0 and 1.
    static func outline(_ name: String, bars: Int = 34) -> [Float] {
        guard let file = try? AVAudioFile(forReading: url(name)), file.length > 0, let buffer = AVAudioPCMBuffer(pcmFormat: file.processingFormat, frameCapacity: AVAudioFrameCount(file.length)),
              (try? file.read(into: buffer)) != nil, let sound = buffer.floatChannelData?[0] else { return [] }
        let n = Int(buffer.frameLength), step = max(1, n / bars)
        var out = (0..<bars).map { b -> Float in
            var top: Float = 0; var i = b * step
            while i < min(n, (b + 1) * step) { top = max(top, abs(sound[i])); i += 16 }
            return top
        }
        let most = max(out.max() ?? 1, 0.01)
        for i in out.indices { out[i] = max(0.08, out[i] / most) }
        return out
    }

    static func save(picture: UIImage) throws -> String {
        guard let data = picture.jpegData(compressionQuality: 0.93) else { throw MindError(errorDescription: "صورة فاضية") }
        let name = newName("photo", "jpg")
        try data.write(to: url(name), options: .atomic)
        return name
    }

    static func saveToPhotos(_ name: String) async throws {
        guard await PHPhotoLibrary.requestAuthorization(for: .addOnly) != .denied else {
            throw MindError(errorDescription: "اسمح للتطبيق يضيف صور من إعدادات الآيفون.")
        }
        try await PHPhotoLibrary.shared().performChanges {
            PHAssetChangeRequest.creationRequestForAssetFromImage(atFileURL: url(name))
        }
    }

    /// Files whose message was deleted.
    @MainActor static func tidy() {
        guard let rows = try? Mind.shared.call("files")["files"] as? [JSON] else { return }
        let keep = Set(rows.compactMap { $0["file"] as? String })
        for name in (try? FileManager.default.contentsOfDirectory(atPath: folder.path)) ?? [] where !keep.contains(name) {
            try? FileManager.default.removeItem(at: url(name))
        }
    }
}

/// Plays one recording at a time.
@MainActor
final class Speaker: NSObject, ObservableObject, AVAudioPlayerDelegate {
    static let shared = Speaker()
    @Published private(set) var playing: String?
    @Published private(set) var progress = 0.0
    @Published var fast = UserDefaults.standard.bool(forKey: "voice.fast") { didSet { UserDefaults.standard.set(fast, forKey: "voice.fast"); player?.rate = fast ? 1.5 : 1 } }
    private var player: AVAudioPlayer?
    private var clock: Timer?

    nonisolated static func buffer(_ sound: [Float]) -> AVAudioPCMBuffer? {
        guard !sound.isEmpty, let format = AVAudioFormat(standardFormatWithSampleRate: 24_000, channels: 1),
              let buffer = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: AVAudioFrameCount(sound.count)) else { return nil }
        buffer.frameLength = AVAudioFrameCount(sound.count)
        sound.withUnsafeBufferPointer { buffer.floatChannelData![0].update(from: $0.baseAddress!, count: sound.count) }
        return buffer
    }

    func toggle(_ name: String) {
        if playing == name { stop(); return }
        stop()
        do {
            try AVAudioSession.sharedInstance().setCategory(.playback, mode: .spokenAudio)
            try AVAudioSession.sharedInstance().setActive(true)
            let p = try AVAudioPlayer(contentsOf: Media.url(name))
            p.delegate = self
            p.enableRate = true
            p.rate = fast ? 1.5 : 1
            p.play()
            player = p
            playing = name
            clock = Timer.scheduledTimer(withTimeInterval: 0.05, repeats: true) { [weak self] _ in
                Task { @MainActor [weak self] in if let p = self?.player, p.duration > 0 { self?.progress = p.currentTime / p.duration } }
            }
        } catch { playing = nil }
    }

    /// He dragged along the recording.
    func jump(_ name: String, to part: Double) {
        if playing != name { toggle(name) }
        guard let p = player else { return }
        p.currentTime = max(0, min(0.99, part)) * p.duration
        progress = part
    }

    func stop() {
        clock?.invalidate(); clock = nil
        player?.stop(); player = nil
        playing = nil
        progress = 0
        try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
    }

    nonisolated func audioPlayerDidFinishPlaying(_ player: AVAudioPlayer, successfully flag: Bool) { Task { @MainActor in self.stop() } }
}

/// Records what he says while he holds the button.
@MainActor
final class Recorder: ObservableObject {
    static let shared = Recorder()
    @Published private(set) var began: Date?
    @Published private(set) var level: Float = 0
    private var recorder: AVAudioRecorder?
    private var clock: Timer?
    private var name = ""

    func start() async -> Bool {
        guard began == nil else { return false }
        guard await AVAudioApplication.requestRecordPermission() else { ChatModel.shared.hint = Hint(text: "بدنا إذن المايكروفون من إعدادات الآيفون.", fix: .phone); return false }
        Speaker.shared.stop()
        do {
            try AVAudioSession.sharedInstance().setCategory(.playAndRecord, mode: .default, options: [.allowBluetooth, .defaultToSpeaker])
            try AVAudioSession.sharedInstance().setActive(true)
            name = Media.newName("mine", "m4a")
            let r = try AVAudioRecorder(url: Media.url(name), settings: [AVFormatIDKey: kAudioFormatMPEG4AAC, AVSampleRateKey: 24_000, AVNumberOfChannelsKey: 1, AVEncoderBitRateKey: 48_000])
            r.isMeteringEnabled = true
            guard r.record() else { return false }
            recorder = r; began = Date()
            UIImpactFeedbackGenerator(style: .light).impactOccurred()
            clock = Timer.scheduledTimer(withTimeInterval: 0.08, repeats: true) { [weak self] _ in
                Task { @MainActor [weak self] in guard let r = self?.recorder else { return }; r.updateMeters(); self?.level = max(0, min(1, (r.averagePower(forChannel: 0) + 45) / 45)) }
            }
            return true
        } catch { ChatModel.shared.problem = "ما قدرت أسجّل: \(error.localizedDescription)"; return false }
    }

    /// The file and its length, or nil when it was thrown away or too short to say anything.
    func stop(keep: Bool) -> (file: String, seconds: Double)? {
        guard let r = recorder, let since = began else { return nil }
        let seconds = Date().timeIntervalSince(since)
        r.stop(); recorder = nil; began = nil; level = 0
        clock?.invalidate(); clock = nil
        try? AVAudioSession.sharedInstance().setActive(false, options: .notifyOthersOnDeactivation)
        guard keep, seconds >= 0.8 else { try? FileManager.default.removeItem(at: Media.url(name)); return nil }
        return (name, seconds)
    }

    /// The recording as the ears want it: 16 kHz, one channel.
    nonisolated static func sound(_ name: String) -> [Float] {
        guard let file = try? AVAudioFile(forReading: Media.url(name)), file.length > 0,
              let all = AVAudioPCMBuffer(pcmFormat: file.processingFormat, frameCapacity: AVAudioFrameCount(file.length)), (try? file.read(into: all)) != nil,
              let want = AVAudioFormat(commonFormat: .pcmFormatFloat32, sampleRate: 16_000, channels: 1, interleaved: false), let turn = AVAudioConverter(from: file.processingFormat, to: want),
              let out = AVAudioPCMBuffer(pcmFormat: want, frameCapacity: AVAudioFrameCount(Double(all.frameLength) * 16_000 / file.processingFormat.sampleRate) + 1024) else { return [] }
        var given = false
        turn.convert(to: out, error: nil) { _, status in
            if given { status.pointee = .endOfStream; return nil }
            given = true; status.pointee = .haveData; return all
        }
        return Array(UnsafeBufferPointer(start: out.floatChannelData![0], count: Int(out.frameLength)))
    }
}
