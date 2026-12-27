import AVFoundation
import Photos
import UIKit

/// Her recordings and pictures. They sit in Documents, so he also finds them in the Files app under this app's name.
enum Media {
    static let folder: URL = {
        var url = URL.documentsDirectory.appending(path: "صور وتسجيلات \(Persona.name)", directoryHint: .isDirectory)
        try? FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        var values = URLResourceValues()
        values.isExcludedFromBackup = true
        try? url.setResourceValues(values)
        return url
    }()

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
            p.play()
            player = p
            playing = name
            clock = Timer.scheduledTimer(withTimeInterval: 0.05, repeats: true) { [weak self] _ in
                Task { @MainActor [weak self] in if let p = self?.player, p.duration > 0 { self?.progress = p.currentTime / p.duration } }
            }
        } catch { playing = nil }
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
