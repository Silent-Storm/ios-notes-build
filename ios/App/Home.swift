import CryptoKit
import Foundation
import LocalAuthentication
import SwiftUI
import UIKit
import Vision

/// The way to the program on his computer. Only inside the house, only with the key from the square code, and everything on it is locked.
@MainActor
final class Home: ObservableObject {
    static let shared = Home()
    struct Item: Decodable { struct Meta: Decodable { var num: Int?, about: String?, key: String? }; let id, kind, name, sha: String; let size: Int64; let meta: Meta? }
    private struct News: Decodable { let release: Int64; let items: [Item]?; let preparing: Int? }
    @Published private(set) var preparing = false        // the computer answers, and is still getting something big ready

    @Published private(set) var doing: String?
    @Published private(set) var part = 0.0
    @Published private(set) var waiting: [String] = []   // what the computer has that is not here yet
    @Published private(set) var far = false              // the computer was not found
    @Published var problem: String?
    @Published private(set) var paired = Home.key != nil
    @Published private(set) var last = UserDefaults.standard.double(forKey: "home.last")

    @Published var justPaired = false
    private var news: News?
    private var work: Task<Void, Never>?
    private static let folder: URL = {
        var u = URL.applicationSupportDirectory.appending(path: "Home", directoryHint: .isDirectory)
        try? FileManager.default.createDirectory(at: u, withIntermediateDirectories: true, attributes: [.protectionKey: FileProtectionType.completeUntilFirstUserAuthentication])
        var v = URLResourceValues(); v.isExcludedFromBackup = true; try? u.setResourceValues(v); return u
    }()
    static var facePicture: URL { folder.appending(path: "face.jpg") }

    // MARK: the key

    private static func query(_ more: [CFString: Any] = [:]) -> CFDictionary {
        ([kSecClass: kSecClassGenericPassword, kSecAttrService: "home", kSecAttrAccount: "key"] as [CFString: Any]).merging(more) { $1 } as CFDictionary
    }
    private static var keyFile: URL { folder.appending(path: "key") } // only where the signing gives no keychain
    private static var key: SymmetricKey? {
        var out: AnyObject?
        if SecItemCopyMatching(query([kSecReturnData: true]), &out) == errSecSuccess, let d = out as? Data, d.count == 32 { return SymmetricKey(data: d) }
        if let d = try? Data(contentsOf: keyFile), d.count == 32 { return SymmetricKey(data: d) }
        return nil
    }
    private var hosts: [String] { get { UserDefaults.standard.stringArray(forKey: "home.hosts") ?? [] } set { UserDefaults.standard.set(newValue, forKey: "home.hosts") } }

    /// The square code, opened by the iPhone's own camera.
    func pair(_ url: URL) {
        guard url.scheme == "hers", url.host() == "pair", let q = URLComponents(url: url, resolvingAgainstBaseURL: false)?.queryItems else { return }
        func v(_ n: String) -> String { q.first { $0.name == n }?.value ?? "" }
        var k = v("k").replacingOccurrences(of: "-", with: "+").replacingOccurrences(of: "_", with: "/"); while k.count % 4 != 0 { k += "=" }
        guard let d = Data(base64Encoded: k), d.count == 32, let port = Int(v("p")) else { problem = "المربع مش واضح. صوّره كمان مرة."; return }
        let list = v("h").split(separator: ",").map(String.init).filter(Self.local)
        guard !list.isEmpty else { problem = "الكمبيوتر مش على شبكة البيت."; return }
        SecItemDelete(Self.query()); try? FileManager.default.removeItem(at: Self.keyFile)
        if SecItemAdd(Self.query([kSecValueData: d, kSecAttrAccessible: kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly]), nil) != errSecSuccess { try? d.write(to: Self.keyFile, options: [.atomic, .completeFileProtectionUntilFirstUserAuthentication]) }
        hosts = list.map { "\($0):\(port)" }; paired = true; problem = nil; justPaired = true; Notices.shared.monthly()
        look()
    }
    func forget() { stop(); SecItemDelete(Self.query()); try? FileManager.default.removeItem(at: Self.keyFile); hosts = []; paired = false; waiting = []; news = nil; Notices.shared.monthly() }

    /// Never anything outside the house.
    nonisolated static func local(_ ip: String) -> Bool {
        let p = ip.split(separator: ".").compactMap { Int($0) }; guard p.count == 4, p.allSatisfy({ 0...255 ~= $0 }) else { return false }
        return p[0] == 10 || (p[0] == 192 && p[1] == 168) || (p[0] == 172 && 16...31 ~= p[1]) || (p[0] == 127)
    }

