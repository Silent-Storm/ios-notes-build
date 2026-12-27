import Foundation

/// Who lives in this app. Read from her.json beside the program; without it the app is an empty chat.
enum Persona {
    static let file: JSON = Bundle.main.url(forResource: "her", withExtension: "json")
        .flatMap { try? Data(contentsOf: $0) }.flatMap { (try? JSONSerialization.jsonObject(with: $0)) as? JSON } ?? [:]
    static let name = file["name"] as? String ?? "محادثة"
    /// Part of the file names on this device. It never changes, or her memories would not be found.
    static let id = file["id"] as? String ?? "app"
    static let character = file["character"] as? JSON
    static let face = Bundle.main.url(forResource: "face", withExtension: "png")
}
