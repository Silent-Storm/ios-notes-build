import Foundation

/// The extra files for pictures and calls. The chat and her voice messages work without them.
final class PartsStore: NSObject, ObservableObject, URLSessionDownloadDelegate {
    struct File {
        let key, group, name, source: String
        let size: Int64
        var url: URL { PartsStore.folder.appending(path: name) }
        var ready: Bool { ((try? FileManager.default.attributesOfItem(atPath: url.path)[.size] as? Int64) ?? 0) > size / 2 }
    }
    enum State: Equatable { case missing, downloading(Double), ready }

    static let shared = PartsStore()
    static let folder: URL = {
        var url = URL.applicationSupportDirectory.appending(path: "Parts", directoryHint: .isDirectory)
        try? FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        var values = URLResourceValues()
        values.isExcludedFromBackup = true
        try? url.setResourceValues(values)
        return url
    }()
    static let files = [
        File(key: "ears", group: "calls", name: "ears.bin", source: "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin", size: 574_000_000),
        File(key: "draw", group: "photos", name: "draw.gguf", source: "https://huggingface.co/unsloth/FLUX.2-klein-4B-GGUF/resolve/main/flux-2-klein-4b-Q4_K_S.gguf", size: 2_580_000_000),
        File(key: "read", group: "photos", name: "read.gguf", source: "https://huggingface.co/unsloth/Qwen3-4B-GGUF/resolve/main/Qwen3-4B-Q4_K_M.gguf", size: 2_500_000_000),
        File(key: "vae", group: "photos", name: "vae.safetensors", source: "https://huggingface.co/Comfy-Org/flux2-klein-4B/resolve/main/split_files/vae/flux2-vae.safetensors", size: 336_000_000),
        File(key: "eyes", group: "eyes", name: "eyes.gguf", source: "https://huggingface.co/unsloth/gemma-4-E2B-it-GGUF/resolve/main/mmproj-F16.gguf", size: 986_000_000)]

    @Published private(set) var states: [String: State] = [:]
    @Published var problem: String?
    var backgroundDone: (() -> Void)?
    private var received: [String: Int64] = [:]
    private var totals: [String: Int64] = [:]
    private var lastUpdate = Date.distantPast
    private lazy var session: URLSession = {
        let c = URLSessionConfiguration.background(withIdentifier: "com.silentstorm.room.parts")
        c.isDiscretionary = false
        c.sessionSendsLaunchEvents = true
        return URLSession(configuration: c, delegate: self, delegateQueue: .main)
    }()

    override init() {
        super.init()
        refresh()
        session.getAllTasks { tasks in
            DispatchQueue.main.async {
                for t in tasks where t.state == .running { if let k = t.taskDescription { self.received[k] = t.countOfBytesReceived } }
                self.refresh()
            }
        }
    }

    func ready(_ group: String) -> Bool { Self.files.filter { $0.group == group }.allSatisfy(\.ready) }
    static let groups = ["calls", "eyes", "photos"]
    var loading: Bool { states.values.contains { if case .downloading = $0 { return true }; return false } }
    func size(_ group: String) -> Int64 { Self.files.filter { $0.group == group }.map(\.size).reduce(0, +) }

    func refresh() {
        for group in Self.groups {
            let list = Self.files.filter { $0.group == group }
            if list.allSatisfy(\.ready) { states[group] = .ready; continue }
            guard list.contains(where: { received[$0.key] != nil }) else { states[group] = .missing; continue }
            let all = list.map { totals[$0.key] ?? $0.size }.reduce(0, +)
            let have = list.map { $0.ready ? (totals[$0.key] ?? $0.size) : (received[$0.key] ?? 0) }.reduce(0, +)
            states[group] = .downloading(min(1, Double(have) / Double(max(all, 1))))
        }
    }

    func download(_ group: String) {
        problem = nil
        let list = Self.files.filter { $0.group == group && !$0.ready && received[$0.key] == nil }
        let need = list.map(\.size).reduce(0, +)
        let free = (try? Self.folder.resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey]))?.volumeAvailableCapacityForImportantUsage ?? .max
        guard free > need + 700_000_000 else {
            problem = "المساحة ما بتكفي. لازم يكون فاضي \(Device.gigabytes(UInt64(need + 700_000_000)))."
            return
        }
        for f in list {
            let resume = resumeFile(f.key)
            let task: URLSessionDownloadTask
            if let data = try? Data(contentsOf: resume) { task = session.downloadTask(withResumeData: data); try? FileManager.default.removeItem(at: resume) }
            else { task = session.downloadTask(with: URL(string: f.source)!) }
            task.taskDescription = f.key
            received[f.key] = 0
            task.resume()
        }
        refresh()
    }

    func stop(_ group: String) {
        let keys = Set(Self.files.filter { $0.group == group }.map(\.key))
        session.getAllTasks { tasks in
            for case let t as URLSessionDownloadTask in tasks where keys.contains(t.taskDescription ?? "") {
                let key = t.taskDescription!
                t.cancel { data in DispatchQueue.main.async { if let data { try? data.write(to: self.resumeFile(key)) }; self.received[key] = nil; self.refresh() } }
            }
        }
    }

    func delete(_ group: String) {
        for f in Self.files where f.group == group { try? FileManager.default.removeItem(at: f.url); try? FileManager.default.removeItem(at: resumeFile(f.key)) }
        refresh()
    }

    private func resumeFile(_ key: String) -> URL { URL.cachesDirectory.appending(path: "part-\(key).resume") }

    func urlSession(_ s: URLSession, downloadTask t: URLSessionDownloadTask, didWriteData: Int64, totalBytesWritten n: Int64, totalBytesExpectedToWrite all: Int64) {
        guard let key = t.taskDescription else { return }
        received[key] = n
        if all > 0 { totals[key] = all }
        guard Date().timeIntervalSince(lastUpdate) > 0.3 else { return }
        lastUpdate = Date()
        refresh()
    }

    func urlSession(_ s: URLSession, downloadTask t: URLSessionDownloadTask, didFinishDownloadingTo location: URL) {
        guard let key = t.taskDescription, let f = Self.files.first(where: { $0.key == key }) else { return }
        received[key] = nil
        let code = (t.response as? HTTPURLResponse)?.statusCode ?? 0
        let size = ((try? FileManager.default.attributesOfItem(atPath: location.path)[.size] as? NSNumber)?.int64Value ?? 0)
        if (200...299).contains(code), size > f.size / 2 {
            try? FileManager.default.removeItem(at: f.url)
            do { try FileManager.default.moveItem(at: location, to: f.url) } catch { problem = "ما قدرت أحفظ الملف: \(error.localizedDescription)" }
        } else { problem = "التنزيل ما زبط (رمز \(code)). جرّب مرة ثانية." }
        refresh()
    }

    func urlSession(_ s: URLSession, task: URLSessionTask, didCompleteWithError error: Error?) {
        guard let error = error as NSError?, let key = task.taskDescription else { return }
        received[key] = nil
        if error.code != NSURLErrorCancelled {
            if let data = error.userInfo[NSURLSessionDownloadTaskResumeData] as? Data { try? data.write(to: resumeFile(key)) }
            problem = "انقطع التنزيل. اضغط «تنزيل» وبكمّل من مكانه إذا أمكن."
        }
        refresh()
    }

    func urlSessionDidFinishEvents(forBackgroundURLSession session: URLSession) { backgroundDone?(); backgroundDone = nil }
}
