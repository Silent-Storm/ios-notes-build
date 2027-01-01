import SwiftUI
import UIKit

/// When the screen stood still, and what was going on then. Times and numbers only, never a word of the talk. It stays on this phone.
final class Freeze: NSObject {
    static let shared = Freeze()
    struct Job { let id: Int; let name: String; let at: Date }
    private static let lock = NSLock()
    private static var number = 0
    private static var running: [Job] = []
    private static var last = ""
    private static var file: URL { URL.cachesDirectory.appending(path: "freeze.txt") }
    private static let writer = DispatchQueue(label: "freeze", qos: .utility)

    static func begins(_ name: String) -> Int {
        lock.lock(); defer { lock.unlock() }
        number += 1; running.append(Job(id: number, name: name, at: Date())); return number
    }
    static func ends(_ id: Int, _ more: String) {
        lock.lock(); defer { lock.unlock() }
        guard let i = running.firstIndex(where: { $0.id == id }) else { return }
        let j = running.remove(at: i); last = "\(j.name) \(String(format: "%.1f", Date().timeIntervalSince(j.at))) ث \(more)"
    }
    private static var now: String {
        lock.lock(); defer { lock.unlock() }
        let doing = running.map { "\($0.name) من \(String(format: "%.1f", Date().timeIntervalSince($0.at))) ث" }.joined(separator: "، ")
        return "شغّال: \(doing.isEmpty ? "ولا إشي" : doing) | قبله: \(last.isEmpty ? "-" : last)"
    }
    static func write(_ line: String) {
        let heat = ["بارد", "دافي", "سخن", "سخن كثير"][min(3, ProcessInfo.processInfo.thermalState.rawValue)]
        let f = DateFormatter(); f.locale = Locale(identifier: "en_US_POSIX"); f.dateFormat = "dd/MM HH:mm:ss"
        let full = "\(f.string(from: Date())) | \(line) | \(now) | \(heat) | ذاكرة فاضية \(os_proc_available_memory() / 1_048_576)"
        writer.async {
            var all = ((try? String(contentsOf: file, encoding: .utf8)) ?? "").split(separator: "\n").map(String.init)
            all.append(full); try? all.suffix(200).joined(separator: "\n").write(to: file, atomically: true, encoding: .utf8)
        }
    }
    static var text: String { (try? String(contentsOf: file, encoding: .utf8)) ?? "" }
    static func clear() { try? FileManager.default.removeItem(at: file) }

    private var link: CADisplayLink?
    private var before: CFTimeInterval = 0
    private var beat = Date()
    private var told = false
    private var on = true

    /// Two watches: one on the screen's own beat, one beside it that notices even while the screen stands still.
    @MainActor func start() {
        guard link == nil else { return }
        let l = CADisplayLink(target: self, selector: #selector(tick)); l.add(to: .main, forMode: .common); link = l
        l.preferredFrameRateRange = CAFrameRateRange(minimum: 8, maximum: 15, preferred: 10)
        for n in [UIApplication.willResignActiveNotification, UIApplication.didBecomeActiveNotification] {
            NotificationCenter.default.addObserver(forName: n, object: nil, queue: .main) { [weak self] m in
                let now = m.name == UIApplication.didBecomeActiveNotification; self?.before = 0; self?.set(Date(), told: false, on: now); self?.link?.isPaused = !now
            }
        }
        Thread.detachNewThread { [weak self] in
            Thread.current.name = "freeze"
            while let self { Thread.sleep(forTimeInterval: 0.5); self.beside() }
        }
    }
    /// Only for the self test, where a system question may lie over the app.
    func wake() { before = 0; set(Date(), told: false); link?.isPaused = false }
    private func set(_ d: Date, told t: Bool, on o: Bool = true) { Self.lock.lock(); beat = d; told = t; on = o; Self.lock.unlock() }
    private func beside() {
        Self.lock.lock(); let new = on && !told && Date().timeIntervalSince(beat) > 1.5; if new { told = true }; Self.lock.unlock()
        if new { Self.write("الشاشة واقفة هسا") }
    }
    @objc private func tick(_ l: CADisplayLink) {
        let t = l.timestamp, gap = before > 0 ? t - before : 0; before = t; set(Date(), told: false)
        if gap > 0.7 { Self.write("الشاشة وقفت \(String(format: "%.1f", gap)) ث") }
    }
}

struct FreezeView: View {
    @State private var text = Freeze.text
    var body: some View {
        ScrollView { Text(text.isEmpty ? "ما في ولا تعليق مسجّل." : text).font(.caption.monospaced()).textSelection(.enabled).frame(maxWidth: .infinity, alignment: .leading).padding() }
            .safeAreaInset(edge: .top) { Text("أوقات وأرقام بس. ولا كلمة من حكيكم، وما بيطلع من التلفون إلا إذا نسخته إنت.").font(.footnote).foregroundStyle(.secondary).padding(.horizontal) }
            .toolbar { if !text.isEmpty { Button("انسخ") { UIPasteboard.general.string = text }; Button("امسح", role: .destructive) { Freeze.clear(); text = "" } } }
            .navigationTitle("سجل التعليق").navigationBarTitleDisplayMode(.inline)
    }
}
