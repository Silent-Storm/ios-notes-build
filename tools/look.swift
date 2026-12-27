// What Apple's hand finder says about each drawn hand: which fingers it sees and how far apart they are.
import AppKit
import Vision
for f in CommandLine.arguments.dropFirst().sorted() {
    guard let d = NSImage(contentsOfFile: f), let all = d.cgImage(forProposedRect: nil, context: nil, hints: nil), let im = all.cropping(to: CGRect(x: 512, y: 0, width: 512, height: 640)) else { continue }
    let w = 512.0, h = 640.0
    var views = [CGRect(x: 0, y: 0, width: w, height: h)]
    for x in [0, w / 4, w / 2] { for y in [0, h / 4, h / 2] { views.append(CGRect(x: x, y: y, width: w / 2, height: h / 2)) } }
    for (n, v) in views.enumerated() {
        let r = VNDetectHumanHandPoseRequest(); r.maximumHandCount = 4
        try? VNImageRequestHandler(cgImage: im.cropping(to: v)!).perform([r])
        for o in r.results ?? [] {
            guard o.confidence > 0.4, let p = try? o.recognizedPoints(.all), p.values.filter({ $0.confidence > 0.3 }).count >= 10 else { continue }
            var s = ""
            for j in [VNHumanHandPoseObservation.JointName.wrist, .thumbTip, .indexMCP, .indexPIP, .indexDIP, .indexTip, .middleMCP, .middlePIP, .middleDIP, .middleTip, .ringMCP, .ringPIP, .ringDIP, .ringTip, .littleMCP, .littlePIP, .littleDIP, .littleTip] {
                let q = p[j]!; s += String(format: "%d,%d,%.2f ", Int(v.minX + q.location.x * v.width), Int(v.minY + (1 - q.location.y) * v.height), q.confidence)
            }
            print("LOOK", (f as NSString).lastPathComponent, n, String(format: "%.2f", o.confidence), s)
        }
    }
}
