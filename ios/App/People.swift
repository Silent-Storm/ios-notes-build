import LocalAuthentication
import PhotosUI
import SwiftUI
import UniformTypeIdentifiers

/// The two pages, like on any social network: hers is written at home and only read here, his is his own.
struct Field { let key, title, icon: String }
private let fields = [Field(key: "work", title: "الشغل", icon: "briefcase"), Field(key: "study", title: "الدراسة", icon: "graduationcap"), Field(key: "city", title: "السكن", icon: "house"),
                      Field(key: "from", title: "من", icon: "mappin.and.ellipse"), Field(key: "birthday", title: "عيد الميلاد", icon: "gift"), Field(key: "status", title: "الحالة", icon: "heart"),
                      Field(key: "family", title: "العيلة", icon: "person.2"), Field(key: "likes", title: "بحب", icon: "sparkles"), Field(key: "music", title: "بسمع", icon: "music.note"), Field(key: "food", title: "أكلتي", icon: "fork.knife"), Field(key: "quote", title: "جملتي", icon: "quote.opening")]

private func birthday(_ s: String) -> String? { // "2002-05-14": the age is counted, so it is never out of date
    let f = DateFormatter(); f.locale = Locale(identifier: "en_US_POSIX"); f.dateFormat = "yyyy-MM-dd"
    guard let d = f.date(from: s), let age = Calendar.current.dateComponents([.year], from: d, to: Date()).year else { return s.isEmpty ? nil : s }
    let o = DateFormatter(); o.locale = Locale(identifier: "ar@numbers=latn"); o.dateFormat = "d MMMM"
    return "\(o.string(from: d))، \(age) سنة"
}

private struct Facts: View {
    let values: [String: String]
    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            ForEach(fields, id: \.key) { f in
                if let raw = values[f.key], let text = f.key == "birthday" ? birthday(raw) : raw.isEmpty ? nil : raw {
                    HStack(alignment: .firstTextBaseline, spacing: 14) {
                        Image(systemName: f.icon).foregroundStyle(Look.rose).frame(width: 24)
                        VStack(alignment: .leading, spacing: 1) { Text(text); Text(f.title).font(.caption).foregroundStyle(.secondary) }
                        Spacer(minLength: 0)
                    }.padding(.vertical, 11).accessibilityElement(children: .combine)
                    Divider().padding(.leading, 38)
                }
            }
        }
    }
}

struct HerView: View {
    @EnvironmentObject private var chat: ChatModel
    @Environment(\.dismiss) private var dismiss
    @State private var all: JSON = [:]
    @State private var pictures: [String] = []
    @State private var big: Shown?
    private struct Shown: Identifiable { let id: String }

    var body: some View {
        let p = chat.herProfile
        NavigationStack {
            ScrollView {
                VStack(alignment: .leading, spacing: 22) {
                    ZStack(alignment: .bottomLeading) {
                        Color.clear.frame(height: 168).overlay { if let i = Look.picture("day") { Image(uiImage: i).resizable().scaledToFill() } else { Look.mine } }.clipped()
                        HerFace().frame(width: 116, height: 116).clipShape(Circle()).overlay { Circle().strokeBorder(Look.page, lineWidth: 5) }.padding(.leading, 20).offset(y: 44)
                    }.padding(.bottom, 34)
                    VStack(alignment: .leading, spacing: 6) {
                        Text(Persona.name).font(.system(.largeTitle, design: .rounded).bold())
                        if let bio = p["bio"], !bio.isEmpty { Text(bio) }
                        if let days = all["days"] as? Int, days > 0 { Text(days == 1 ? "أول يوم سوا" : days == 2 ? "يومين سوا" : "\(days) \(days < 11 ? "أيام" : "يوم") سوا").font(.footnote).foregroundStyle(.secondary) }
                    }.padding(.horizontal, 20)
                    if chat.statusesOn { StatusRow().padding(.horizontal, 20) }
                    Facts(values: p).padding(.horizontal, 20)
                    if !pictures.isEmpty {
                        VStack(alignment: .leading, spacing: 10) {
                            Text("صور بعتتلك إياها").font(.headline)
                            LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 4), count: 3), spacing: 4) {
                                ForEach(pictures, id: \.self) { f in
                                    Color.clear.aspectRatio(1, contentMode: .fit).overlay { Thumbnail(file: f, fill: true) }.clipped().contentShape(Rectangle()).onTapGesture { big = Shown(id: f) }.accessibilityLabel("صورة").accessibilityAddTraits(.isButton)
                                }
                            }.clipShape(RoundedRectangle(cornerRadius: 14))
                        }.padding(.horizontal, 20)
                    }
                    VStack(spacing: 0) {
                        link("لحظاتنا", "heart") { MomentsView(all: all) }
                        link("كل الصور والتسجيلات", "photo.on.rectangle") { GalleryView() }
                        link("ابحث بالمحادثة", "magnifyingglass") { SearchView() }
                        link("بيتها", "house") { HouseView() }
                    }.padding(.horizontal, 20)
                }.padding(.bottom, 40)
            }
            .background(Look.page).ignoresSafeArea(edges: .top)
            .toolbar { ToolbarItem(placement: .topBarTrailing) { Button("تم") { dismiss() }.buttonStyle(.borderedProminent).buttonBorderShape(.capsule).controlSize(.small) } }
            .toolbarBackground(.hidden, for: .navigationBar).navigationBarTitleDisplayMode(.inline)
            .sheet(item: $big) { PhotoView(file: $0.id) }
        }
        .onAppear { all = chat.moments(); chat.loadStatuses(); pictures = Array(chat.gallery().filter { !$0.mine && $0.media == "photo" }.compactMap(\.file).prefix(9)) }
    }

    private func link<V: View>(_ title: String, _ icon: String, @ViewBuilder _ to: @escaping () -> V) -> some View {
        NavigationLink { to() } label: {
            HStack(spacing: 14) { Image(systemName: icon).foregroundStyle(Look.rose).frame(width: 24); Text(title); Spacer(); Image(systemName: "chevron.forward").font(.footnote).foregroundStyle(.tertiary) }.padding(.vertical, 13).contentShape(Rectangle())
        }.buttonStyle(.plain)
    }
}