    // MARK: the road

    private static let net: URLSession = {
        let c = URLSessionConfiguration.ephemeral; c.timeoutIntervalForRequest = 25; c.waitsForConnectivity = false; c.allowsCellularAccess = false; return URLSession(configuration: c)
    }()

    nonisolated static func sign(_ about: String, _ key: SymmetricKey, at: Int) -> String {
        "\(at)." + HMAC<SHA256>.authenticationCode(for: Data("\(at) \(about)".utf8), using: key).map { String(format: "%02x", $0) }.joined()
    }
    nonisolated static func lock(_ d: Data, _ about: String, _ key: SymmetricKey) throws -> Data { try AES.GCM.seal(d, using: key, authenticating: Data(about.utf8)).combined! }
    nonisolated static func unlock(_ d: Data, _ about: String, _ key: SymmetricKey) throws -> Data { try AES.GCM.open(AES.GCM.SealedBox(combined: d), using: key, authenticating: Data(about.utf8)) }

    private func ask(_ path: String, body: Data? = nil, quick: Bool = false) async throws -> Data {
        guard let key = Self.key else { throw MindError(errorDescription: "التلفون مش مربوط بالكمبيوتر.") }
        let about = (body == nil ? "GET " : "POST ") + path
        for (i, host) in hosts.enumerated() {
            guard let u = URL(string: "http://\(host)\(path)") else { continue }
            var r = URLRequest(url: u); r.httpMethod = body == nil ? "GET" : "POST"; if quick || i + 1 < hosts.count { r.timeoutInterval = 4 }
            r.setValue(Self.sign(about, key, at: Int(Date().timeIntervalSince1970)), forHTTPHeaderField: "X-Home")
            if let body { r.httpBody = try Self.lock(body, about, key) }
            do {
                let (d, answer) = try await Self.net.data(for: r)
                guard (answer as? HTTPURLResponse)?.statusCode == 200 else { continue }
                let plain = try Self.unlock(d, about, key)
                if i > 0 { hosts.insert(hosts.remove(at: i), at: 0) }
                return plain
            } catch is CancellationError { throw CancellationError() } catch { if (error as? URLError)?.code == .cancelled { throw CancellationError() }; continue }
        }
        throw MindError(errorDescription: "ما لقيت الكمبيوتر. تأكد إن البرنامج مفتوح عليه وإنكم على نفس الواي فاي.")
    }

    // MARK: what is new

    private var have: [String: String] { get { UserDefaults.standard.dictionary(forKey: "home.have") as? [String: String] ?? [:] } set { UserDefaults.standard.set(newValue, forKey: "home.have") } }
    private func missing(_ x: Item) -> Bool {
        if x.kind == "part" { return PartsStore.files.contains { $0.key == x.meta?.key } && !FileManager.default.fileExists(atPath: place(x).path) }
        return have[x.id] != x.sha
    }
    private func place(_ x: Item) -> URL { PartsStore.folder.appending(path: x.name) }

    /// Quietly, whenever the app opens: is there something at home?
    func look() {
        guard paired, doing == nil else { return }
        Task {
            do {
                let n = try JSONDecoder().decode(News.self, from: await ask("/m", quick: true)); news = n; far = false; preparing = (n.preparing ?? 0) > 0
                if preparing { Task { guard await pause(6) else { return }; look() } }
                let new = (n.items ?? []).filter(missing); var w: [String] = []
                if let b = new.first(where: { $0.kind == "brain" }) { w.append("عقل \(b.meta?.num ?? 0)") }
                let p = new.filter { ["picture", "mine"].contains($0.kind) }.count; if p > 0 { w.append(p == 1 ? "صورة" : p == 2 ? "صورتين" : p < 11 ? "\(p) صور" : "\(p) صورة") }
                if new.contains(where: { $0.kind == "part" }) { w.append("ملفات كبيرة") }
                if new.contains(where: { ["nerve", "profile", "face", "words", "album"].contains($0.kind) }) { w.append("تغييرات صغيرة") }
                if new.contains(where: { $0.kind == "month" }) { w.append("ملخص الشهر") }
                waiting = w
                await tell()
                if !(wishes.isEmpty && took.isEmpty) { wait() }
            } catch { far = true }
        }
    }
    /// What he wrote about himself on the phone; the computer keeps the same.
    private var hisHalf: JSON? { get { UserDefaults.standard.dictionary(forKey: "home.his") } set { UserDefaults.standard.set(newValue, forKey: "home.his") } }
    func mine(_ his: JSON) { hisHalf = his; look() }
    /// Something was cleared here: the next «حدّث» brings it again.
    func again() { have = have.filter { $0.key.hasPrefix("brain") || $0.key.hasPrefix("month-") } }
    func stop() { work?.cancel(); work = nil; doing = nil }

