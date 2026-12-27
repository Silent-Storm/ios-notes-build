import CoreText
import UIKit
import Vision

/// Her pictures, drawn on this device. The brain has to be closed meanwhile: both do not fit in memory.
final class Painter: @unchecked Sendable {
    static let shared = Painter()
    private let queue = DispatchQueue(label: "room.paint", qos: .userInitiated)

    private final class Progress { let send: (String, Int, Int) -> Void; init(_ s: @escaping (String, Int, Int) -> Void) { send = s } }

    func draw(prompt: String, hand: Bool, seed: Int, onProgress: @escaping @Sendable (String, Int, Int) -> Void) async throws -> UIImage {
        try await withCheckedThrowingContinuation { (done: CheckedContinuation<UIImage, Error>) in
            queue.async {
                do { done.resume(returning: try self.run(prompt, hand, seed, onProgress)) } catch { done.resume(throwing: error) }
            }
        }
    }

    func cancel() { room_paint_cancel() }

    private func run(_ prompt: String, _ hand: Bool, _ seed: Int, _ onProgress: @escaping (String, Int, Int) -> Void) throws -> UIImage {
        let files = PartsStore.files
        let paths = ["draw", "read", "vae"].map { key in files.first { $0.key == key }!.url.path }
        var ref: (pixels: [UInt8], width: Int, height: Int)?
        if !hand {
            guard let url = Persona.face, let face = UIImage(contentsOfFile: url.path)?.cgImage else {
                throw MindError(errorDescription: "صورة وجهها ناقصة من التطبيق")
            }
            ref = Self.pixels(face)
        }
        let width = 512, height = 640
        var why = [CChar](repeating: 0, count: 256)
        let box = Unmanaged.passRetained(Progress(onProgress))
        defer { box.release() }
        let raw: UnsafeMutablePointer<UInt8>? = paths[0].withCString { a in paths[1].withCString { b in paths[2].withCString { c in prompt.withCString { p in
            (ref?.pixels ?? []).withUnsafeBufferPointer { r -> UnsafeMutablePointer<UInt8>? in
                var job = room_paint_job(model: a, text_model: b, vae: c, prompt: p, ref: ref == nil ? nil : r.baseAddress, ref_width: Int32(ref?.width ?? 0), ref_height: Int32(ref?.height ?? 0),
                                          width: Int32(width), height: Int32(height), steps: 4, seed: Int64(seed))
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
