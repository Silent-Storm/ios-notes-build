import CommonCrypto
import CryptoKit
import Foundation
import SwiftUI
import UniformTypeIdentifiers

/// One encrypted file with her memories, the conversation and the settings.
/// Layout: mark + 16 bytes salt + AES-GCM box. A wrong password or a damaged file fails the check and changes nothing.
enum Backup {
    private static let mark = Data((Persona.id.uppercased() + "1").utf8)

    static func seal(_ content: Data, password: String) throws -> Data {
        var salt = Data(count: 16)
        let status = salt.withUnsafeMutableBytes { SecRandomCopyBytes(kSecRandomDefault, 16, $0.baseAddress!) }
        guard status == errSecSuccess else { throw MindError(errorDescription: "ما قدرت أعمل النسخة") }
        guard let box = try AES.GCM.seal(content, using: key(password, salt)).combined else {
            throw MindError(errorDescription: "ما قدرت أعمل النسخة")
        }
        return mark + salt + box
    }

    static func open(_ file: Data, password: String) throws -> Data {
        let file = Data(file)
        guard file.count > mark.count + 16, file.prefix(mark.count) == mark else {
            throw MindError(errorDescription: "هذا مش ملف نسخة احتياطية من هالتطبيق")
        }
        let salt = Data(file.dropFirst(mark.count).prefix(16))
        do {
            return try AES.GCM.open(AES.GCM.SealedBox(combined: Data(file.dropFirst(mark.count + 16))), using: key(password, salt))
        } catch {
            throw MindError(errorDescription: "كلمة السر غلط، أو الملف خربان")
        }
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
    let data: Data
    init(data: Data) { self.data = data }
    init(configuration: ReadConfiguration) throws { data = configuration.file.regularFileContents ?? Data() }
    func fileWrapper(configuration: WriteConfiguration) throws -> FileWrapper { FileWrapper(regularFileWithContents: data) }
}
