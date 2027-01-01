import Foundation

struct Found {
    let kind, title, more, link, source: String
    let image: URL?
    let extraLink: String?
    var preview: URL? = nil
    var json: JSON { ["kind": kind, "title": title, "more": more] }
}

/// Looks things up for her: songs in Apple's public catalogue, pictures on Openverse and Wikimedia Commons, facts on Arabic Wikipedia.
/// Only the search words are sent. No account, no key, no cookies.
enum Finder {
    private static let session: URLSession = {
        let c = URLSessionConfiguration.ephemeral
        c.timeoutIntervalForRequest = 12
        c.httpAdditionalHeaders = ["User-Agent": "Room/0.5.2 (personal iPhone app)"]
        c.httpCookieAcceptPolicy = .never
        return URLSession(configuration: c)
    }()

    static func find(kind: String, query: String, seed: Int) async throws -> Found? {
        switch kind {
        case "song": return try await song(query, seed)
        case "picture": return try await picture(query, seed)
        case "video": return video(query)
        default: return await anything(query)
        }
    }

    static func load(_ url: URL) async -> Data? {
        guard url.scheme == "https", let (data, r) = try? await session.data(from: url), (r as? HTTPURLResponse)?.statusCode == 200, data.count < 15_000_000 else { return nil }
        return data
    }

    /// A fact while he waits: a few seconds, or none.
    static func quickly(_ query: String, seconds: Double = 3.5) async -> Found? {
        await withTaskGroup(of: Found?.self) { g in
            g.addTask { try? await fact(query) }
            g.addTask { try? await Task.sleep(for: .seconds(seconds)); return nil }
            let first = await g.next() ?? nil; g.cancelAll(); return first
        }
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
        return Found(kind: "song", title: "\(name)، \(artist)", more: "", link: link, source: "Apple Music", image: art.flatMap(URL.init(string:)), extraLink: tube.url!.absoluteString, preview: (s["previewUrl"] as? String).flatMap(URL.init(string:)))
    }

    /// Both places are asked at once. The best of each come first in turn, so "another one" is the next good one and not a repeat.
    private static func picture(_ query: String, _ seed: Int) async throws -> Found? {
        let all = await candidates(query)
        guard !all.isEmpty else { return nil }
        let f = all[seed % all.count]
        return Found(kind: f.kind, title: f.title, more: "", link: f.link, source: f.source, image: f.image, extraLink: google(query))
    }

    /// Up to four that really are what he asked for, to choose from. Empty when nothing is.
    static func pictures(_ query: String, from: Int) async throws -> [Found] {
        let all = await candidates(query); guard !all.isEmpty else { return [] }
        let start = from % all.count
        return (0..<min(4, all.count)).map { all[(start + $0) % all.count] }.map { Found(kind: $0.kind, title: $0.title, more: "", link: $0.link, source: $0.source, image: $0.image, extraLink: google(query)) }
    }

    private static func google(_ query: String) -> String {
        var g = URLComponents(string: "https://www.google.com/search")!
        g.queryItems = [URLQueryItem(name: "tbm", value: "isch"), URLQueryItem(name: "q", value: query)]
        return g.url!.absoluteString
    }

    /// The best of both places in turn. One that shares no word with the wish is left out: rather nothing than something else.
    private static func candidates(_ query: String) async -> [Found] {
        func fits(_ f: Found, _ q: String) -> Bool {
            let words = q.lowercased().split(separator: " ").filter { $0.count > 3 }.map { String($0.prefix(5)) }, about = (f.title + " " + f.more).lowercased()
            return words.isEmpty || words.contains { about.contains($0) }
        }
        var tries = [query]; let words = query.split(separator: " "); if words.count > 2 { tries.append(words.prefix(2).joined(separator: " ")) } // too exact a wish finds nothing
        for q in tries {
            async let a = try? openverse(q)
            async let b = try? commons(q)
            let one = (await a ?? []).filter { fits($0, q) }, two = (await b ?? []).filter { fits($0, q) }
            var all: [Found] = []
            for i in 0..<max(one.count, two.count) { if i < one.count { all.append(one[i]) }; if i < two.count { all.append(two[i]) } }
            if !all.isEmpty { return all }
        }
        return []
    }

