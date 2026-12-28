import CoreText
import UIKit
import Vision

/// Her pictures, drawn on this device. The brain has to be closed meanwhile: both do not fit in memory.
final class Painter: @unchecked Sendable {
    static let shared = Painter()
    private let queue = DispatchQueue(label: "room.paint", qos: .userInitiated)

    private final class Progress { let send: (String, Int, Int) -> Void; init(_ s: @escaping (String, Int, Int) -> Void) { send = s } }

    /// The whole way of one picture: drawn, every hand drawn again by itself in large, and looked over. Nil when a hand still looks wrong.
    func picture(prompt: String, hand: Bool, seed: Int, onProgress: @escaping @Sendable (String, Int, Int) -> Void) async throws -> UIImage? {
        try await withCheckedThrowingContinuation { (done: CheckedContinuation<UIImage?, Error>) in
            queue.async {
                do {
                    var ref: (pixels: [UInt8], width: Int, height: Int)?
                    if !hand {
                        guard let url = Persona.face, let face = UIImage(contentsOfFile: url.path)?.cgImage else { throw MindError(errorDescription: "صورة وجهها ناقصة من التطبيق") }
                        ref = Self.pixels(face)
                    }
                    let first = try self.run(prompt, ref, 512, 640, seed, onProgress)
                    if hand { done.resume(returning: first); return } // the palm has its own check
                    done.resume(returning: try self.mend(first, seed, onProgress))
                } catch { done.resume(throwing: error) }
            }
        }
    }

    /// In a whole picture a hand has very few pixels, and that is where fingers go wrong. Alone and large it comes out right.
    private func mend(_ image: UIImage, _ seed: Int, _ onProgress: @escaping (String, Int, Int) -> Void) throws -> UIImage? {
        guard var whole = image.cgImage else { return nil }
        let hands = Hands.find(whole)
        guard hands.count <= 2 else { return nil } // one person has two
        for box in hands where Hands.lacksFinger(whole, near: box) { return nil } // large redrawing keeps the count, so the picture itself is drawn anew
        // A hand that is already large and reads well is left as it is; drawing it again only costs him time.
        let poor = hands.filter { !Hands.clear(whole, near: $0) }
        for (i, box) in poor.enumerated() {
            onProgress("hands", i + 1, poor.count)
            let side = min(max(box.width, box.height, 48) * 1.9, CGFloat(min(whole.width, whole.height)))
            let place = CGRect(x: min(max(box.midX - side / 2, 0), CGFloat(whole.width) - side).rounded(), y: min(max(box.midY - side / 2, 0), CGFloat(whole.height) - side).rounded(), width: side.rounded(.down), height: side.rounded(.down))
            guard let part = whole.cropping(to: place), let large = Self.scaled(part, 512, 512) else { continue }
            let old = Self.pixels(large)
            let new = try run("The same photo, unchanged framing, pose, clothes, colors and light. The hand is anatomically correct: exactly four fingers and one thumb, natural proportions, clean separate fingers. Sharp realistic photo", old, 512, 512, seed + i + 1, steps: 2) { _, _, _ in }
            guard let drawn = new.cgImage else { continue }
            let blended = Hands.blend(old: old.pixels, new: Self.pixels(drawn).pixels, size: 512)
            guard let patch = blended.withUnsafeBufferPointer({ Self.image($0.baseAddress!, 512, 512) })?.cgImage else { continue }
            let format = UIGraphicsImageRendererFormat(); format.scale = 1
            let size = CGSize(width: whole.width, height: whole.height), base = UIImage(cgImage: whole), top = UIImage(cgImage: patch)
            let joined = UIGraphicsImageRenderer(size: size, format: format).image { _ in base.draw(in: CGRect(origin: .zero, size: size)); top.draw(in: place) }
            if let c = joined.cgImage { whole = c }
        }
        // Looked over once more: a hand that cannot be read as a whole hand does not leave the phone's studio.
        for box in hands where !Hands.whole(whole, near: box) || Hands.lacksFinger(whole, near: box) { return nil }
        return UIImage(cgImage: whole)
    }

    private static func scaled(_ image: CGImage, _ w: Int, _ h: Int) -> CGImage? {
        let format = UIGraphicsImageRendererFormat(); format.scale = 1
        let size = CGSize(width: w, height: h)
        return UIGraphicsImageRenderer(size: size, format: format).image { _ in UIImage(cgImage: image).draw(in: CGRect(origin: .zero, size: size)) }.cgImage
    }

