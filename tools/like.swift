import Foundation
import Vision
// Which pictures does the phone itself find alike, and what words does it have for them? usage: like pics/*.jpg
var prints: [(String, VNFeaturePrintObservation)] = []
for p in CommandLine.arguments.dropFirst() where !p.contains("sheet") {
    let a = VNGenerateImageFeaturePrintRequest(), b = VNClassifyImageRequest(), t = VNRecognizeTextRequest(); t.recognitionLanguages = ["ar", "en"]; t.recognitionLevel = .accurate
    let start = Date(); do { try VNImageRequestHandler(url: URL(fileURLWithPath: p)).perform([a, b, t]) } catch { print("ERR", p, error); continue }
    let name = URL(fileURLWithPath: p).deletingPathExtension().lastPathComponent
    if let r = a.results?.first { prints.append((name, r)) }
    print(name, String(format: "%.2fs", Date().timeIntervalSince(start)), (b.results ?? []).filter { $0.confidence > 0.15 }.prefix(8).map { "\($0.identifier) \(Int($0.confidence * 100))" }.joined(separator: ", "), "| text:", (t.results ?? []).prefix(4).compactMap { $0.topCandidates(1).first?.string }.joined(separator: " / "))
}
var right = 0, all = 0
for (n, x) in prints { let kind = n.split(separator: "-")[0]
    var d: [(Float, String)] = prints.compactMap { m, y in var v: Float = 0; guard m != n, (try? x.computeDistance(&v, to: y)) != nil else { return nil }; return (v, m) }; d.sort { $0.0 < $1.0 }
    let ok = d.first.map { $0.1.hasPrefix(kind + "-") } ?? false; all += 1; if ok { right += 1 }
    print("NEAR", n, d.prefix(3).map { String(format: "%@ %.3f", $0.1, $0.0) }.joined(separator: ", "), ok ? "" : "X") }
print("RESULT nearest is the same thing: \(right) of \(all)")
