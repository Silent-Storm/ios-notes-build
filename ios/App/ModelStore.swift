import Foundation
import UIKit

/// The one model file this trial uses: downloads it once, or copies it in from Files.
final class ModelStore: NSObject, ObservableObject, URLSessionDownloadDelegate {
    enum State: Equatable {
        case missing
        case downloading(received: Int64, total: Int64)
        case copying
        case ready(size: UInt64)
    }

    static let shared = ModelStore()
    static let source = URL(string: "https://huggingface.co/unsloth/gemma-4-E2B-it-GGUF/resolve/main/gemma-4-E2B-it-Q4_K_M.gguf")!
    static let expected: Int64 = 3_110_000_000

    @Published private(set) var state: State = .missing
    @Published var problem: String?
    var backgroundDone: (() -> Void)?

    let file = URL.documentsDirectory.appending(path: "\(Persona.id)-gemma4-e2b.gguf")
    private let resumeFile = URL.cachesDirectory.appending(path: "\(Persona.id)-gemma4-e2b.resume")
    private var task: URLSessionDownloadTask?
    private var lastUpdate = Date.distantPast
    private lazy var session: URLSession = {
        let config = URLSessionConfiguration.background(withIdentifier: "com.silentstorm.room.model")
        config.isDiscretionary = false
        config.sessionSendsLaunchEvents = true
        return URLSession(configuration: config, delegate: self, delegateQueue: .main)
    }()

    var isReady: Bool { if case .ready = state { return true } else { return false } }
    var canResume: Bool { FileManager.default.fileExists(atPath: resumeFile.path) }

    override init() {
        super.init()
        // The model of the first trial (Qwen) is no longer used; free its 2.7 GB.
        try? FileManager.default.removeItem(at: URL.documentsDirectory.appending(path: "\(Persona.id)-model.gguf"))
        refresh()
        session.getAllTasks { tasks in
            DispatchQueue.main.async {
                guard !self.isReady, let running = tasks.compactMap({ $0 as? URLSessionDownloadTask }).first(where: { $0.state == .running }) else { return }
                self.task = running
                self.state = .downloading(received: running.countOfBytesReceived, total: Self.expected)
            }
        }
    }

    private func refresh() {
        let size = (try? FileManager.default.attributesOfItem(atPath: file.path)[.size] as? UInt64) ?? nil
        if let size, Self.looksLikeModel(file) { state = .ready(size: size) } else { state = .missing }
    }

    private static func looksLikeModel(_ url: URL) -> Bool {
        guard let handle = try? FileHandle(forReadingFrom: url) else { return false }
        defer { try? handle.close() }
        return (try? handle.read(upToCount: 4)) == Data("GGUF".utf8)
    }

    private func hasSpace(for bytes: Int64) -> Bool {
        let values = try? URL.documentsDirectory.resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey])
        guard let free = values?.volumeAvailableCapacityForImportantUsage else { return true }
        return free > bytes + 500_000_000
    }

    // MARK: download

    func download() {
        guard task == nil else { return }
        problem = nil
        guard hasSpace(for: Self.expected) else {
            problem = "المساحة ما بتكفي. لازم يكون فاضي على الجهاز تقريبًا 3.7 جيجا."
            return
        }
        if let data = try? Data(contentsOf: resumeFile) {
            task = session.downloadTask(withResumeData: data)
            try? FileManager.default.removeItem(at: resumeFile)
        } else {
            task = session.downloadTask(with: Self.source)
        }
        state = .downloading(received: 0, total: Self.expected)
        task?.resume()
    }

    func pause() {
        task?.cancel { data in
            DispatchQueue.main.async {
                if let data { try? data.write(to: self.resumeFile) }
                self.task = nil
                self.state = .missing
            }
        }
    }

    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didWriteData bytesWritten: Int64,
                    totalBytesWritten: Int64, totalBytesExpectedToWrite: Int64) {
        guard downloadTask === task || task == nil, Date().timeIntervalSince(lastUpdate) > 0.25 else { return }
        lastUpdate = Date()
        task = downloadTask
        state = .downloading(received: totalBytesWritten, total: totalBytesExpectedToWrite > 0 ? totalBytesExpectedToWrite : Self.expected)
    }

    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didFinishDownloadingTo location: URL) {
        task = nil
        let code = (downloadTask.response as? HTTPURLResponse)?.statusCode ?? 0
        guard (200...299).contains(code), Self.looksLikeModel(location) else {
            problem = "التنزيل ما زبط (رمز \(code)). جرّب مرة ثانية."
            state = .missing
            return
        }
        install(moving: location)
    }

    func urlSession(_ session: URLSession, task finished: URLSessionTask, didCompleteWithError error: Error?) {
        guard let error = error as NSError? else { return }
        task = nil
        if error.code == NSURLErrorCancelled { return }
        if let data = error.userInfo[NSURLSessionDownloadTaskResumeData] as? Data { try? data.write(to: resumeFile) }
        state = .missing
        problem = "انقطع التنزيل. اضغط «تنزيل» وبكمّل من مكانه إذا أمكن."
    }

    func urlSessionDidFinishEvents(forBackgroundURLSession session: URLSession) {
        backgroundDone?()
        backgroundDone = nil
    }

    // MARK: file on the device

    func importModel(from url: URL) {
        problem = nil
        state = .copying
        DispatchQueue.global(qos: .userInitiated).async {
            let scoped = url.startAccessingSecurityScopedResource()
            defer { if scoped { url.stopAccessingSecurityScopedResource() } }
            let part = self.file.appendingPathExtension("part")
            try? FileManager.default.removeItem(at: part)
            do {
                guard Self.looksLikeModel(url) else { throw CocoaError(.fileReadCorruptFile) }
                try FileManager.default.copyItem(at: url, to: part)
                DispatchQueue.main.async { self.install(moving: part) }
            } catch {
                try? FileManager.default.removeItem(at: part)
                DispatchQueue.main.async {
                    self.problem = "ما قدرت أستعمل هذا الملف. لازم يكون ملف نموذج كامل بصيغة GGUF، ويكون في مساحة كافية."
                    self.refresh()
                }
            }
        }
    }

    private func install(moving source: URL) {
        do {
            if FileManager.default.fileExists(atPath: file.path) { try FileManager.default.removeItem(at: file) }
            try FileManager.default.moveItem(at: source, to: file)
            var target = file
            var values = URLResourceValues()
            values.isExcludedFromBackup = true
            try target.setResourceValues(values)
        } catch {
            problem = "ما قدرت أحفظ النموذج: \(error.localizedDescription)"
        }
        refresh()
    }

    func delete() {
        try? FileManager.default.removeItem(at: file)
        try? FileManager.default.removeItem(at: resumeFile)
        refresh()
    }
}
