import Foundation

struct Found {
    let kind, title, more, link, source: String
    let image: URL?
    let extraLink: String?
    var json: JSON { ["kind": kind, "title": title, "more": more] }
}

/// Looks things up for her: songs in Apple's public catalogue, pictures on Wikimedia Commons, facts on Arabic Wikipedia.
/// Only the search words are sent. No account, no key, no cookies.
enum Finder {
    private static let session: URLSession = {
        let c = URLSessionConfiguration.ephemeral
        c.timeoutIntervalForRequest = 12
        c.httpAdditionalHeaders = ["User-Agent": "Room/0.4 (personal iPhone app)"]
        c.httpCookieAcceptPolicy = .never
        return URLSession(configuration: c)
    }()

    static func find(kind: String, query: String, seed: Int) async throws -> Found? {
        switch kind {
        case "song": return try await song(query, seed)
        case "picture": return try await picture(query, seed)
        default: return try await fact(query)
        }
    }

    static func load(_ url: URL) async -> Data? {
        guard url.scheme == "https", let (data, r) = try? await session.data(from: url), (r as? HTTPURLResponse)?.statusCode == 200, data.count < 15_000_000 else { return nil }
        return data
    }

    private static func get(_ base: String, _ items: [String: String]) async throws -> JSON {
        var c = URLComponents(string: base)!
        c.queryItems = items.map { URLQueryItem(name: $0.key, value: $0.value) }
        let (data, response) = try await session.data(from: c.url!)
        guard (response as? HTTPURLResponse)?.statusCode == 200 else { throw URLError(.badServerResponse) }
        return try JSONSerialization.jsonObject(with: data) as? JSON ?? [:]
    }

    private static func song(_ query: String, _ seed: Int) async throws -> Found? {
        let r = try await get("https://itunes.apple.com/search", ["term": query, "media": "music", "entity": "song", "limit": "25", "country": "AE", "explicit": "No"])
        let list = r["results"] as? [JSON] ?? []
        guard !list.isEmpty else { return nil }
        let s = list[seed % list.count]
        guard let name = s["trackName"] as? String, let artist = s["artistName"] as? String, let link = s["trackViewUrl"] as? String else { return nil }
        var tube = URLComponents(string: "https://www.youtube.com/results")!
        tube.queryItems = [URLQueryItem(name: "search_query", value: "\(name) \(artist)")]
        let art = (s["artworkUrl100"] as? String)?.replacingOccurrences(of: "100x100", with: "600x600")
        return Found(kind: "song", title: "\(name)، \(artist)", more: "", link: tube.url!.absoluteString, source: "يوتيوب", image: art.flatMap(URL.init(string:)), extraLink: link)
    }

    private static func picture(_ query: String, _ seed: Int) async throws -> Found? {
        let r = try await get("https://commons.wikimedia.org/w/api.php", [
            "action": "query", "format": "json", "generator": "search", "gsrsearch": "\(query) filetype:bitmap", "gsrnamespace": "6", "gsrlimit": "20",
            "prop": "imageinfo", "iiprop": "url|mime|extmetadata", "iiurlwidth": "900"])
        let pages = ((r["query"] as? JSON)?["pages"] as? JSON)?.values.compactMap { $0 as? JSON }.sorted { ($0["index"] as? Int ?? 0) < ($1["index"] as? Int ?? 0) } ?? []
        let good = pages.compactMap { p -> Found? in
            guard let info = (p["imageinfo"] as? [JSON])?.first, info["mime"] as? String == "image/jpeg", let thumb = info["thumburl"] as? String, let link = info["descriptionurl"] as? String else { return nil }
            let title = (p["title"] as? String ?? "").replacingOccurrences(of: "File:", with: "").replacingOccurrences(of: #"\.\w+$"#, with: "", options: .regularExpression).replacingOccurrences(of: "_", with: " ")
            return Found(kind: "picture", title: title, more: "", link: link, source: "ويكيميديا كومنز", image: URL(string: thumb), extraLink: nil)
        }
        return good.isEmpty ? nil : good[seed % good.count]
    }

    private static func fact(_ query: String) async throws -> Found? {
        let r = try await get("https://ar.wikipedia.org/w/api.php", [
            "action": "query", "format": "json", "generator": "search", "gsrsearch": query, "gsrlimit": "1", "prop": "extracts|pageimages|info",
            "exintro": "1", "explaintext": "1", "exchars": "500", "piprop": "thumbnail", "pithumbsize": "800", "inprop": "url"])
        guard let p = ((r["query"] as? JSON)?["pages"] as? JSON)?.values.first as? JSON, let title = p["title"] as? String, let link = p["fullurl"] as? String else { return nil }
        let image = (p["thumbnail"] as? JSON)?["source"] as? String
        return Found(kind: "fact", title: title, more: p["extract"] as? String ?? "", link: link, source: "ويكيبيديا", image: image.flatMap(URL.init(string:)), extraLink: nil)
    }
}