    private static func commons(_ query: String) async throws -> [Found] {
        let r = try await get("https://commons.wikimedia.org/w/api.php", [
            "action": "query", "format": "json", "generator": "search", "gsrsearch": "\(query) filetype:bitmap", "gsrnamespace": "6", "gsrlimit": "20",
            "prop": "imageinfo", "iiprop": "url|mime|extmetadata", "iiurlwidth": "900"])
        let pages = ((r["query"] as? JSON)?["pages"] as? JSON)?.values.compactMap { $0 as? JSON }.sorted { ($0["index"] as? Int ?? 0) < ($1["index"] as? Int ?? 0) } ?? []
        let good = pages.compactMap { p -> Found? in
            guard let info = (p["imageinfo"] as? [JSON])?.first, info["mime"] as? String == "image/jpeg", let thumb = info["thumburl"] as? String, let link = info["descriptionurl"] as? String else { return nil }
            let title = (p["title"] as? String ?? "").replacingOccurrences(of: "File:", with: "").replacingOccurrences(of: #"\.\w+$"#, with: "", options: .regularExpression).replacingOccurrences(of: "_", with: " ")
            return Found(kind: "picture", title: title, more: "", link: link, source: "ويكيميديا كومنز", image: URL(string: thumb), extraLink: nil)
        }
        return good
    }

    /// Photographs under open licences from many collections. Works without an account, a few searches a minute.
    private static func openverse(_ query: String) async throws -> [Found] {
        let r = try await get("https://api.openverse.org/v1/images/", ["q": query, "page_size": "20", "category": "photograph", "mature": "false"])
        return (r["results"] as? [JSON] ?? []).compactMap { p -> Found? in
            guard let thumb = p["thumbnail"] as? String, let link = p["foreign_landing_url"] as? String, p["mature"] as? Bool != true, (p["width"] as? Int ?? 0) >= 800 else { return nil }
            let tags = (p["tags"] as? [JSON] ?? []).compactMap { $0["name"] as? String }.joined(separator: " ")
            return Found(kind: "picture", title: p["title"] as? String ?? query, more: tags, link: link, source: p["source"] as? String ?? "Openverse", image: URL(string: thumb), extraLink: nil)
        }
    }

    /// What is left of a question when the asking is taken off: "ابحثيلي عن محل كوتشوك" -> "محل كوتشوك".
    static func topic(_ text: String) -> String {
        let off: Set<String> = ["ابحثيلي", "ابحثي", "دوريلي", "دوري", "شوفيلي", "شوفي", "جيبيلي", "لاقيلي", "على", "عالنت", "بالنت", "النت", "من", "عن", "لي", "حبيبتي", "لو", "سمحتي", "ممكن", "بدي", "بجوجل", "جوجل", "هسا", "هلأ", "بالله", "يا", "إذا", "بتقدري", "تبحثي", "تدوري", "معلومات", "شو", "اعرفي"]
        let w = text.replacingOccurrences(of: "؟", with: " ").replacingOccurrences(of: "،", with: " ").split(whereSeparator: { $0.isWhitespace }).map(String.init)
        var a = 0, z = w.count; while a < z, off.contains(w[a]) { a += 1 }; while z > a, off.contains(w[z - 1]) { z -= 1 }
        return w[a..<z].prefix(9).joined(separator: " ")
    }
    /// His own sites first, then the encyclopedia, then today's news; and the door to Google when none of them knows.
    private static func anything(_ query: String) async -> Found? {
        let words = query.split(separator: " ").map(String.init).filter { $0.count > 2 }
        func close(_ t: String) -> Bool { words.isEmpty || words.filter { t.contains($0.hasPrefix("ال") ? String($0.dropFirst(2)) : $0) }.count * 2 >= words.count }
        for site in Sky.sites where site.search { if let hit = await Sky.headlines(site).first(where: { close($0.title) }) { return Found(kind: "fact", title: hit.title, more: hit.text, link: hit.link, source: site.name, image: nil, extraLink: web(query)) } }
        if let f = try? await fact(query), close(f.title + " " + f.more) { return f }
        if let n = await Sky.news(about: query).first(where: { close($0.title) }) { return Found(kind: "fact", title: n.title, more: n.text, link: n.link, source: "أخبار", image: nil, extraLink: web(query)) }
        return Found(kind: "fact", title: "نتايج البحث: \(query)", more: "", link: web(query), source: "Google", image: nil, extraLink: nil)
    }
    static func web(_ query: String) -> String { var g = URLComponents(string: "https://www.google.com/search")!; g.queryItems = [URLQueryItem(name: "q", value: query)]; return g.url!.absoluteString }
    private static func video(_ query: String) -> Found? {
        var t = URLComponents(string: "https://www.youtube.com/results")!; t.queryItems = [URLQueryItem(name: "search_query", value: query)]
        return Found(kind: "video", title: query, more: "", link: t.url!.absoluteString, source: "YouTube", image: nil, extraLink: nil)
    }

    private static func fact(_ query: String) async throws -> Found? {
        let r = try await get("https://ar.wikipedia.org/w/api.php", [
            "action": "query", "format": "json", "generator": "search", "gsrsearch": query, "gsrlimit": "1", "redirects": "1", "prop": "extracts|pageimages|info",
            "exintro": "1", "explaintext": "1", "exchars": "500", "piprop": "thumbnail", "pithumbsize": "800", "inprop": "url"])
        guard let p = ((r["query"] as? JSON)?["pages"] as? JSON)?.values.first as? JSON, let title = p["title"] as? String, let link = p["fullurl"] as? String else { return nil }
        let image = (p["thumbnail"] as? JSON)?["source"] as? String
        return Found(kind: "fact", title: title, more: p["extract"] as? String ?? "", link: link, source: "ويكيبيديا", image: image.flatMap(URL.init(string:)), extraLink: nil)
    }
}
