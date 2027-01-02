import AVFoundation
import CryptoKit
import UIKit

/// Started with -selftest by the build machine's simulator. Checks what can be checked there and prints the result.
@MainActor
enum SelfTest {
    private static func there(_ u: URL) -> Bool { FileManager.default.fileExists(atPath: u.path) }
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
        // A noisy place: the fan alone is not speech, his voice over it is.
        do {
            func noise(_ n: Int, _ a: Float) -> [Float] { (0..<n).map { _ in Float.random(in: -a...a) } }
            var cutter = CallModel.Cutter(), wrong = false, cut: [Float]?
            for _ in 0..<40 { if cutter.add(noise(1600, 0.035)) != nil { wrong = true } }
            for i in 0..<12 { if let c = cutter.add(noise(1600, i % 4 == 3 ? 0.05 : 0.3)) { cut = c } }
            for _ in 0..<14 { if let c = cutter.add(noise(1600, 0.035)) { cut = c } }
            check("noisy place", !wrong && (cut?.count ?? 0) > 16_000, "\(cut?.count ?? 0)")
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
        // The backup: pictures of any size come back as they were, a wrong password or a changed file opens nothing, and the old kind is refused politely.
        do {
            let big = URL.temporaryDirectory.appending(path: "big-\(UUID().uuidString).jpg"), bytes = Data((0..<9_300_000).map { UInt8(truncatingIfNeeded: $0 &* 31) }); try bytes.write(to: big)
            let box = URL.temporaryDirectory.appending(path: "box-\(UUID().uuidString)"), back = URL.temporaryDirectory.appending(path: "out-\(UUID().uuidString)", directoryHint: .isDirectory)
            try FileManager.default.createDirectory(at: back, withIntermediateDirectories: true)
            try Backup.write(Data("hello".utf8), files: [("big.jpg", big), ("small.m4a", big)], to: box, password: "123456")
            let content = try Backup.read(box, password: "123456", into: back)
            var same = content == Data("hello".utf8); for n in ["big.jpg", "small.m4a"] { let one = try Data(contentsOf: back.appending(path: n)); if one != bytes { same = false } }
            let wrong = (try? Backup.read(box, password: "654321", into: back)) == nil
            var hurt = try Data(contentsOf: box); hurt[hurt.count - 900] ^= 1; try hurt.write(to: box); let broken = (try? Backup.read(box, password: "123456", into: back)) == nil
            let made = try ChatModel.shared.exportBackup(password: "123456"); try? FileManager.default.removeItem(at: big)
            let whole = try Backup.read(made.url, password: "123456", into: back)
            check("backup", same && wrong && broken && made.missing == 0 && whole.count > 100, "\(made.pictures) files")
        } catch { check("backup", false, error.localizedDescription) }
        // Talking over her: her own echo is not him, his voice over it is, a knock is not.
        do {
            func noise(_ n: Int, _ a: Float) -> [Float] { (0..<n).map { _ in Float.random(in: -a...a) } }
            var alone = CallModel.CutIn(), echo = false; for i in 0..<120 { if alone.add(noise(1600, i % 3 == 0 ? 0.02 : 0.05)) != nil { echo = true } }
            var knock = CallModel.CutIn(); _ = knock.add(noise(16_000, 0.03)); let tap = knock.add(noise(2_400, 0.5)) != nil
            var both = CallModel.CutIn(); _ = both.add(noise(16_000, 0.03)); let kept = both.add(noise(8_000, 0.35))
            check("cutting in", !echo && !tap && (kept?.count ?? 0) > 6_000, "\(kept?.count ?? 0)")
        }
        check("look", ["day", "night", "call", "lock"].allSatisfy { Look.picture($0) != nil } && UIColor(named: "Mine") != nil)
        Cool.forced = 2; check("hot phone", Cool.drafts(3) == 1 && !Cool.side && !Cool.draws); Cool.forced = 0; check("cool phone", Cool.drafts(3) == 3 && Cool.side); Cool.forced = nil
        let wide = (try? await Finder.pictures("cute kitten", from: 0)) ?? []; check("several pictures", wide.count == 4 && Set(wide.compactMap(\.image)).count == 4, "\(wide.count)")
        let none = (try? await Finder.pictures("qzxvkw plomdrit", from: 0)) ?? []; check("nothing is nothing", none.isEmpty)
        check("ears words", Ears.real("ترجمة نانسي قنقر").isEmpty && Ears.real(" كيفك اليوم؟") == "كيفك اليوم؟")
        // The page road, and the locked way home.
        do {
            _ = try Mind.shared.call("heard", ["text": "السلام عليكم"])
            let page = try Mind.shared.call("page", ["raw": true]), text = page["text"] as? String ?? ""
            let done = try Mind.shared.call("page_done", ["raw": true, "text": " وعليكم السلام\nهو: كيفك"])["parts"] as? [String] ?? []
            check("page", text.hasPrefix("# ") && text.contains("هو: السلام عليكم") && done == ["وعليكم السلام"])
            let key = SymmetricKey(size: .bits256), box = try Home.lock(Data("سر".utf8), "GET /m", key)
            check("lock", (try? Home.unlock(box, "GET /m", key)) == Data("سر".utf8) && (try? Home.unlock(box, "GET /f", key)) == nil && Home.local("192.168.1.9") && !Home.local("8.8.8.8"))
            let f = URL.temporaryDirectory.appending(path: "own.gguf"); try (Data("GGUF1234".utf8) + Data("general.name hers.brain 7\u{0}".utf8) + Data(count: 64)).write(to: f)
            check("brain number", ModelStore.number(of: f) == 7)
            // A broken brain never replaces the one that works, and it does not stay either.
            let store = ModelStore.shared
            try FileManager.default.moveItem(at: f, to: store.newFile); store.accept(); let first = store.talk == store.ownFile && store.ownNumber == 7 && store.waitingNumber == nil
            try (Data("GGUF1234".utf8) + Data("hers.brain 8\u{0}".utf8) + Data(count: 64)).write(to: store.newFile)
            await ChatModel.shared.tryNew()
            check("one brain, tried first", first && store.ownNumber == 7 && Self.there(store.ownFile) && !Self.there(store.newFile) && store.refused?.contains("عقل 8") == true, store.refused ?? "-")
            try (Data("GGUF1234".utf8) + Data("hers.brain 9\u{0}".utf8) + Data(count: 64)).write(to: store.newFile); store.accept()
            check("the old one is deleted", store.ownNumber == 9 && ModelStore.number(of: store.ownFile) == 9 && !Self.there(store.newFile) && !Self.there(store.file) && store.refused == nil)
            try? FileManager.default.removeItem(at: store.ownFile); await ChatModel.shared.close(); UserDefaults.standard.removeObject(forKey: "brain.number")
            check("talks", ChatModel.talks("وعليكم السلام") && !ChatModel.talks("نور: نور: نور: نور: نور: نور: نور:") && !ChatModel.talks("..."))
            // Words on a picture, and one that resembles a named one.
            let sign = UIGraphicsImageRenderer(size: CGSize(width: 700, height: 300)).image { c in UIColor.white.setFill(); c.fill(CGRect(x: 0, y: 0, width: 700, height: 300)); ("FRAGILE 24" as NSString).draw(at: CGPoint(x: 60, y: 100), withAttributes: [.font: UIFont.boldSystemFont(ofSize: 90)]) }
            let name = try Media.save(picture: sign), again = try Media.save(picture: sign); check("reads", Alike.words(sign).contains("FRAGILE"), Alike.words(sign))
            check("resembles", Alike.nearest(again, sign, among: [(name, "كرتونة")]) == "كرتونة")
        } catch { check("page", false, error.localizedDescription) }
        check("mind", (try? Mind.shared.call("settings")) != nil)
        // An appointment caught from the talk, and gone again with its message. An update file tried and taken back.
        do { // what she expects waits, arrives in her own hours, and goes when he speaks; the nerve outlives a clearing
            _ = try Mind.shared.call("nerve", ["nerve": ["hers": ["birth": "2002-05-14", "city": "حيفا"], "his": ["name": "سامي", "lines": ["بيحب الشاي"]]] as JSON])
            _ = try Mind.shared.call("heard", ["text": "طيب"]); let w = try Mind.shared.call("expect_done", ["text": " بعد نص ساعة.\n\(Persona.name): وينك\n# بعد ساعتين.\n\(Persona.name): قلقت"])
            let parts = w["parts"] as? [JSON] ?? []; for x in parts { _ = try Mind.shared.call("said", ["parts": [x], "kind": "later"]) }
            let gone = try Mind.shared.call("heard", ["text": "رجعت"])["dropped"] as? [Any] ?? []
            let who = try Mind.shared.call("nerves")["who"] as? String ?? ""
            check("expectation", parts.count == 2 && gone.count == 2 && who.contains("بيحب الشاي") && who.contains("عمري") && ChatModel.shared.myThings.contains { $0.value == "الشاي" }, "\(parts.count) \(gone.count)")
        } catch { check("expectation", false, error.localizedDescription) }
        let sky = await Sky.weather("حيفا"), feed = await Sky.news(about: "الطقس"); check("sky", sky?["sky"] != nil && sky?["lat"] != nil, "\(sky ?? [:])"); check("news", !feed.isEmpty, "\(feed.count)")
        check("topic", Finder.topic("ابحثيلي عن محل كوتشوك") == "محل كوتشوك")
        do {
            _ = try ChatModel.shared.update(from: Data(#"{"format":"character-update","version":900,"needs":6,"title":"تجربة"}"#.utf8))
            let on = ChatModel.shared.trialLeft > 170_000; ChatModel.shared.undoUpdate()
            check("two days' trial", on && ChatModel.shared.trialLeft == 0 && ChatModel.shared.updateTitle == nil)
        } catch { check("two days' trial", false, error.localizedDescription) }
        ChatModel.shared.draft = "لسا ما خلصت"; check("unsent words", ChatModel.shared.draft == "لسا ما خلصت"); ChatModel.shared.draft = ""
        let aside = try? await Mind.shared.quietly("page", ["raw": true]); check("page away from the screen", aside?["ok"] as? Bool == true)
        Freeze.shared.start(); Freeze.shared.wake(); try? await Task.sleep(for: .seconds(1)); let job = Freeze.begins("فحص"); Thread.sleep(forTimeInterval: 2.6); try? await Task.sleep(for: .seconds(1.5)); Freeze.ends(job, ""); check("freeze log", Freeze.text.contains("وقفت") || Freeze.text.contains("واقفة"), "\(Freeze.text) active \(UIApplication.shared.applicationState.rawValue)"); Freeze.clear()
        print("SELFTEST DONE \(bad) failed")
        ChatModel.shared.lighten(); print("SELFTEST lightened \(ChatModel.shared.lightened)")
        exit(bad == 0 ? 0 : 1)
    }
}

/// The app is built empty, so on the build machine it gets a few plain lines to try things with. Never used once she has moved in.
@MainActor
enum Stand {
    static func ready() {
        guard Persona.character == nil else { return }
        let days: [JSON] = [["a": "المحل", "t": "زبون رجّع كتاب استعاره من سنين"], ["a": "البيت", "t": "ضاع المفتاح ولقيتوه بالثلاجة"]]
        _ = try? Mind.shared.call("base", ["id": Persona.id, "name": Persona.name, "character": ["format": "character-update", "version": 1, "needs": 7, "days": days, "ate": ["أكلتِ سندويشة"], "wear": ["لابسة كنزة"]] as JSON])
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
        UserDefaults.standard.set(page == "wall" ? 3 : 5, forKey: "wall")
        let mind = Mind.shared, t = Int(Date().timeIntervalSince1970) - 4000
        _ = try? mind.call("clear_chat")
        func say(_ mine: Bool, _ text: String, _ at: Int, _ more: JSON = [:]) -> Int? { var p: JSON = ["mine": mine, "text": text, "at": t + at]; p.merge(more) { $1 }; return ((try? mind.call("said", ["parts": [p]]))?["ids"] as? [Int])?.first }
        _ = say(true, "مرحبا", 0); _ = say(false, "أهلين، وأخيرًا", 6); _ = say(false, "كيف مشي الامتحان؟", 9)
        let a = say(true, "منيح، بس السؤال الأخير كان طويل", 300)
        _ = say(true, "وما لحقت أخلصه", 306)
        let b = say(false, "قديش ضل منه؟", 330)
        if let b { _ = try? mind.call("react", ["id": b, "value": "❤️"]) }
        if let a { _ = try? mind.call("react", ["id": a, "value": "😂"]) }
        if let name = try? Media.save(sound: (0..<96_000).map { Float(sin(Double($0) * 0.05) * abs(sin(Double($0) * 0.0002))) * 0.5 }) { _ = say(false, "تسجيل", 420, ["media": "voice", "file": name, "extra": ["seconds": 4.0]]) }
        let picture = UIGraphicsImageRenderer(size: CGSize(width: 512, height: 400)).image { c in UIColor(red: 0.4, green: 0.6, blue: 0.7, alpha: 1).setFill(); UIRectFill(CGRect(x: 0, y: 0, width: 512, height: 400)) }
        if let name = try? Media.save(picture: picture) { _ = say(false, "شوف هاي", 500, ["media": "link", "file": name, "extra": ["title": "أغنية هادية", "source": "Apple Music", "link": "https://music.apple.com", "extra_link": "https://www.youtube.com/results?search_query=x"]]) }
        _ = say(true, "حلوة", 700, ["reply_to": a ?? 0]); _ = say(true, "شو بتعملي", 3000)
        _ = try? mind.call("seen")
        _ = say(true, "بكرا عندي امتحان ثاني الساعة 10", 3100); _ = try? mind.call("heard", ["text": "بكرا عندي امتحان ثاني الساعة 10"]); _ = say(false, "عشرة؟ ماشي. لا تسهر الليلة", 3990)
        if let name = try? Media.save(picture: picture) { for i in 0..<4 { _ = try? mind.call("album_add", ["file": name, "about": "قهوة", "tag": i == 0 ? "night" : "cafe"]) } }
        _ = try? mind.call("status_tick")
        var words = ["الشمس اليوم إلها رأي ثاني", "لقيت المفتاح. بالثلاجة", "شاي ونعنع وسكوت"]
        for n in 0..<12 where !words.isEmpty { // a status may stand behind a few messages of hers
            guard let t = try? mind.call("own"), t["none"] as? Bool == false, let id = t["id"], let table = t["table"] as? String else { break }
            _ = try? mind.call("own_put", ["table": table, "id": id, "text": table == "status" ? words.removeFirst() : "تجربة رقم \(n)"])
        }
        _ = try? mind.call("status_add", ["text": "يوم طويل"])
        ChatModel.shared.take("profile", ["bio": "بين الكتب والقهوة", "work": "مكتبة صغيرة", "city": "قريب من البحر", "birthday": "2001-03-09", "music": "هادية بالليل"])
        ChatModel.shared.loadStatuses()
        if let a = CommandLine.arguments.firstIndex(of: "-pair"), a + 1 < CommandLine.arguments.count, let u = URL(string: CommandLine.arguments[a + 1]) { Home.shared.pair(u); Home.shared.justPaired = false; Home.shared.update() }
        if CommandLine.arguments.contains("-wish") { Home.shared.wish("بالبلكونة بالكنزة الخضرا")
            let old = Int(Date().timeIntervalSince1970) - 40 * 86400; _ = try? mind.call("said", ["kind": "chat", "parts": (0..<6).map { ["text": "حكي قديم \($0)", "at": old + $0 * 60] as JSON }])
            Task { for _ in 0..<60 { try? await Task.sleep(for: .seconds(3)); if Home.shared.waiting.contains("ملخص الشهر") { Home.shared.update() } else { Home.shared.look() } } }
        }
        if page == "help" { ChatModel.shared.showHelp = true }
        if page == "hint" { ChatModel.shared.hint = Hint(text: "الصورة بتوصل بعدين.") }
        ChatModel.shared.refresh()
    }
}