struct MeView: View {
    @EnvironmentObject private var chat: ChatModel
    @State private var p: [String: String] = [:]
    @State private var chosen: PhotosPickerItem?
    @State private var face = UIImage(contentsOfFile: Media.url("me.jpg").path)
    @State private var born = Date()
    @State private var mine: [(file: String, about: String)] = []
    @State private var about = ""
    @State private var things: [(name: String, value: String)] = []

    var body: some View {
        Form {
            Section {
                HStack(spacing: 16) {
                    PhotosPicker(selection: $chosen, matching: .images) {
                        Group { if let face { Image(uiImage: face).resizable().scaledToFill() } else { Image(systemName: "camera.fill").font(.title2).frame(maxWidth: .infinity, maxHeight: .infinity).background(Look.hers) } }.frame(width: 84, height: 84).clipShape(Circle())
                    }.accessibilityLabel("صورتك")
                    VStack { TextField("اسمك", text: b("name")).font(.title3.bold()); TextField("نبذة عنك", text: b("bio")) }
                }
            }
            Section {
                TextEditor(text: $about).frame(minHeight: 130)
                if !things.isEmpty {
                    DisclosureGroup("هيك بتعرفك") { ForEach(Array(things.enumerated()), id: \.offset) { _, t in VStack(alignment: .leading, spacing: 2) { Text(t.name).font(.caption).foregroundStyle(.secondary); Text(t.value) } } }
                }
                if HerNerve.previous != nil { Button("رجّع اللي قبل") { if let b = HerNerve.previous { chat.take(nerve: b); Home.shared.mine(b["his"] as? JSON ?? [:]); about = chat.aboutMe } }.font(.footnote) }
            } header: { Text("معلوماتي") } footer: { Text("اكتب عن حالك براحتك: «بشتغل نجار»، «بحب القهوة». بتعرف إنهم عنك إنت، وما بينمسحوا مع المحادثة ولا مع أي زر مسح.") }
            Section {
                ForEach(fields, id: \.key) { f in
                    HStack(spacing: 12) {
                        Image(systemName: f.icon).foregroundStyle(Look.rose).frame(width: 24)
                        if f.key == "birthday" {
                            if p["birthday"] == nil { Button(f.title) { keepBorn() } } else { DatePicker(f.title, selection: Binding(get: { born }, set: { born = $0; keepBorn() }), in: ...Date(), displayedComponents: .date) }
                        } else { TextField(f.title, text: b(f.key), axis: .vertical) }
                    }
                }
            } footer: { Text("بيضل على تلفونك. الشغل والسكن والحالة واللي بتحبه بتصير تعرفهم عنك.") }
            if !mine.isEmpty {
                Section { ForEach(mine, id: \.file) { f in HStack(spacing: 12) { Thumbnail(file: f.file, fill: true).frame(width: 56, height: 56).clipShape(RoundedRectangle(cornerRadius: 9)); Text(f.about.isEmpty ? "بدون وصف" : f.about).font(.subheadline).foregroundStyle(f.about.isEmpty ? .secondary : .primary) } } } header: { Text("صورك اللي بتعرفها") } footer: { Text("بتضيفهم وبتعدّلهم من الكمبيوتر، قسم «صوري».") }
            }
        }
        .navigationTitle("بروفايلي").navigationBarTitleDisplayMode(.inline)
        .onAppear { things = chat.myThings; mine = chat.hisPictures(); about = chat.aboutMe; p = chat.profile; if let s = p["birthday"], let d = Self.day.date(from: s) { born = d } }
        .onDisappear {
            chat.profile = p; if about != chat.aboutMe { chat.aboutMe = about }
            if let n = p["name"]?.trimmingCharacters(in: .whitespaces), !n.isEmpty { chat.know(name: n) }
        }
        .onChange(of: chosen) { _, item in
            Task { if let d = try? await item?.loadTransferable(type: Data.self), let i = UIImage(data: d)?.preparingThumbnail(of: CGSize(width: 500, height: 500)), let j = i.jpegData(compressionQuality: 0.88) { try? j.write(to: Media.url("me.jpg"), options: .atomic); face = i } }
        }
    }
    private static let day: DateFormatter = { let f = DateFormatter(); f.locale = Locale(identifier: "en_US_POSIX"); f.dateFormat = "yyyy-MM-dd"; return f }()
    private func keepBorn() { p["birthday"] = Self.day.string(from: born) }
    private func b(_ k: String) -> Binding<String> { Binding(get: { p[k] ?? "" }, set: { p[k] = $0 }) }
}

