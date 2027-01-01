import CoreLocation
import Foundation

/// The world outside, for her nerves: the sky over his town and over hers, and the headlines of the sites he chose on the computer.
/// Only a town's name or its place goes out, and the addresses of those sites. Nothing about him or her.
@MainActor
final class Sky {
    static let shared = Sky()
    struct Site { let name, url: String; let search: Bool }
    struct Line { let title, text, link: String }
    nonisolated static var sites: [Site] {
        (UserDefaults.standard.array(forKey: "sites") as? [JSON] ?? []).compactMap { j in (j["url"] as? String).flatMap { u in u.hasPrefix("https://") ? Site(name: j["name"] as? String ?? "", url: u, search: j["search"] as? Bool ?? true) : nil } }
    }
    private var work: Task<Void, Never>?
    private var at: Double { get { UserDefaults.standard.double(forKey: "sky.at") } set { UserDefaults.standard.set(newValue, forKey: "sky.at") } }

    /// Looked at when the app is open and what she has is older than half an hour.
    func look(now: Bool = false) {
        guard work == nil, ChatModel.shared.internet, now || Date().timeIntervalSince1970 - at > 1800 else { return }
        work = Task { defer { work = nil }
            let n = ChatModel.shared.nerve; var out: JSON = [:]
            for who in ["his", "hers"] { if let town = (n[who] as? JSON)?["city"] as? String, !town.isEmpty, let w = await Self.weather(town) { out[who] = w } }
            let first = await Self.fresh(); if let first { out["news"] = first }
            guard !out.isEmpty else { return }
            _ = try? Mind.shared.call("world", out); at = Date().timeIntervalSince1970
        }
    }

    private nonisolated static func get(_ u: URL?) async -> Data? {
        guard let u, u.scheme == "https" else { return nil }
        var r = URLRequest(url: u); r.timeoutInterval = 12; r.setValue("Mozilla/5.0 (iPhone)", forHTTPHeaderField: "User-Agent")
        guard let (d, a) = try? await URLSession.shared.data(for: r), (a as? HTTPURLResponse)?.statusCode == 200, d.count < 6_000_000 else { return nil }; return d
    }
    private nonisolated static func json(_ base: String, _ q: [String: String]) async -> JSON? {
        var c = URLComponents(string: base)!; c.queryItems = q.map { URLQueryItem(name: $0.key, value: $0.value) }
        return (await get(c.url)).flatMap { try? JSONSerialization.jsonObject(with: $0) as? JSON }
    }
    nonisolated static func weather(_ town: String) async -> JSON? {
        let key = "place." + town; var place = UserDefaults.standard.array(forKey: key) as? [Double]
        if place == nil, let r = await json("https://geocoding-api.open-meteo.com/v1/search", ["name": town, "count": "5", "language": "ar"]), let all = r["results"] as? [JSON] {
            let near = all.first { ["IL", "PS"].contains($0["country_code"] as? String ?? "") } ?? all.first
            if let a = near?["latitude"] as? Double, let b = near?["longitude"] as? Double { place = [a, b] }
        }
        if place == nil, let p = try? await CLGeocoder().geocodeAddressString(town), let l = p.first?.location { place = [l.coordinate.latitude, l.coordinate.longitude] }
        guard let place, place.count == 2 else { return nil }; UserDefaults.standard.set(place, forKey: key)
        guard let r = await json("https://api.open-meteo.com/v1/forecast", ["latitude": "\(place[0])", "longitude": "\(place[1])", "current": "temperature_2m,weather_code,wind_speed_10m", "daily": "weather_code,temperature_2m_max", "timezone": "auto", "forecast_days": "2"]), let c = r["current"] as? JSON else { return nil }
        var o: JSON = ["city": town, "lat": place[0], "lon": place[1]]
        o["temp"] = c["temperature_2m"]; o["sky"] = words((c["weather_code"] as? NSNumber)?.intValue ?? 0, wind: (c["wind_speed_10m"] as? NSNumber)?.doubleValue ?? 0)
        if let d = r["daily"] as? JSON, let k = d["weather_code"] as? [Any], k.count > 1, let t = d["temperature_2m_max"] as? [Any], t.count > 1, let m = t[1] as? NSNumber { o["next"] = words((k[1] as? NSNumber)?.intValue ?? 0, wind: 0) + " \(Int(m.doubleValue.rounded())) درجة" }
        return o
    }
    nonisolated static func words(_ c: Int, wind: Double) -> String {
        switch c { case 0, 1: return wind > 35 ? "هوا قوي" : "صافي"; case 2, 3: return "غيوم"; case 45, 48: return "ضباب"; case 51...57: return "شتا خفيف"; case 61...67, 80...82: return "شتا"; case 71...77, 85, 86: return "ثلج"; case 95...99: return "رعد وشتا"; default: return "غيوم" }
    }