    func cancel() { room_paint_cancel() }

    private func run(_ prompt: String, _ ref: (pixels: [UInt8], width: Int, height: Int)?, _ width: Int, _ height: Int, _ seed: Int, steps: Int = 4, _ onProgress: @escaping (String, Int, Int) -> Void) throws -> UIImage {
        let files = PartsStore.files
        let paths = ["draw", "read", "vae"].map { key in files.first { $0.key == key }!.url.path }
        var why = [CChar](repeating: 0, count: 256)
        let box = Unmanaged.passRetained(Progress(onProgress))
        defer { box.release() }
        let raw: UnsafeMutablePointer<UInt8>? = paths[0].withCString { a in paths[1].withCString { b in paths[2].withCString { c in prompt.withCString { p in
            (ref?.pixels ?? []).withUnsafeBufferPointer { r -> UnsafeMutablePointer<UInt8>? in
                var job = room_paint_job(model: a, text_model: b, vae: c, prompt: p, ref: ref == nil ? nil : r.baseAddress, ref_width: Int32(ref?.width ?? 0), ref_height: Int32(ref?.height ?? 0),
                                          width: Int32(width), height: Int32(height), steps: Int32(steps), seed: Int64(seed))
                return room_paint(&job, { stage, n, total, user in
                    guard let user, let stage else { return }
                    Unmanaged<Progress>.fromOpaque(user).takeUnretainedValue().send(String(cString: stage), Int(n), Int(total))
                }, box.toOpaque(), &why, Int32(why.count))
            }
        } } } }
        guard let raw else {
            let text = String(cString: why)
            if text == "cancelled" { throw CancellationError() }
            throw MindError(errorDescription: "الصورة ما زبطت: \(text)")
        }
        defer { room_paint_free(raw) }
        guard let image = Self.image(raw, width, height) else { throw MindError(errorDescription: "الصورة ما زبطت") }
        return image
    }

    static func pixels(_ image: CGImage) -> (pixels: [UInt8], width: Int, height: Int) {
        let w = image.width, h = image.height
        var four = [UInt8](repeating: 0, count: w * h * 4)
        four.withUnsafeMutableBytes { bytes in
            CGContext(data: bytes.baseAddress, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4, space: CGColorSpace(name: CGColorSpace.sRGB)!,
                      bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)?.draw(image, in: CGRect(x: 0, y: 0, width: w, height: h))
        }
        var three = [UInt8](repeating: 0, count: w * h * 3)
        for i in 0..<w * h { three[i * 3] = four[i * 4]; three[i * 3 + 1] = four[i * 4 + 1]; three[i * 3 + 2] = four[i * 4 + 2] }
        return (three, w, h)
    }

    private static func image(_ rgb: UnsafePointer<UInt8>, _ w: Int, _ h: Int) -> UIImage? {
        let data = Data(bytes: rgb, count: w * h * 3) as CFData
        guard let provider = CGDataProvider(data: data),
              let cg = CGImage(width: w, height: h, bitsPerComponent: 8, bitsPerPixel: 24, bytesPerRow: w * 3, space: CGColorSpace(name: CGColorSpace.sRGB)!,
                               bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.none.rawValue), provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent) else { return nil }
        return UIImage(cgImage: cg)
    }
}

/// Where the hands are, and whether they look whole.
enum Hands {
    /// Boxes in pixels, from the top left. Small hands are missed in a whole picture, so enlarged parts are searched too.
    static func find(_ image: CGImage) -> [CGRect] {
        let w = CGFloat(image.width), h = CGFloat(image.height)
        var views = [CGRect(x: 0, y: 0, width: w, height: h)]
        for x in [0, w / 4, w / 2] { for y in [0, h / 4, h / 2] { views.append(CGRect(x: x, y: y, width: w / 2, height: h / 2)) } }
        var found: [CGRect] = []
        for v in views {
            guard let part = image.cropping(to: v) else { continue }
            for hand in look(part) {
                let xs = hand.map { v.minX + $0.x * v.width }, ys = hand.map { v.minY + (1 - $0.y) * v.height }
                guard let a = xs.min(), let b = xs.max(), let c = ys.min(), let d = ys.max(), b - a > 6, d - c > 6 else { continue }
                let box = CGRect(x: a, y: c, width: b - a, height: d - c)
                let known = found.contains { o in let i = o.intersection(box); return !i.isNull && i.width * i.height > 0.35 * min(o.width * o.height, box.width * box.height) }
                if !known { found.append(box) }
            }
        }
        return found
    }

