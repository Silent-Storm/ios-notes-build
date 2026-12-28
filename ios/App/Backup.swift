import CommonCrypto
import CryptoKit
import Foundation
import SwiftUI
import UniformTypeIdentifiers

/// One encrypted file with her memories, the conversation, the settings and every picture and recording.
/// Since 0.5.2: mark "…2" + 16 bytes salt + pieces, each 4 bytes of length and an AES-GCM box. The first piece is a list, the pictures follow
/// in slices, so a big album neither fills the memory nor stays behind. Files of the first kind are still read.
/// A wrong password or a damaged file fails the check and changes nothing.
enum Backup {
    private static let first = Data((Persona.id.uppercased() + "1").utf8), second = Data((Persona.id.uppercased() + "2").utf8)
    private static let slice = 4_000_000

    static func write(_ content: Data, files: [(name: String, url: URL)], to target: URL, password: String) throws {
        var salt = Data(count: 16)
        guard salt.withUnsafeMutableBytes({ SecRandomCopyBytes(kSecRandomDefault, 16, $0.baseAddress!) }) == errSecSuccess else { throw MindError(errorDescription: "ما قدرت أعمل النسخة") }
        let key = try key(password, salt)
        let sizes = files.map { f in ((try? FileManager.default.attributesOfItem(atPath: f.url.path)[.size] as? Int) ?? 0) ?? 0 }
        let need = sizes.reduce(content.count, +) + 20_000_000
        if let room = try? target.deletingLastPathComponent().resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey]).volumeAvailableCapacityForImportantUsage, room < Int64(need) {
            throw MindError(errorDescription: "ما في مساحة كافية للنسخة. بدها تقريبًا \(need / 1_000_000) ميجا.")
        }
        FileManager.default.createFile(atPath: target.path, contents: nil, attributes: [.protectionKey: FileProtectionType.complete])
        let out = try FileHandle(forWritingTo: target); defer { try? out.close() }
        try out.write(contentsOf: second + salt)
        var number: UInt64 = 0
        func put(_ piece: Data) throws { // the place of each piece is sealed with it, so none can be moved or left out
            guard let box = try AES.GCM.seal(piece, using: key, authenticating: Data("\(number)".utf8)).combined else { throw MindError(errorDescription: "ما قدرت أعمل النسخة") }
            number += 1
            var n = UInt32(box.count).littleEndian; try out.write(contentsOf: Data(bytes: &n, count: 4) + box)
        }
        let list: JSON = ["content": content.count, "files": zip(files, sizes).map { ["name": $0.name, "size": $1] as JSON }]
        try put(JSONSerialization.data(withJSONObject: list))
        var at = 0
        while at < content.count { try put(content.subdata(in: at..<min(content.count, at + slice))); at += slice }
        for (f, size) in zip(files, sizes) where size > 0 {
            let from = try FileHandle(forReadingFrom: f.url); defer { try? from.close() }
            var left = size
            while left > 0 { try autoreleasepool { let d = try from.read(upToCount: min(slice, left)) ?? Data(); guard !d.isEmpty else { throw MindError(errorDescription: "ملف تغيّر وإحنا بنعمل النسخة. جرّب كمان مرة.") }; try put(d); left -= d.count } }
        }
    }

    /// Gives back the content; every file is written into `folder` as it is read.
    static func read(_ source: URL, password: String, into folder: URL) throws -> Data {
        let from = try FileHandle(forReadingFrom: source); defer { try? from.close() }
        let head = try from.read(upToCount: second.count + 16) ?? Data()
        guard head.count == second.count + 16, head.prefix(second.count) == second else { return try open(Data(contentsOf: source, options: .mappedIfSafe), password: password) }
        let key = try key(password, Data(head.suffix(16))); var number: UInt64 = 0
        func next() throws -> Data {
            guard let l = try from.read(upToCount: 4), l.count == 4 else { throw MindError(errorDescription: "الملف ناقص") }
            let n = Int(l.reduce((UInt32(0), UInt32(0))) { ($0.0 | UInt32($1) << (8 * $0.1), $0.1 + 1) }.0)
            guard n > 28, n < slice + 1_000, let box = try from.read(upToCount: n), box.count == n else { throw MindError(errorDescription: "الملف ناقص") }
            do { let d = try AES.GCM.open(AES.GCM.SealedBox(combined: box), using: key, authenticating: Data("\(number)".utf8)); number += 1; return d } catch { throw MindError(errorDescription: number == 0 ? "كلمة السر غلط، أو الملف خربان" : "الملف خربان") }
        }
        guard let list = try JSONSerialization.jsonObject(with: next()) as? JSON, let size = list["content"] as? Int, let files = list["files"] as? [JSON] else { throw MindError(errorDescription: "الملف خربان") }
        var content = Data(); while content.count < size { content += try next() }
        for f in files {
            guard let name = f["name"] as? String, !name.contains("/"), !name.hasPrefix("."), let size = f["size"] as? Int else { throw MindError(errorDescription: "الملف خربان") }
            let target = folder.appending(path: name); FileManager.default.createFile(atPath: target.path, contents: nil, attributes: [.protectionKey: FileProtectionType.completeUntilFirstUserAuthentication])
            let out = try FileHandle(forWritingTo: target); defer { try? out.close() }
            var left = size; while left > 0 { try autoreleasepool { let d = try next(); try out.write(contentsOf: d); left -= d.count } }
        }
        return content
    }

    /// The first kind of file, from before 0.5.2.
    static func open(_ file: Data, password: String) throws -> Data {
        guard file.count > first.count + 16, file.prefix(first.count) == first else { throw MindError(errorDescription: "هذا مش ملف نسخة احتياطية من هالتطبيق") }
        let salt = Data(file.dropFirst(first.count).prefix(16))
        do { return try AES.GCM.open(AES.GCM.SealedBox(combined: Data(file.dropFirst(first.count + 16))), using: key(password, salt)) } catch { throw MindError(errorDescription: "كلمة السر غلط، أو الملف خربان") }
    }

    private static func key(_ password: String, _ salt: Data) throws -> SymmetricKey {
        var out = [UInt8](repeating: 0, count: 32)
        let bytes = Array(password.utf8).map { CChar(bitPattern: $0) }
        let status = CCKeyDerivationPBKDF(CCPBKDFAlgorithm(kCCPBKDF2), bytes, bytes.count, Array(salt), salt.count,
                                          CCPseudoRandomAlgorithm(kCCPRFHmacAlgSHA256), 300_000, &out, out.count)
        guard status == kCCSuccess else { throw MindError(errorDescription: "كلمة السر مش مقبولة") }
        return SymmetricKey(data: out)
    }
}

struct BackupFile: FileDocument {
    static var readableContentTypes: [UTType] { [.data] }
    let url: URL
    init(url: URL) { self.url = url }
    init(configuration: ReadConfiguration) throws { throw MindError(errorDescription: "—") }
    func fileWrapper(configuration: WriteConfiguration) throws -> FileWrapper { try FileWrapper(url: url) }
}