    /// The newest headline that she has not had yet.
    private nonisolated static func fresh() async -> String? {
        var had = UserDefaults.standard.stringArray(forKey: "news.had") ?? []
        for s in sites { for l in await headlines(s).prefix(6) where !had.contains(l.title) { had.append(l.title); UserDefaults.standard.set(Array(had.suffix(80)), forKey: "news.had"); return l.title } }
        return nil
    }
    nonisolated static func headlines(_ s: Site) async -> [Line] { (await get(URL(string: s.url))).map(Feed.read) ?? [] }
    nonisolated static func news(about q: String) async -> [Line] {
        var c = URLComponents(string: "https://news.google.com/rss/search")!; c.queryItems = [URLQueryItem(name: "q", value: q), URLQueryItem(name: "hl", value: "ar"), URLQueryItem(name: "gl", value: "EG"), URLQueryItem(name: "ceid", value: "EG:ar")]
        return (await get(c.url)).map(Feed.read) ?? []
    }
}

/// RSS and Atom, only the titles, a line of text and the link.
final class Feed: NSObject, XMLParserDelegate {
    private var out: [Sky.Line] = [], title = "", text = "", link = "", at = "", inside = false
    static func read(_ d: Data) -> [Sky.Line] { let f = Feed(), p = XMLParser(data: d); p.delegate = f; p.parse(); return f.out }
    private func clean(_ t: String) -> String { t.replacingOccurrences(of: "<[^>]+>", with: " ", options: .regularExpression).replacingOccurrences(of: "&nbsp;", with: " ").replacingOccurrences(of: "\\s+", with: " ", options: .regularExpression).trimmingCharacters(in: .whitespacesAndNewlines) }
    func parser(_ p: XMLParser, didStartElement e: String, namespaceURI: String?, qualifiedName q: String?, attributes a: [String: String] = [:]) { at = e; if e == "item" || e == "entry" { inside = true; title = ""; text = ""; link = "" }; if inside, e == "link", let h = a["href"], link.isEmpty { link = h } }
    func parser(_ p: XMLParser, foundCharacters s: String) { guard inside else { return }; if at == "title" { title += s } else if at == "link" { link += s } else if at == "description" || at == "summary" { text += s } }
    func parser(_ p: XMLParser, foundCDATA d: Data) { self.parser(p, foundCharacters: String(decoding: d, as: UTF8.self)) }
    func parser(_ p: XMLParser, didEndElement e: String, namespaceURI: String?, qualifiedName q: String?) { at = ""; guard e == "item" || e == "entry" else { return }; inside = false; let t = clean(title), l = link.trimmingCharacters(in: .whitespacesAndNewlines); if t.count > 8, l.hasPrefix("http") { out.append(Sky.Line(title: t, text: String(clean(text).prefix(300)), link: l)) } }
}

/// The nerve also rests beside her pictures, in a small file of its own: if the phone's memory is ever emptied, it is read back from there.
enum HerNerve {
    private static var file: URL { URL.applicationSupportDirectory.appending(path: "nerve.json") }
    private static var before: URL { URL.applicationSupportDirectory.appending(path: "nerve-before.json") }
    static func keep(_ j: JSON) { guard let d = try? JSONSerialization.data(withJSONObject: j, options: .sortedKeys), d != (try? Data(contentsOf: file)) else { return }; try? FileManager.default.removeItem(at: before); try? FileManager.default.moveItem(at: file, to: before); try? d.write(to: file, options: [.atomic, .completeFileProtectionUntilFirstUserAuthentication]) }
    private static func read(_ u: URL) -> JSON? { (try? Data(contentsOf: u)).flatMap { try? JSONSerialization.jsonObject(with: $0) as? JSON } }
    static var last: JSON? { read(file) }
    static var previous: JSON? { read(before) }
}
