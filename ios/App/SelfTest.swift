import AVFoundation
import UIKit

/// Started with -selftest by the build machine's simulator. Checks what can be checked there and prints the result.
@MainActor
enum SelfTest {
    static func run() async {
        var bad = 0
        Stand.ready()
        func check(_ name: String, _ ok: Bool, _ note: String = "") { print("SELFTEST \(ok ? "ok" : "FAILED") \(name) \(note)"); if !ok { bad += 1 } }
        do {
            let t = Date()
            let sound = try await Voice.shared.say("وينك؟ اشتقتلك! طمّني، كيف كان يومك؟", low: false)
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
        do { let day = (0..<4800).map { Float(sin(Double($0) * 0.9)) * 0.5 }, night = Voice.lower(day); check("evening voice", night.count == day.count && (night.map(abs).max() ?? 0) < 0.4 && (night.map(abs).max() ?? 0) > 0.05) }
        if let url = Persona.face { check("face", UIImage(contentsOfFile: url.path)?.size.width == 512) }
        do {
            let face = UIGraphicsImageRenderer(size: CGSize(width: 512, height: 640)).image { _ in UIColor.secondarySystemBackground.setFill(); UIRectFill(CGRect(x: 0, y: 0, width: 512, height: 640)) }
            let written = Palm.write("حب", on: face, at: .init(center: CGPoint(x: 256, y: 500), up: CGVector(dx: 0, dy: -1), width: 200, confidence: 1))
            check("palm writing", written.pngData() != face.pngData())
        }
        // A noisy place: the fan alone is not speech, his voice over it is.
        do {
            func noise(_ n: Int, _ a: Float) -> [Float] { (0..<n).map { _ in Float.random(in: -a...a) } }
            var cutter = CallModel.Cutter(), wrong = false, cut: [Float]?
            for _ in 0..<40 { if cutter.add(noise(1600, 0.035)) != nil { wrong = true } }
            for i in 0..<12 { if let c = cutter.add(noise(1600, i % 4 == 3 ? 0.05 : 0.3)) { cut = c } }
            for _ in 0..<14 { if let c = cutter.add(noise(1600, 0.035)) { cut = c } }
            check("noisy place", !wrong && (cut?.count ?? 0) > 16_000, "\(cut?.count ?? 0)")
            let old = [UInt8](repeating: 100, count: 64 * 64 * 3), new = [UInt8](repeating: 160, count: 64 * 64 * 3)
            check("blend", Hands.blend(old: old, new: new, size: 64) == old)
            check("hands", Hands.find(UIGraphicsImageRenderer(size: CGSize(width: 256, height: 320)).image { _ in UIColor.systemBackground.setFill(); UIRectFill(CGRect(x: 0, y: 0, width: 256, height: 320)) }.cgImage!).isEmpty)
            check("sentence", ChatModel.sentenceEnd("وأنا كمان والله. تعال") != nil && ChatModel.sentenceEnd("اه. طيب") == nil)
        }
        for (kind, query) in [("song", "فيروز"), ("picture", "Mediterranean sea sunset"), ("fact", "وادي رم")] {
            let found = try? await Finder.find(kind: kind, query: query, seed: 3)
            check("internet \(kind)", found != nil, "\(found?.title ?? "") \(found?.link ?? "")")
        }
        for q in ["northern lights over mountains", "cute kitten"] {
            let a = try? await Finder.find(kind: "picture", query: q, seed: 0), b = try? await Finder.find(kind: "picture", query: q, seed: 1)
            var loaded = false
            if let u = a?.image, let d = await Finder.load(u) { loaded = UIImage(data: d) != nil }
            check("another picture", a != nil && b != nil && a?.image != b?.image && loaded, "\(a?.source ?? "-") / \(b?.source ?? "-")")
        }
        if let song = try? await Finder.find(kind: "song", query: "فيروز", seed: 0) {
            var heard = false
            if let u = song.preview, let d = await Finder.load(u) { let n = Media.newName("song", "m4a"); try? d.write(to: Media.url(n)); heard = Media.outline(n).count > 20; try? FileManager.default.removeItem(at: Media.url(n)) }
            check("song preview", heard, song.link)
        } else { check("song preview", false) }
        // Her ring, and his recording as the ears want it.
        check("ring", Ring.incoming(seconds: 2.8).contains { abs($0) > 0.1 } && (try? AVAudioPlayer(data: Ring.wav(Ring.incoming(seconds: 2.8))))?.duration ?? 0 > 2.5)
        do {
            let tone = (0..<48_000).map { Float(sin(Double($0) * 0.06)) * 0.4 }, name = try Media.save(sound: tone), back = Recorder.sound(name)
            check("his recording", abs(back.count - 32_000) < 1_600 && Media.outline(name).count == 34, "\(back.count)")
            try? FileManager.default.removeItem(at: Media.url(name))
        } catch { check("his recording", false, error.localizedDescription) }
        // Pictures from before move in, one by one, and nothing is lost on the way.
        do {
            let old = URL.temporaryDirectory.appending(path: "old-\(UUID().uuidString)", directoryHint: .isDirectory), new = URL.temporaryDirectory.appending(path: "new-\(UUID().uuidString)", directoryHint: .isDirectory)
            for f in [old, new] { try FileManager.default.createDirectory(at: f, withIntermediateDirectories: true) }
            for n in ["a.jpg", "b.m4a"] { try Data(n.utf8).write(to: old.appending(path: n)) }
            Media.moveIn(from: old, to: new)
            check("moving in", FileManager.default.fileExists(atPath: new.appending(path: "a.jpg").path) && FileManager.default.fileExists(atPath: new.appending(path: "b.m4a").path) && !FileManager.default.fileExists(atPath: old.path))
        } catch { check("moving in", false) }
        // The early listen: a pause gives his words at once, and talking on takes them back.
        do {
            var cutter = CallModel.Cutter(), early = false, back = false
            func voice(_ n: Int) -> [Float] { (0..<n).map { _ in Float.random(in: -0.3...0.3) } }
            _ = cutter.add([Float](repeating: 0.001, count: 16_000))
            for _ in 0..<8 { _ = cutter.add(voice(1600)) }
            for _ in 0..<12 { _ = cutter.add([Float](repeating: 0.001, count: 480)); if cutter.pause != nil { early = true } }
            for _ in 0..<4 { _ = cutter.add(voice(480)); if cutter.goesOn { back = true } }
            check("early listen", early && back)
        }
        if let made = try? ChatModel.shared.exportBackup(password: "123456") { check("backup", (try? Backup.open(made, password: "123456")) != nil && (try? Backup.open(made, password: "654321")) == nil) } else { check("backup", false) }
        check("ears words", Ears.real("ترجمة نانسي قنقر").isEmpty && Ears.real(" كيفك اليوم؟") == "كيفك اليوم؟")
        check("mind", (try? Mind.shared.call("settings")) != nil)
        // An appointment caught from the talk, and gone again with its message. An update file tried and taken back.
        if let h = try? Mind.shared.call("heard", ["text": "بكرا عندي اجتماع الساعة 10"]), let id = h["id"] as? Int {
            let caught = (h["planned"] as? [JSON])?.count == 2
            let dropped = ((try? Mind.shared.call("delete_message", ["id": id]))?["dropped"] as? [Any])?.count == 2
            check("appointment", caught && dropped)
        } else { check("appointment", false) }
        do {
            _ = try ChatModel.shared.update(from: Data(#"{"format":"character-update","version":900,"needs":6,"title":"تجربة"}"#.utf8))
            let on = ChatModel.shared.trialLeft > 170_000; ChatModel.shared.undoUpdate()
            check("two days' trial", on && ChatModel.shared.trialLeft == 0 && ChatModel.shared.updateTitle == nil)
        } catch { check("two days' trial", false, error.localizedDescription) }
        ChatModel.shared.draft = "لسا ما خلصت"; check("unsent words", ChatModel.shared.draft == "لسا ما خلصت"); ChatModel.shared.draft = ""
        print("SELFTEST DONE \(bad) failed")
        exit(bad == 0 ? 0 : 1)
    }
}

/// The app is built empty, so on the build machine it gets a few plain lines to try things with. Never used once she has moved in.
@MainActor
enum Stand {
    static func ready() {
        guard Persona.character == nil else { return }
        let lines: JSON = ["before": ["{w} الساعة {t}، لا تتأخر"], "after": ["كيف مشي الحال؟"], "before_day": ["اليوم {w}"], "before_do": ["لا تنسى {w}"], "after_do": ["عملتها؟"], "noted": ["{t}؟ ماشي"],
                           "status_morning": ["مين صاحي؟", "قهوة أول"], "status_noon": ["يوم طويل بلا سبب", "وين الشمس"], "status_evening": ["حلقة وحدة وبنام", "شاي ونعنع"], "status_night": ["نعسانة وعنيدة", "الليل طويل"], "status_photo": ["هيك اليوم"],
                           "presence_night": ["بالتخت"], "presence_morning": ["بتشرب قهوة"], "presence_noon": ["بتوكل إشي"], "presence_evening": ["عالبلكونة"]]
        _ = try? Mind.shared.call("base", ["id": Persona.id, "name": Persona.name, "character": ["format": "character-update", "version": 1, "needs": 6, "lines": lines] as JSON])
    }
}

/// Started with -demo by the build machine: a made-up chat, so the screens can be looked at there.
@MainActor
enum Demo {
    #if targetEnvironment(simulator)
    nonisolated static let page: String? = { let a = CommandLine.arguments; return a.firstIndex(of: "-demo").map { $0 + 1 < a.count ? a[$0 + 1] : "chat" } }()
    #else
    nonisolated static let page: String? = nil // on a real phone there is no demo, and nothing here can touch his chat
    #endif

    static func fill() {
        guard page != nil else { return }
        Stand.ready()
        UserDefaults.standard.set(false, forKey: "lock")
        UserDefaults.standard.set(page == "wall" ? 3 : 0, forKey: "wall")
        let mind = Mind.shared, t = Int(Date().timeIntervalSince1970) - 4000
        _ = try? mind.call("clear_chat")
        func say(_ mine: Bool, _ text: String, _ at: Int, _ more: JSON = [:]) -> Int? { var p: JSON = ["mine": mine, "text": text, "at": t + at]; p.merge(more) { $1 }; return ((try? mind.call("said", ["parts": [p]]))?["ids"] as? [Int])?.first }
        _ = say(true, "مرحبا", 0); _ = say(false, "أهلين، وأخيرًا", 6); _ = say(false, "كيف مشي الامتحان؟", 9)
        let a = say(true, "منيح، بس السؤال الأخير كان طويل", 300)
        _ = say(true, "وما لحقت أخلصه", 306)
        let b = say(false, "قديش ضل منه؟", 330)
        if let b { _ = try? mind.call("react", ["id": b, "value": "❤️"]) }
        if let name = try? Media.save(sound: (0..<96_000).map { Float(sin(Double($0) * 0.05) * abs(sin(Double($0) * 0.0002))) * 0.5 }) { _ = say(false, "تسجيل", 420, ["media": "voice", "file": name, "extra": ["seconds": 4.0]]) }
        let picture = UIGraphicsImageRenderer(size: CGSize(width: 512, height: 400)).image { c in UIColor(red: 0.4, green: 0.6, blue: 0.7, alpha: 1).setFill(); UIRectFill(CGRect(x: 0, y: 0, width: 512, height: 400)) }
        if let name = try? Media.save(picture: picture) { _ = say(false, "شوف هاي", 500, ["media": "link", "file": name, "extra": ["title": "أغنية هادية", "source": "Apple Music", "link": "https://music.apple.com", "extra_link": "https://www.youtube.com/results?search_query=x"]]) }
        _ = say(true, "حلوة", 700, ["reply_to": a ?? 0]); _ = say(true, "شو بتعملي", 3000)
        _ = try? mind.call("seen")
        _ = say(true, "بكرا عندي امتحان ثاني الساعة 10", 3100); _ = try? mind.call("heard", ["text": "بكرا عندي امتحان ثاني الساعة 10"]); _ = say(false, "عشرة؟ ماشي. لا تسهر الليلة", 3990)
        if let name = try? Media.save(picture: picture) { for i in 0..<4 { _ = try? mind.call("album_add", ["file": name, "about": "قهوة", "tag": i == 0 ? "night" : "cafe"]) } }
        _ = try? mind.call("status_tick"); _ = try? mind.call("status_add", ["text": "يوم طويل"])
        ChatModel.shared.loadStatuses()
        if page == "hint" { ChatModel.shared.hint = Hint(text: "عشان تتصور بدها ملفات الصور، مرة وحدة.", fix: .part("photos")) }
        ChatModel.shared.refresh()
    }
}