    /// Everything together. The brain comes last, so she goes on talking until then.
    func update() {
        guard doing == nil else { return }
        problem = nil; doing = "بوصل عالبيت…"; part = 0
        work = Task {
            UIApplication.shared.isIdleTimerDisabled = true
            defer { UIApplication.shared.isIdleTimerDisabled = false; doing = nil; work = nil }
            do {
                var n = try JSONDecoder().decode(News.self, from: await ask("/m"))
                while (n.preparing ?? 0) > 0 { doing = "الكمبيوتر عم يجهّز…"; try await Task.sleep(for: .seconds(3)); n = try JSONDecoder().decode(News.self, from: await ask("/m")) }
                news = n; far = false; preparing = false
                let order = ["nerve", "profile", "words", "face", "picture", "mine", "album", "month", "part", "brain"]
                let new = (n.items ?? []).filter(missing).sorted { (order.firstIndex(of: $0.kind) ?? 9) < (order.firstIndex(of: $1.kind) ?? 9) }
                let need = new.map(\.size).reduce(0, +), free = (try? Self.folder.resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey]))?.volumeAvailableCapacityForImportantUsage ?? .max
                guard free > need + 700_000_000 else { throw MindError(errorDescription: "المساحة ما بتكفي. لازم يكون فاضي \(Device.gigabytes(UInt64(need + 700_000_000))).") }
                for x in new { try Task.checkCancellation(); try await bring(x) }
                UserDefaults.standard.set(n.release, forKey: "home.release"); last = Date().timeIntervalSince1970; UserDefaults.standard.set(last, forKey: "home.last"); waiting = []
                doing = "بخبّر الكمبيوتر…"; await tell(); if !(wishes.isEmpty && took.isEmpty) { wait() }
            } catch is CancellationError { problem = "وقفت. بتكمّل من مكانها لما تكبس «حدّث» كمان مرة." } catch { problem = error.localizedDescription }
        }
    }

    private func bring(_ x: Item) async throws {
        doing = ["brain": "عقلها الجديد", "picture": "صورها", "mine": "صورك", "part": "ملفات كبيرة", "face": "وجهها", "month": "ملخص الشهر"][x.kind] ?? "تفاصيل صغيرة"; part = 0
        let file = Self.folder.appending(path: x.sha.prefix(24) + ".part")
        if !FileManager.default.fileExists(atPath: file.path) { FileManager.default.createFile(atPath: file.path, contents: nil) }
        let h = try FileHandle(forWritingTo: file); defer { try? h.close() }
        var at = Int64(try h.seekToEnd()); if at > x.size { try h.truncate(atOffset: 0); at = 0 }
        var tries = 0
        while at < x.size {
            try Task.checkCancellation()
            let n = min(8 << 20, x.size - at)
            do { let d = try await ask("/f?id=\(x.id)&o=\(at)&n=\(n)"); guard d.count == Int(n) else { throw URLError(.badServerResponse) }; try h.write(contentsOf: d); at += n; tries = 0 }
            catch is CancellationError { throw CancellationError() } catch { tries += 1; if tries > 5 { throw error }; guard await pause(Double(tries) * 1.5) else { throw CancellationError() } }
            part = Double(at) / Double(max(1, x.size))
        }
        try h.close()
        if x.size > 50_000_000 { doing = "بفحص إنه وصل كامل…" }
        let sum = await Task.detached { Self.sum(file) }.value
        guard sum == x.sha else { try? FileManager.default.removeItem(at: file); throw MindError(errorDescription: "وصل إشي ناقص. اكبس «حدّث» كمان مرة.") }
        try take(x, file)
        have[x.id] = x.sha
        try? FileManager.default.removeItem(at: file)
    }

    private func take(_ x: Item, _ file: URL) throws {
        let chat = ChatModel.shared
        switch x.kind {
        case "nerve": if let j = try JSONSerialization.jsonObject(with: Data(contentsOf: file)) as? JSON { chat.take(nerve: j); Sky.shared.look(now: true) }
        case "profile": if let j = try JSONSerialization.jsonObject(with: Data(contentsOf: file)) as? JSON { chat.take("profile", j) }
        case "words": if let j = try JSONSerialization.jsonObject(with: Data(contentsOf: file)) as? JSON { chat.take("words", j) }
        case "face": try? FileManager.default.removeItem(at: Self.facePicture); try FileManager.default.moveItem(at: file, to: Self.facePicture); HerFace.fresh(); chat.objectWillChange.send()
        case "picture": let d = try Data(contentsOf: file); if Self.oneFace(d) { chat.take(picture: d, about: x.meta?.about ?? "", id: x.id) }
        case "album": if let j = try JSONSerialization.jsonObject(with: Data(contentsOf: file)) as? JSON { // what stays, and what stands under each
            if let l = j["album"] as? [JSON] { chat.keepPictures(l.compactMap { $0["file"] as? String }); chat.take(abouts: l) }
            if let l = j["mine"] as? [JSON] { chat.take(hisList: l) }
        }
        case "month": // he read it over and decided: what stays in words, and which talk leaves
            guard let j = try JSONSerialization.jsonObject(with: Data(contentsOf: file)) as? JSON, let m = j["month"] as? String else { break }
            try chat.take(month: j); months[m] = x.sha
        case "mine": chat.take(his: try Data(contentsOf: file), id: x.id)
        case "part":
            let to = place(x); try? FileManager.default.removeItem(at: to); try FileManager.default.moveItem(at: file, to: to)
            PartsStore.shared.refresh()
        case "brain": try ModelStore.shared.installOwn(moving: file)
        default: break
        }
    }

    /// A drawing with two heads or strangers in it is not sent to him.
    nonisolated static func oneFace(_ d: Data) -> Bool {
        let r = VNDetectFaceRectanglesRequest(); guard (try? VNImageRequestHandler(data: d).perform([r])) != nil else { return true }
        return (r.results ?? []).filter { $0.boundingBox.width > 0.08 }.count <= 1
    }
    nonisolated static func sum(_ u: URL) -> String {
        guard let h = try? FileHandle(forReadingFrom: u) else { return "" }; defer { try? h.close() }
        var s = SHA256()
        while true { let more: Bool = autoreleasepool { guard let d = try? h.read(upToCount: 4 << 20), !d.isEmpty else { return false }; s.update(data: d); return true }; if !more { break } }
        return s.finalize().map { String(format: "%02x", $0) }.joined()
    }

    // MARK: her wishes

    /// What she wanted to send and does not have. The painter is on the computer; the wish stays here until its picture is in the chat.
    private(set) var wishes: [[String: String]] { get { UserDefaults.standard.array(forKey: "home.wishes") as? [[String: String]] ?? [] } set { UserDefaults.standard.set(newValue, forKey: "home.wishes") } }
    private var took: [String] { get { UserDefaults.standard.stringArray(forKey: "home.took") ?? [] } set { UserDefaults.standard.set(newValue, forKey: "home.took") } }
    /// What her eyes saw in pictures that had nothing written under them.
    private var saws: [String: String] { get { UserDefaults.standard.dictionary(forKey: "home.saws") as? [String: String] ?? [:] } set { UserDefaults.standard.set(newValue, forKey: "home.saws") } }
    func saw(_ file: String, _ about: String) { saws[file] = about }
    /// Months he decided about, and those whose talk he brought back.
    private var months: [String: String] { get { UserDefaults.standard.dictionary(forKey: "home.months") as? [String: String] ?? [:] } set { UserDefaults.standard.set(newValue, forKey: "home.months") } }
    private var broughtBack: [String] { get { UserDefaults.standard.stringArray(forKey: "home.back") ?? [] } set { UserDefaults.standard.set(newValue, forKey: "home.back") } }
    func bringBack(_ month: String) { months[month] = nil; have["month-" + month] = nil; broughtBack = Array(Set(broughtBack + [month])) }
    /// A finished month goes to his computer once, and only after he has chosen a password there.
    private func sendMonths(_ m: Ready.Months) async {
        guard m.on else { return }
        for name in ChatModel.shared.wholeMonths() where !(m.have ?? []).contains(name) {
            guard let d = ChatModel.shared.talk(of: name), (try? await ask("/month?m=\(name)", body: d)) != nil else { return }
        }
    }
    private var waitingFor: Task<Void, Never>?
    func wish(_ text: String, by: String = "she", said: String = "") {
        if !text.isEmpty, wishes.contains(where: { $0["text"] == text }) { wait(); return }
        wishes = Array((wishes + [["id": UUID().uuidString.lowercased(), "text": text, "at": "\(Int(Date().timeIntervalSince1970))", "by": by, "said": String(said.prefix(200))]]).suffix(12)); wait()
    }
    func forgetWishes() { wishes = []; months = [:]; have = have.filter { !$0.key.hasPrefix("month-") }; waitingFor?.cancel(); waitingFor = nil }
    /// While the app is open and something is still wished for, the computer is asked quietly now and then.
    private func wait() {
        guard waitingFor == nil, paired else { return }
        waitingFor = Task { defer { waitingFor = nil }
            while !Task.isCancelled, !(wishes.isEmpty && took.isEmpty) { if doing == nil, UIApplication.shared.applicationState == .active { await tell() }; if wishes.isEmpty && took.isEmpty { break }; do { try await Task.sleep(for: .seconds(20)) } catch { return } } }
    }
    private struct Ready: Decodable { struct One: Decodable { let id, sha, about: String; let size: Int64 }; struct Months: Decodable { let on: Bool; let have: [String]? }; let ready: [One]?; let gone: [String]?; let months: Months? }
    private func bringWishes(_ r: Ready) async {
        for g in r.gone ?? [] { wishes.removeAll { $0["id"] == g } }
        for x in r.ready ?? [] where wishes.contains(where: { $0["id"] == x.id }) {
            guard x.size < 30_000_000, let d = try? await ask("/f?id=wish-\(x.id)&o=0&n=\(min(x.size, 16 << 20))"), Int64(d.count) == x.size, SHA256.hash(data: d).map({ String(format: "%02x", $0) }).joined() == x.sha else { continue }
            guard ChatModel.shared.arrived(picture: d, about: x.about) else { continue }
            wishes.removeAll { $0["id"] == x.id }; took = Array((took + [x.id]).suffix(40))
        }
    }

    private func tell() async {
        let sent = took
        let seen = saws, back_ = broughtBack
        var j: JSON = ["seen": seen.map { ["file": $0.key, "about": $0.value] }, "months": months, "back": back_, "wishes": wishes, "took": sent, "given": ChatModel.shared.givenPictures(), "refused": ModelStore.shared.refused ?? "", "app": ChatModel.version, "brain": ModelStore.shared.ownNumber, "got": UserDefaults.standard.integer(forKey: "home.release"), "held": ChatModel.shared.held(), "left": ChatModel.shared.albumReady]
        let half = hisHalf; if let half { j["his"] = half }
        if let d = try? JSONSerialization.data(withJSONObject: j) {
            guard let back = try? await ask("/say", body: d, quick: true) else { return }
            if half != nil { hisHalf = nil }; took = took.filter { !sent.contains($0) }; saws = saws.filter { seen[$0.key] != $0.value }; broughtBack = broughtBack.filter { !back_.contains($0) }
            if let r = try? JSONDecoder().decode(Ready.self, from: back) { await bringWishes(r); if let m = r.months { await sendMonths(m) } }
            if !took.isEmpty { await tell() } // the picture is in the chat: the computer hears it at once
        }
    }

    /// A locked copy of everything, kept on his computer. Its password stays with him.
    func backup(password: String) {
        guard doing == nil else { return }
        problem = nil; doing = "بجهّز النسخة…"; part = 0
        work = Task {
            defer { doing = nil; work = nil }
            do {
                let made = try ChatModel.shared.exportBackup(password: password), h = try FileHandle(forReadingFrom: made.url), all = try h.seekToEnd(); try h.seek(toOffset: 0)
                defer { try? h.close(); try? FileManager.default.removeItem(at: made.url) }
                var at: UInt64 = 0; doing = "ببعت النسخة للكمبيوتر…"
                while at < all { try Task.checkCancellation(); let d = try h.read(upToCount: 8 << 20) ?? Data(); if d.isEmpty { break }; _ = try await ask("/backup?o=\(at)&last=\(at + UInt64(d.count) >= all ? 1 : 0)", body: d); at += UInt64(d.count); part = Double(at) / Double(all) }
                problem = "النسخة صارت على الكمبيوتر."
            } catch is CancellationError {} catch { problem = error.localizedDescription }
        }
    }
}