    /// The hand near this place still reads as one, with most of its joints.
    static func whole(_ image: CGImage, near box: CGRect) -> Bool {
        let side = max(box.width, box.height) * 2.2
        let place = CGRect(x: box.midX - side / 2, y: box.midY - side / 2, width: side, height: side).intersection(CGRect(x: 0, y: 0, width: image.width, height: image.height))
        guard let part = image.cropping(to: place) else { return true }
        return !look(part).isEmpty
    }

    /// From the wrist to the middle knuckle at least 45 points, with nearly every joint seen: drawn well the first time.
    static func clear(_ image: CGImage, near box: CGRect) -> Bool {
        let side = max(box.width, box.height) * 2.2
        let place = CGRect(x: box.midX - side / 2, y: box.midY - side / 2, width: side, height: side).intersection(CGRect(x: 0, y: 0, width: image.width, height: image.height))
        guard let part = image.cropping(to: place) else { return false }
        let request = VNDetectHumanHandPoseRequest()
        request.maximumHandCount = 2
        try? VNImageRequestHandler(cgImage: part).perform([request])
        guard let found = request.results, found.count == 1, let p = try? found[0].recognizedPoints(.all), let a = p[.wrist], let b = p[.middleMCP], a.confidence > 0.5, b.confidence > 0.5 else { return false }
        let far = hypot((a.location.x - b.location.x) * CGFloat(part.width), (a.location.y - b.location.y) * CGFloat(part.height))
        return far >= 45 && p.values.filter { $0.confidence > 0.5 }.count >= 19
    }

    /// An open hand with three clear, stretched fingers and a fourth the finder has to guess at.
    static func lacksFinger(_ image: CGImage, near box: CGRect) -> Bool {
        let side = max(box.width, box.height) * 2.6
        let place = CGRect(x: box.midX - side / 2, y: box.midY - side / 2, width: side, height: side).intersection(CGRect(x: 0, y: 0, width: image.width, height: image.height))
        return missing(image) || (image.cropping(to: place).map(missing) ?? false)
    }

    private static func missing(_ image: CGImage) -> Bool {
        let request = VNDetectHumanHandPoseRequest()
        request.maximumHandCount = 4
        try? VNImageRequestHandler(cgImage: image).perform([request])
        let w = CGFloat(image.width), h = CGFloat(image.height)
        let fingers: [(VNHumanHandPoseObservation.JointName, VNHumanHandPoseObservation.JointName)] = [(.indexMCP, .indexTip), (.middleMCP, .middleTip), (.ringMCP, .ringTip), (.littleMCP, .littleTip)]
        return (request.results ?? []).contains { hand in
            guard hand.confidence > 0.4, let p = try? hand.recognizedPoints(.all), let wrist = p[.wrist]?.location, let middle = p[.middleMCP]?.location else { return false }
            func far(_ a: CGPoint) -> CGFloat { hypot((a.x - wrist.x) * w, (a.y - wrist.y) * h) }
            guard far(middle) >= 30 else { return false }
            var clear = 0, guessed = 0
            for (root, end) in fingers {
                guard let a = p[root], let b = p[end] else { return false }
                if b.confidence < 0.6 { guessed += 1 } else if b.confidence >= 0.85, far(b.location) > 1.45 * far(a.location) { clear += 1 }
            }
            return clear == 3 && guessed == 1
        }
    }

    private static func look(_ image: CGImage) -> [[CGPoint]] {
        let request = VNDetectHumanHandPoseRequest()
        request.maximumHandCount = 4
        try? VNImageRequestHandler(cgImage: image).perform([request])
        return (request.results ?? []).compactMap { hand in
            guard hand.confidence > 0.4, let points = try? hand.recognizedPoints(.all) else { return nil }
            let sure = points.values.filter { $0.confidence > 0.3 }.map(\.location)
            return sure.count >= 10 ? sure : nil // a hand around a cup hides some of its joints
        }
    }