/// Where her things come from: the computer at home, her brains, the big files.
struct HouseView: View {
    @EnvironmentObject private var chat: ChatModel
    @EnvironmentObject private var store: ModelStore
    @EnvironmentObject private var parts: PartsStore
    @ObservedObject private var home = Home.shared
    @State private var picking = false
    @State private var password = ""
    @State private var asking = false
    @State private var sure = false
    @State private var gone: [ChatModel.Gone] = []
    static func name(_ month: String) -> String { (try? Date("\(month)-15T12:00:00Z", strategy: .iso8601))?.formatted(.dateTime.locale(Locale(identifier: "ar_PS@numbers=latn")).month(.wide).year()) ?? month }

    var body: some View {
        List {
            Section {
                if let doing = home.doing {
                    VStack(alignment: .leading, spacing: 8) { Text(doing); ProgressView(value: home.part) }
                    Button("وقّف", role: .destructive) { home.stop() }
                } else if home.paired {
                    Button { home.update() } label: {
                        HStack { VStack(alignment: .leading, spacing: 2) { Text("حدّث").font(.headline); Text(home.waiting.isEmpty ? (home.preparing ? "الكمبيوتر عم يجهّز…" : home.far ? "الكمبيوتر مش ظاهر هسا" : "كل إشي وصل") : "بيستناك: " + home.waiting.joined(separator: "، ")).font(.footnote).foregroundStyle(.secondary) }; Spacer(); Image(systemName: "arrow.down.circle.fill").font(.title2) }
                    }
                    Button("ابعت نسخة احتياطية للكمبيوتر") { password = ""; asking = true }
                    Button("افصل عن الكمبيوتر", role: .destructive) { sure = true }
                } else { Text("افتح «بيت \(Persona.name)» على الكمبيوتر، صفحة «التلفون»، وصوّر المربع بكاميرا الآيفون.").foregroundStyle(.secondary) }
                if let p = home.problem { Text(p).font(.footnote).foregroundStyle(Look.rose) }
            } header: { Text("الكمبيوتر") } footer: { if home.last > 0 { Text("آخر تحديث: \(Date(timeIntervalSince1970: home.last).formatted(.dateTime.locale(Locale(identifier: "ar@numbers=latn")).weekday(.wide).day().month().hour().minute()))") } }
            if !gone.isEmpty {
                Section {
                    ForEach(gone) { g in HStack { VStack(alignment: .leading, spacing: 2) { Text(Self.name(g.id)); Text("\(g.count) رسالة، لحد \(g.until.formatted(.dateTime.locale(Locale(identifier: "ar_PS@numbers=latn")).day().month()))").font(.footnote).foregroundStyle(.secondary) }; Spacer(); Button("رجّعها") { chat.bringBack(g.id); gone = chat.goneMonths() }.buttonStyle(.bordered) } }
                } header: { Text("محادثات حذفتها") } footer: { Text("بتضل هون 30 يوم، وبعدها بتروح نهائي.") }
            }
            Section {
                LabeledContent("عقلها", value: store.ownNumber > 0 && store.talk == store.ownFile ? "رقم \(store.ownNumber)، من كتبك" : "القديم، لحد ما يوصل عقلها")
                if let r = store.refused { Text(r).font(.footnote).foregroundStyle(Look.rose) }
                Button("أدخل عقل من ملف") { picking = true }.disabled(store.state == .copying)
                if store.state == .copying { ProgressView("عم بنسخ وبفحص…") }
                if let p = store.problem { Text(p).font(.footnote).foregroundStyle(Look.rose) }
            } footer: { Text("عقل واحد بس. الجديد بينفحص أول: بيفتح، وبيحكي، وبتشوف فيه. إذا مشي بينحذف القديم، وإذا لأ بيضل القديم. ذكرياتكم مش جوا العقل، فما بيضيع منها إشي.") }
            ForEach(SetupView.about, id: \.group) { p in
                Section { PartRow(group: p.group, what: "نزّل") } header: { Label(p.title, systemImage: p.icon) } footer: { Text(p.text) }
            }
            if let problem = parts.problem { Section { Text(problem).font(.footnote).foregroundStyle(.red) } }
        }
        .navigationTitle("بيتها").navigationBarTitleDisplayMode(.inline)
        .onAppear { home.look(); gone = chat.goneMonths() }.onChange(of: home.doing) { _, _ in gone = chat.goneMonths() }
        .fileImporter(isPresented: $picking, allowedContentTypes: [UTType(filenameExtension: "gguf") ?? .data, .data]) { if case .success(let u) = $0 { store.importModel(from: u) } }
        .alert("كلمة سر للنسخة", isPresented: $asking) { SecureField("كلمة السر", text: $password); Button("ابعت") { if password.count >= 6 { home.backup(password: password) } else { home.problem = "لازم 6 خانات أو أكثر." } }; Button("إلغاء", role: .cancel) {} } message: { Text("احفظها عندك. بدونها ما حدا بيفتح النسخة.") }
        .confirmationDialog("بينفصل عن الكمبيوتر. ما بينمسح إشي من التلفون.", isPresented: $sure, titleVisibility: .visible) { Button("افصل", role: .destructive) { home.forget() } }
    }
}

