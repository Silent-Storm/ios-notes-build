import SafariServices
import SwiftUI

/// Her colours and pictures: deep green, warm cream, a little rose.
enum Look {
    static let mine = Color("Mine"), hers = Color("Hers"), rose = Color("Rose"), page = Color("Page")
    static func picture(_ name: String) -> UIImage? { Bundle.main.url(forResource: "look-\(name)", withExtension: "jpg").flatMap { UIImage(contentsOfFile: $0.path) } }
}

/// One of the big pictures, filling whatever is behind it.
struct Backdrop: View {
    let name: String
    var dim = 0.0
    var body: some View {
        GeometryReader { g in
            if let image = Look.picture(name) {
                Image(uiImage: image).resizable().scaledToFill().frame(width: g.size.width, height: g.size.height).clipped().overlay(Color.black.opacity(dim))
            } else { Look.page }
        }.ignoresSafeArea().accessibilityHidden(true)
    }
}

/// A page of the internet inside the app, so he does not leave the talk. Google sees the words of that search, nothing else.
struct WebPage: UIViewControllerRepresentable {
    let url: URL
    func makeUIViewController(context: Context) -> SFSafariViewController {
        let c = SFSafariViewController.Configuration(); c.entersReaderIfAvailable = false
        let v = SFSafariViewController(url: url, configuration: c); v.preferredControlTintColor = UIColor(named: "AccentColor"); v.dismissButtonStyle = .done; return v
    }
    func updateUIViewController(_ v: SFSafariViewController, context: Context) {}
}
struct WebLink: Identifiable { let url: URL; var id: String { url.absoluteString } }