    /// The new hand in the old picture: colours matched along the edge, and no visible border.
    static func blend(old: [UInt8], new: [UInt8], size n: Int) -> [UInt8] {
        var out = old
        let edge = n / 8
        var shift = [Float](repeating: 0, count: 3), count: Float = 0
        for y in stride(from: 0, to: n, by: 2) { for x in stride(from: 0, to: n, by: 2) where x < edge || y < edge || x >= n - edge || y >= n - edge {
            let i = (y * n + x) * 3
            for c in 0..<3 { shift[c] += Float(old[i + c]) - Float(new[i + c]) }
            count += 1
        } }
        for c in 0..<3 { shift[c] /= max(count, 1) }
        let start = Float(n) * 0.07, full = Float(n) * 0.19
        for y in 0..<n { for x in 0..<n {
            let near = Float(min(x, y, n - 1 - x, n - 1 - y))
            let t = min(1, max(0, (near - start) / (full - start))), a = t * t * (3 - 2 * t)
            guard a > 0 else { continue }
            let i = (y * n + x) * 3
            for c in 0..<3 { out[i + c] = UInt8(min(255, max(0, Float(old[i + c]) * (1 - a) + (Float(new[i + c]) + shift[c]) * a).rounded())) }
        } }
        return out
    }
}

/// Finds a palm and writes on it like pen on skin. The drawing model cannot write Arabic.
enum Palm {
    struct Found { let center: CGPoint; let up: CGVector; let width: CGFloat; let confidence: Float }

    /// Nil when no complete hand is seen; the picture is then drawn again.
    static func find(_ image: UIImage) -> Found? {
        guard let cg = image.cgImage else { return nil }
        let request = VNDetectHumanHandPoseRequest()
        request.maximumHandCount = 2
        try? VNImageRequestHandler(cgImage: cg).perform([request])
        guard let hands = request.results, hands.count == 1, let points = try? hands[0].recognizedPoints(.all), points.count == 21,
              points.values.filter({ $0.confidence > 0.3 }).count >= 19 else { return nil }
        let size = image.size
        func at(_ j: VNHumanHandPoseObservation.JointName) -> CGPoint { let p = points[j]!; return CGPoint(x: p.location.x * size.width, y: (1 - p.location.y) * size.height) }
        let all = [at(.wrist), at(.indexMCP), at(.middleMCP), at(.ringMCP), at(.littleMCP)]
        let center = CGPoint(x: all.map(\.x).reduce(0, +) / 5, y: all.map(\.y).reduce(0, +) / 5)
        return Found(center: center, up: CGVector(dx: all[2].x - all[0].x, dy: all[2].y - all[0].y),
                     width: hypot(all[1].x - all[4].x, all[1].y - all[4].y), confidence: hands[0].confidence)
    }

    static func write(_ word: String, on image: UIImage, at palm: Found) -> UIImage {
        if let url = Bundle.main.url(forResource: "hand", withExtension: "ttf") { CTFontManagerRegisterFontsForURL(url as CFURL, .process, nil) }
        let name = Bundle.main.url(forResource: "hand", withExtension: "ttf").flatMap { CTFontManagerCreateFontDescriptorsFromURL($0 as CFURL) as? [CTFontDescriptor] }?.first
            .flatMap { CTFontDescriptorCopyAttribute($0, kCTFontNameAttribute) as? String }
        let ink = UIColor(red: 0.16, green: 0.22, blue: 0.47, alpha: 0.86)
        func text(_ size: CGFloat) -> NSAttributedString {
            NSAttributedString(string: word, attributes: [.font: name.flatMap { UIFont(name: $0, size: size) } ?? .systemFont(ofSize: size), .foregroundColor: ink])
        }
        let probe = text(100).size()
        let size = 100 * min(palm.width * 0.75 / max(probe.width, 1), palm.width * 0.6 / max(probe.height, 1))
        let line = text(size), box = line.size()
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        return UIGraphicsImageRenderer(size: image.size, format: format).image { r in
            image.draw(at: .zero)
            r.cgContext.translateBy(x: palm.center.x, y: palm.center.y)
            r.cgContext.rotate(by: atan2(palm.up.dx, -palm.up.dy))
            r.cgContext.setBlendMode(.multiply)
            line.draw(at: CGPoint(x: -box.width / 2, y: -box.height / 2))
        }
    }
}
