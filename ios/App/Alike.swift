import UIKit
import Vision

/// What the iPhone itself can tell about a picture, without any brain and without the net: the words written on it, and whether it resembles one he sent before and gave a name.
enum Alike {
    static func words(_ image: UIImage) -> String {
        guard let c = image.cgImage else { return "" }
        let r = VNRecognizeTextRequest(); r.recognitionLevel = .accurate
        let can = (try? r.supportedRecognitionLanguages()) ?? []; let want = ["ar", "he", "en"].compactMap { w in can.first { $0 == w || $0.hasPrefix(w + "-") } }; if !want.isEmpty { r.recognitionLanguages = want }
        guard (try? VNImageRequestHandler(cgImage: c, orientation: turn(image)).perform([r])) != nil else { return "" }
        return (r.results ?? []).compactMap { $0.topCandidates(1).first }.filter { $0.confidence >= 0.5 && $0.string.count > 1 }.prefix(12).map(\.string).joined(separator: "، ")
    }

    private static var folder: URL { let u = Media.folder.appending(path: "prints", directoryHint: .isDirectory); try? FileManager.default.createDirectory(at: u, withIntermediateDirectories: true); return u }
    /// Two dishes can look alike, so only what is really close counts. People are never matched.
    static let near: Float = 0.68
    static func nearest(_ file: String, _ image: UIImage, among known: [(String, String)]) -> String? {
        guard let mine = mark(file, image) else { return nil }
        var best: (Float, String)?
        for (f, name) in known.prefix(300) where f != file {
            guard let other = mark(f, nil) else { continue }
            var d: Float = 9; guard (try? mine.computeDistance(&d, to: other)) != nil else { continue }
            if d < best?.0 ?? near { best = (d, name) }
        }
        return best?.1
    }
    private static func mark(_ file: String, _ image: UIImage?) -> VNFeaturePrintObservation? {
        let u = folder.appending(path: file + ".print")
        if let d = try? Data(contentsOf: u) { return d.isEmpty ? nil : try? NSKeyedUnarchiver.unarchivedObject(ofClass: VNFeaturePrintObservation.self, from: d) }
        guard let image = image ?? UIImage(contentsOfFile: Media.url(file).path), let c = image.cgImage else { return nil }
        let faces = VNDetectFaceRectanglesRequest(), r = VNGenerateImageFeaturePrintRequest()
        guard (try? VNImageRequestHandler(cgImage: c, orientation: turn(image)).perform([faces, r])) != nil else { return nil }
        guard (faces.results ?? []).isEmpty, let p = r.results?.first else { try? Data().write(to: u); return nil }
        if let d = try? NSKeyedArchiver.archivedData(withRootObject: p, requiringSecureCoding: true) { try? d.write(to: u) }
        return p
    }
    private static func turn(_ i: UIImage) -> CGImagePropertyOrientation {
        switch i.imageOrientation { case .down: return .down; case .left: return .left; case .right: return .right; case .upMirrored: return .upMirrored; case .downMirrored: return .downMirrored; case .leftMirrored: return .leftMirrored; case .rightMirrored: return .rightMirrored; default: return .up }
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
}
