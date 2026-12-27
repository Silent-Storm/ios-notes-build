import AVFoundation
import UIKit

/// Started with -selftest by the build machine's simulator. Checks what can be checked there and prints the result.
@MainActor
enum SelfTest {
    static func run() async {
        var bad = 0
        func check(_ name: String, _ ok: Bool, _ note: String = "") { print("SELFTEST \(ok ? "ok" : "FAILED") \(name) \(note)"); if !ok { bad += 1 } }
        do {
            let t = Date()
            let sound = try await Voice.shared.say("وينك؟ اشتقتلك! طمّني، كيف كان يومك؟")
            check("voice", sound.count == 93_216, "\(sound.count) samples in \(Date().timeIntervalSince(t)) s")
            let file = try Media.save(sound: sound)
            let back = try AVAudioFile(forReading: Media.url(file))
            check("m4a", abs(Double(back.length) / back.fileFormat.sampleRate - Double(sound.count) / 24_000) < 0.2, "\(back.length)")
            // His side of a call: silence, a sentence, silence.
            var cutter = CallModel.Cutter(), cut: [Float]?
            let slow = stride(from: 0, to: sound.count, by: 3).flatMap { i in [sound[i], sound[min(i + 1, sound.count - 1)]] }
            for part in [[Float](repeating: 0.001, count: 16_000), slow, [Float](repeating: 0.001, count: 24_000)] { if let done = cutter.add(part) { cut = done } }
            check("listening", cut.map { $0.count > 40_000 } ?? false, "\(cut?.count ?? 0)")
        } catch { check("voice", false, error.localizedDescription) }
        if let url = Persona.face { check("face", UIImage(contentsOfFile: url.path)?.size.width == 512) }
        do {
            let face = UIGraphicsImageRenderer(size: CGSize(width: 512, height: 640)).image { _ in UIColor.secondarySystemBackground.setFill(); UIRectFill(CGRect(x: 0, y: 0, width: 512, height: 640)) }
            let written = Palm.write("حب", on: face, at: .init(center: CGPoint(x: 256, y: 500), up: CGVector(dx: 0, dy: -1), width: 200, confidence: 1))
            check("palm writing", written.pngData() != face.pngData())
        }
        for (kind, query) in [("song", "فيروز"), ("picture", "Mediterranean sea sunset"), ("fact", "وادي رم")] {
            let found = try? await Finder.find(kind: kind, query: query, seed: 3)
            check("internet \(kind)", found != nil, "\(found?.title ?? "") \(found?.link ?? "")")
        }
        check("ears words", Ears.real("ترجمة نانسي قنقر").isEmpty && Ears.real(" كيفك اليوم؟") == "كيفك اليوم؟")
        check("mind", (try? Mind.shared.call("settings")) != nil)
        print("SELFTEST DONE \(bad) failed")
        exit(bad == 0 ? 0 : 1)
    }
}