/// One small line, gone with a pull of the finger.
struct HelpCard: View {
    let close: () -> Void
    @State private var x: CGFloat = 0
    var body: some View {
        HStack(spacing: 6) { Text("في حدا بيسمعك هسا:").foregroundStyle(.secondary); Link("1201", destination: URL(string: "tel:1201")!).bold(); Text("·").foregroundStyle(.secondary); Link("101", destination: URL(string: "tel:101")!).bold() }
            .font(.footnote).padding(.vertical, 7).frame(maxWidth: .infinity).background(Look.page).offset(x: x).opacity(1 - Double(abs(x)) / 200)
            .gesture(DragGesture().onChanged { x = $0.translation.width }.onEnded { _ in if abs(x) > 60 { withAnimation { close() } } else { withAnimation { x = 0 } } })
            .accessibilityElement(children: .contain).accessibilityAction(named: "إخفاء", close)
    }
}

/// A child has the phone; his face brings the talk back.
struct ChildLine: View {
    var body: some View {
        Button { Task { let c = LAContext(); if (try? await c.evaluatePolicy(.deviceOwnerAuthentication, localizedReason: "عشان ترجع محادثتكم")) == true { ChatModel.shared.itsHim() } } } label: { Label("أنا رجعت", systemImage: "faceid").font(.footnote.bold()).padding(.vertical, 8).frame(maxWidth: .infinity).background(Look.page) }
    }
}

/// Left open on the table, it closes by itself.
final class TouchWatch: UIGestureRecognizer, UIGestureRecognizerDelegate {
    static var last = Date()
    private static var on = false
    static func start() {
        guard !on, let w = UIApplication.shared.connectedScenes.compactMap({ ($0 as? UIWindowScene)?.keyWindow }).first else { return }
        let t = TouchWatch(target: nil, action: nil); t.cancelsTouchesInView = false; t.delaysTouchesEnded = false; t.delegate = t; w.addGestureRecognizer(t); on = true; last = Date()
    }
    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent) { seen() }
    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent) { seen() }
    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent) { seen(); state = .failed }
    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent) { seen(); state = .failed }
    private func seen() { Self.last = Date(); ChatModel.shared.touched() }
    func gestureRecognizer(_ g: UIGestureRecognizer, shouldRecognizeSimultaneouslyWith o: UIGestureRecognizer) -> Bool { true }
}
