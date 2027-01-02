import PhotosUI
import SwiftUI
import UniformTypeIdentifiers

extension Notification.Name { static let keepDraft = Notification.Name("keep.draft") }

struct RootView: View {
    @EnvironmentObject private var store: ModelStore
    @EnvironmentObject private var chat: ChatModel
    @EnvironmentObject private var call: CallModel
    @EnvironmentObject private var lock: Lock
    @ObservedObject private var home = Home.shared
    @Environment(\.scenePhase) private var scene

    var body: some View {
        NavigationStack {
            Group {
                if store.isReady || (Demo.page != nil && Demo.page != "setup") { ChatView() } else { SetupView() }
            }
            .navigationTitle(Persona.name)
            .navigationBarTitleDisplayMode(.inline)
        }
        .fullScreenCover(isPresented: Binding(get: { call.state != .none }, set: { if !$0 { call.hangUp() } })) { CallView() }
        .task(id: store.isReady) {
            if store.isReady { await chat.open(store.talk) }
        }
        .onChange(of: scene) { _, now in
            if now != .active { NotificationCenter.default.post(name: .keepDraft, object: nil) }
            if now == .background { call.hold(); Speaker.shared.stop(); chat.wentAway(); lock.close() }
            if now == .active { lock.back(); chat.becameActive(); call.resume(); Task { await lock.open() } }
        }
        .overlay { if lock.closed || (scene != .active && Lock.wanted && call.state == .none) { LockView() } }
        .overlay { if Demo.page == "lock" { LockView() } else if Demo.page == "call" { CallView() } }
        .task { Freeze.shared.start(); await lock.open(); TouchWatch.start(); Home.shared.look(); Notices.shared.monthly() }
        .task { // left open and untouched
            while !Task.isCancelled {
                try? await Task.sleep(for: .seconds(15)); TouchWatch.start()
                if Demo.page == nil, Lock.wanted, scene == .active, !lock.closed, call.state == .none, Date().timeIntervalSince(TouchWatch.last) > Double(max(1, Lock.patience)) * 60 { NotificationCenter.default.post(name: .keepDraft, object: nil); lock.shut() }
            }
        }
        .onOpenURL { Home.shared.pair($0) }
        .onChange(of: scene) { _, now in if now == .active { TouchWatch.last = Date(); Home.shared.look() } }
        .sheet(isPresented: Binding(get: { home.justPaired }, set: { home.justPaired = $0 })) { NavigationStack { HouseView() } }
    }
}

/// The first day: everything she can need, in one place, with what each of it opens. Only her brain is a must.
struct SetupView: View {
    @EnvironmentObject private var store: ModelStore
    @EnvironmentObject private var parts: PartsStore
    @State private var picking = false
    @State private var wanted: Set<String> = ["calls", "eyes"]
    @AppStorage("setup.wanted") private var kept = ""

    static let about: [(group: String, icon: String, title: String, text: String)] = [
        ("calls", "ear", "سمعها", "مكالمات بينكم، وبتسمع تسجيلاتك"),
        ("eyes", "eye", "عيونها", "بتشوف صورك وبتقرأ اللي عليها")]

    private var total: UInt64 { 3_110_000_000 + UInt64(wanted.map { parts.size($0) }.reduce(0, +)) }

    var body: some View {
        ScrollView {
            VStack(spacing: 18) {
                HerFace().frame(width: 110, height: 110).clipShape(Circle()).padding(.top, 24)
                Text("خطوة وحدة وبنحكي").font(.title2.bold())
                Text("كل إشي بيشتغل على تلفونك، عشان هيك بدها ملفات. بتنزل مرة وحدة، وبعدها بدون إنترنت.").multilineTextAlignment(.center).foregroundStyle(.secondary)
                switch store.state {
                case .downloading(let received, let total): loading(received, total)
                case .copying: ProgressView("عم بنسخ الملف…")
                default: choice
                }
                if let problem = store.problem ?? parts.problem { Text(problem).font(.footnote).foregroundStyle(.red).multilineTextAlignment(.center) }
            }
            .padding(24).frame(maxWidth: 520).frame(maxWidth: .infinity)
        }
        .fileImporter(isPresented: $picking, allowedContentTypes: [UTType(filenameExtension: "gguf") ?? .data, .data]) { result in
            if case .success(let url) = result { store.importModel(from: url) }
        }
    }

    private var choice: some View {
        VStack(spacing: 14) {
            VStack(spacing: 0) {
                row("brain.head.profile", "عقلها", "بدونه ما بنقدر نبلّش", 3_110_000_000) { Image(systemName: "checkmark.circle.fill").foregroundStyle(.secondary) }
                ForEach(Self.about, id: \.group) { p in
                    Divider()
                    let on = wanted.contains(p.group), ready = parts.ready(p.group)
                    Button { if on { wanted.remove(p.group) } else { wanted.insert(p.group) } } label: {
                        row(p.icon, p.title, p.text, UInt64(parts.size(p.group))) { Image(systemName: ready || on ? "checkmark.circle.fill" : "circle").foregroundStyle(ready ? Color.secondary : on ? Color.accentColor : .secondary) }
                    }.buttonStyle(.plain).disabled(ready).accessibilityAddTraits(on ? .isSelected : [])
                }
            }
            .padding(.horizontal, 14).background(Color(.secondarySystemBackground), in: RoundedRectangle(cornerRadius: 14))
            Button {
                kept = wanted.sorted().joined(separator: ",")
                store.download()
                for g in wanted where !parts.ready(g) { parts.download(g) }
            } label: { Text(store.canResume ? "كمّل التنزيل" : "نزّل (\(Device.gigabytes(total)))").frame(maxWidth: .infinity) }
                .buttonStyle(.borderedProminent).controlSize(.large)
            Text("الأفضل Wi‑Fi. اللي ما بتختاره هسا بتنزّله بعدين من الإعدادات.").font(.footnote).foregroundStyle(.secondary).multilineTextAlignment(.center)
            Button("عندي ملف عقلها على الجهاز") { picking = true }.font(.footnote)
        }
    }

    private func loading(_ received: Int64, _ total: Int64) -> some View {
        VStack(spacing: 14) {
            ProgressView(value: min(Double(received), Double(total)), total: Double(max(total, 1)))
            Text("عقلها: \(Device.gigabytes(UInt64(max(received, 0)))) من \(Device.gigabytes(UInt64(max(total, 0))))").font(.footnote.monospacedDigit()).foregroundStyle(.secondary)
            ForEach(Self.about, id: \.group) { p in
                if case .downloading(let x) = parts.states[p.group] ?? .missing { HStack { Text(p.title).font(.footnote); ProgressView(value: x); Text("\(Int(x * 100))%").font(.footnote.monospacedDigit()) }.foregroundStyle(.secondary) }
            }
            Text("أول ما يخلص عقلها بتقدر تحكي معها، والباقي بكمّل لحاله.").font(.footnote).foregroundStyle(.secondary).multilineTextAlignment(.center)
            Button("إيقاف مؤقت") { store.pause() }.buttonStyle(.bordered)
        }
    }

    private func row<T: View>(_ icon: String, _ title: String, _ text: String, _ size: UInt64, @ViewBuilder _ end: () -> T) -> some View {
        HStack(spacing: 12) {
            Image(systemName: icon).frame(width: 28)
            VStack(alignment: .leading, spacing: 2) { Text(title).bold(); Text(text).font(.footnote).foregroundStyle(.secondary).multilineTextAlignment(.leading) }
            Spacer()
            Text(Device.gigabytes(size)).font(.footnote.monospacedDigit()).foregroundStyle(.secondary)
            end().font(.title3)
        }.padding(.vertical, 12).contentShape(Rectangle())
    }
}

struct ChatView: View {
    @EnvironmentObject private var lock: Lock
    @EnvironmentObject private var store: ModelStore
    @EnvironmentObject private var chat: ChatModel
    @EnvironmentObject private var call: CallModel
    @State private var draft = ""
    @State private var page: Page?
    @FocusState private var writing: Bool
    @State private var atEnd = true
    @State private var picture: UIImage?
    @State private var chosen: PhotosPickerItem?
    @State private var choosing = false
    @State private var camera = false
    @State private var slide: CGFloat = 0
    @State private var held = false
    @State private var fixed = false          // the recording goes on without his finger
    @State private var showing: Bool = false  // her statuses
    @ObservedObject private var recorder = Recorder.shared
    @AppStorage("wall") private var wall = 5
    @AppStorage("read.to") private var readTo = 0
    @State private var firstNew: Int?

    private enum Page: String, Identifiable { case memories, settings, her, search, files, me, house; var id: String { rawValue } }

    var body: some View {
        VStack(spacing: 0) {
            if chat.child { ChildLine() }
            if chat.showHelp { HelpCard { chat.showHelp = false } }
            ScrollViewReader { proxy in
                ScrollView {
                    LazyVStack(spacing: 2) {
                        ForEach(Array(chat.messages.enumerated()), id: \.element.id) { i, message in
                            if i == 0 || !Calendar.current.isDate(message.time, inSameDayAs: chat.messages[i - 1].time) {
                                Text(message.time, format: .dateTime.weekday(.wide).day().month())
                                    .font(.caption).foregroundStyle(.secondary).padding(.top, 10)
                            }
                            if message.id == firstNew { Text("رسائل جديدة").font(.caption.bold()).foregroundStyle(Look.rose).frame(maxWidth: .infinity).padding(.vertical, 8) }
                            Bubble(message: message, quoted: chat.quoted(message.replyTo), last: endsGroup(i)) { id in
                                withAnimation { proxy.scrollTo(id, anchor: .center) }
                            }
                                .padding(.top, i > 0 && endsGroup(i - 1) ? 8 : 0)
                                .transition(.move(edge: .bottom).combined(with: .opacity))
                            if message.mine, message.seen, message.id == chat.messages.last(where: { $0.mine })?.id, chat.messages.last?.mine == true {
                                Text("شافتها").font(.caption2).foregroundStyle(.secondary).frame(maxWidth: .infinity, alignment: .leading).padding(.leading, 6)
                            }
                        }
                        if chat.typing { TypingBubble().transition(.opacity) }
                        if let hint = chat.hint { HintRow(hint: hint) { page = .files }.transition(.opacity) }
                        Color.clear.frame(height: 1).id("end").onAppear { atEnd = true }.onDisappear { atEnd = false }
                    }
                    .padding(.horizontal, 12).padding(.vertical, 10)
                    .animation(.spring(duration: 0.28), value: chat.messages.last?.id)
                }
                .background(Wall(number: wall))
                .overlay(alignment: .bottomLeading) {
                    if !atEnd {
                        Button { withAnimation { proxy.scrollTo("end", anchor: .bottom) } } label: {
                            Image(systemName: "chevron.down").font(.body.bold()).frame(width: 40, height: 40).background(.regularMaterial, in: Circle())
                        }.padding(12).transition(.opacity).accessibilityLabel("آخر الرسائل")
                    }
                }
                .scrollDismissesKeyboard(.interactively)
                .defaultScrollAnchor(.bottom)
                .onAppear {
                    Task { for wait in [120, 500] { try? await Task.sleep(for: .milliseconds(wait)); if firstNew == nil { proxy.scrollTo("end", anchor: .bottom) } } } // pictures grow while they load
                    guard firstNew == nil, readTo > 0 else { readTo = chat.messages.last?.id ?? 0; return }
                    let new = chat.messages.filter { $0.id > readTo && !$0.mine }
                    if new.count > 3 { firstNew = new.first?.id; Task { for wait in [200, 350, 500] { try? await Task.sleep(for: .milliseconds(wait)); if let id = firstNew { proxy.scrollTo(id, anchor: UnitPoint(x: 0.5, y: 0.12)) } } } } // he begins where he stopped
                    readTo = chat.messages.last?.id ?? readTo
                }
                .onChange(of: chat.messages.last?.id) { _, id in if let id, UIApplication.shared.applicationState == .active { readTo = id } }
                .onChange(of: chat.messages.last?.id) { withAnimation { proxy.scrollTo("end", anchor: .bottom) } }
                .onChange(of: chat.hint) { withAnimation { proxy.scrollTo("end", anchor: .bottom) } }
                .onChange(of: draft) { if !draft.isEmpty { chat.heIsWriting() } }
                .onChange(of: chat.typing) { withAnimation { proxy.scrollTo("end", anchor: .bottom) } }
                .onChange(of: chat.editing) { _, m in if let m { draft = m.text; writing = true } }
                .onChange(of: chat.replying) { _, m in if m != nil { writing = true } }
                .onChange(of: writing) { proxy.scrollTo("end", anchor: .bottom) }
                .animation(.easeOut(duration: 0.2), value: chat.typing)
            }
            if case .failed(let why) = chat.phase {
                HStack {
                    Text(why).font(.footnote)
                    Spacer()
                    Button("جرّب مرة ثانية") { Task { await chat.open(store.talk) } }.font(.footnote.bold())
                }
                .padding(12).background(Color(.secondarySystemBackground))
            }
            if chat.leaving != nil {
                HStack { Text("انحذفت الرسالة").font(.footnote); Spacer(); Button("تراجع") { chat.undoDelete() }.font(.footnote.bold()) }
                    .padding(.horizontal, 14).padding(.vertical, 10).background(Color(.secondarySystemBackground)).transition(.move(edge: .bottom))
            }
            Divider()
            if let m = chat.editing ?? chat.replying { attached(m) }
            if let picture {
                HStack {
                    Image(uiImage: picture).resizable().scaledToFill().frame(width: 64, height: 64).clipShape(RoundedRectangle(cornerRadius: 10))
                    Text((PartsStore.shared.states["eyes"] ?? .missing) == .ready ? "رح تشوفها وتقرأ اللي عليها" : "عشان تشوف الصورة بدها ملف العيون، من الإعدادات").font(.footnote).foregroundStyle(.secondary)
                    Spacer()
                    Button { self.picture = nil } label: { Image(systemName: "xmark.circle.fill").foregroundStyle(.secondary) }.accessibilityLabel("شيل الصورة")
                }.padding(.horizontal, 14).padding(.top, 8)
            }
            input
        }
        .photosPicker(isPresented: $choosing, selection: $chosen, matching: .images)
        .onChange(of: chosen) { _, item in
            guard let item else { return }
            Task {
                if let data = try? await item.loadTransferable(type: Data.self), let image = UIImage(data: data) { picture = image } else { chat.problem = "ما قدرت أفتح الصورة." }
                chosen = nil
            }
        }
        .fullScreenCover(isPresented: $camera) { Camera { picture = $0 }.ignoresSafeArea() }
        .toolbar {
            ToolbarItem(placement: .principal) {
                HStack(spacing: 8) {
                    Button { if chat.hers.contains(where: { !$0.seen }) { showing = true } else { page = .her } } label: { StoryRing(new: chat.hers.contains { !$0.seen }, any: chat.statusesOn && !chat.hers.isEmpty) }
                        .accessibilityLabel(chat.hers.contains { !$0.seen } ? "عندها حالة جديدة" : "صورتها")
                    Button { page = .her } label: {
                        VStack(alignment: .leading, spacing: 0) {
                            Text(Persona.name).font(.system(.headline, design: .rounded).weight(.bold)).foregroundStyle(Color.primary)
                            if let status { Text(status).font(.caption2).foregroundStyle(chat.typing || chat.busy != nil ? Color.accentColor : .secondary).lineLimit(1) }
                        }
                    }.accessibilityLabel("\(Persona.name)، \(status ?? "")، صفحتها")
                }.buttonStyle(.plain)
            }
            ToolbarItem(placement: .topBarTrailing) {
                Menu {
                    Button { page = .memories } label: { Label(chat.waitingMemories > 0 ? "شو بتعرف عني (في إشي بستنى موافقتك)" : "شو بتعرف عني", systemImage: "brain.head.profile") }
                    Button { page = .search } label: { Label("ابحث بالمحادثة", systemImage: "magnifyingglass") }
                    Button { page = .me } label: { Label("بروفايلي", systemImage: "person.crop.circle") }
                    Button { page = .settings } label: { Label("الإعدادات", systemImage: "gearshape") }
                } label: { Image(systemName: chat.waitingMemories > 0 ? "ellipsis.circle.fill" : "ellipsis.circle") }.accessibilityLabel("المزيد")
            }
            if chat.calls {
                ToolbarItem(placement: .topBarTrailing) {
                    Button { call.dial() } label: { Image(systemName: "phone") }.accessibilityLabel("اتصل فيها").disabled(chat.phase != .ready)
                }
            }
        }
        .fullScreenCover(isPresented: $showing) { StatusView(list: chat.hers) }
        .onAppear { if draft.isEmpty { draft = chat.draft } }
        .onReceive(NotificationCenter.default.publisher(for: .keepDraft)) { _ in chat.draft = chat.editing == nil ? draft : "" }
        .task { if let p = Demo.page { page = Page(rawValue: p); if p == "status" { showing = true } } }
        .onChange(of: lock.closed) { if lock.closed { page = nil; showing = false } } // nothing stays open over the lock
        .sheet(item: $page) { page in
            switch page {
            case .memories: MemoriesView()
            case .settings: SettingsView()
            case .her: HerView()
            case .search: NavigationStack { SearchView().toolbar { ToolbarItem(placement: .topBarTrailing) { Button("تم") { self.page = nil } } } }
            case .me: NavigationStack { MeView().toolbar { ToolbarItem(placement: .topBarTrailing) { Button("تم") { self.page = nil } } } }
            case .files, .house: NavigationStack { HouseView().toolbar { ToolbarItem(placement: .topBarTrailing) { Button("تم") { self.page = nil } } } }
            }
        }
    }

    private var status: String? {
        if let busy = chat.busy { return busy }
        if chat.typing { return "بتكتب…" }
        if chat.hearing { return "بتسمع تسجيلك…" }
        return chat.phase == .ready ? chat.presence : chat.presence == "نايمة" ? "نايمة" : nil
    }

    /// Messages of one side within three minutes stand together, and only the last of them tells the time.
    private func endsGroup(_ i: Int) -> Bool {
        guard i + 1 < chat.messages.count else { return true }
        let a = chat.messages[i], b = chat.messages[i + 1]
        return a.mine != b.mine || b.at - a.at > 180 || a.media == "call" || b.media == "call"
    }

    /// The message he is answering or correcting, above the text field.
    private func attached(_ m: Message) -> some View {
        HStack(spacing: 8) {
            RoundedRectangle(cornerRadius: 2).fill(Color.accentColor).frame(width: 3)
            VStack(alignment: .leading, spacing: 1) {
                Text(chat.editing != nil ? "تعديل رسالتك" : m.mine ? "رد على رسالتك" : "رد على \(Persona.name)").font(.caption.bold()).foregroundStyle(Color.accentColor)
                Text(m.short).font(.footnote).foregroundStyle(.secondary).lineLimit(1)
            }
            Spacer()
            Button {
                if chat.editing != nil { draft = "" }
                chat.editing = nil; chat.replying = nil
            } label: { Image(systemName: "xmark.circle.fill").foregroundStyle(.secondary) }.accessibilityLabel("إلغاء")
        }
        .fixedSize(horizontal: false, vertical: true)
        .padding(.horizontal, 14).padding(.top, 8)
    }

    private var empty: Bool { draft.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty && picture == nil }

    @AppStorage("send.right") private var sendRight = true
    private var input: some View {
        HStack(alignment: .bottom, spacing: 8) {
            if sendRight { sendSide } else if recorder.began == nil { addSide }
            if recorder.began == nil {
                TextField("رسالة", text: $draft, axis: .vertical)
                    .lineLimit(1...5).focused($writing)
                    .padding(.horizontal, 14).padding(.vertical, 10)
                    .background(Color(.secondarySystemBackground), in: RoundedRectangle(cornerRadius: 20))
            } else { recording }
            if !sendRight { sendSide } else if recorder.began == nil { addSide }
        }
        .padding(.horizontal, 12).padding(.vertical, 8)
    }
    private var addSide: some View {
        Menu {
            Button { choosing = true } label: { Label("صورة من الألبوم", systemImage: "photo.on.rectangle") }
            if UIImagePickerController.isSourceTypeAvailable(.camera) { Button { camera = true } label: { Label("الكاميرا", systemImage: "camera") } }
        } label: { Image(systemName: "plus.circle.fill").font(.system(size: 30)).foregroundStyle(.secondary) }
            .accessibilityLabel("ابعت صورة").padding(.bottom, 2)
    }
    @ViewBuilder private var sendSide: some View {
        if fixed { sendRecording } else if empty { microphone } else {
            Button {
                if let p = picture { chat.send(picture: p, words: draft); picture = nil } else { chat.send(draft) }
                draft = ""; chat.draft = ""
                UIImpactFeedbackGenerator(style: .light).impactOccurred()
            } label: { Image(systemName: "arrow.up.circle.fill").font(.system(size: 34)) }
                .accessibilityLabel("إرسال")
                .disabled(chat.testing)
        }
    }

    /// Held down it records; let go it sends; pulled aside it throws the recording out; pulled up it goes on by itself.
    private var microphone: some View {
        Image(systemName: "mic.circle.fill").font(.system(size: recorder.began == nil ? 34 : 34 + 14 * CGFloat(recorder.level)))
            .foregroundStyle(recorder.began == nil ? Color.accentColor : abs(slide) > 90 ? Color.secondary : Color.red)
            .frame(width: 44, height: 44)
            .overlay(alignment: .top) { if recorder.began != nil { Image(systemName: "lock.open").font(.footnote).foregroundStyle(.secondary).padding(8).background(.regularMaterial, in: Capsule()).offset(y: -44).accessibilityHidden(true) } }
            .gesture(DragGesture(minimumDistance: 0).onChanged { v in
                guard !fixed else { return }
                slide = v.translation.width
                if recorder.began != nil, v.translation.height < -56, abs(slide) < 70 { fixed = true; held = false; slide = 0; UIImpactFeedbackGenerator(style: .medium).impactOccurred(); return }
                if recorder.began == nil, !held { held = true; Task { let ok = await recorder.start(); if ok, !held, !fixed { _ = recorder.stop(keep: false) } } }
            }.onEnded { v in
                held = false
                guard !fixed else { return }
                if let r = recorder.stop(keep: abs(v.translation.width) < 90) { Task { await chat.send(voice: r.file, seconds: r.seconds) } }
                slide = 0
            })
            .accessibilityLabel("تسجيل صوتي، اضغط مطوّلًا، أو اسحب لفوق عشان يثبت")
            .accessibilityAction { Task { if await recorder.start() { fixed = true } } }
            .disabled(chat.hearing || chat.testing)
    }

    private var sendRecording: some View {
        Button { fixed = false; if let r = recorder.stop(keep: true) { Task { await chat.send(voice: r.file, seconds: r.seconds) } } } label: { Image(systemName: "arrow.up.circle.fill").font(.system(size: 34)) }.accessibilityLabel("ابعت التسجيل")
    }

    private var recording: some View {
        HStack(spacing: 8) {
            Circle().fill(.red).frame(width: 9, height: 9)
            if let since = recorder.began { Text(since, style: .timer).font(.body.monospacedDigit()) }
            Spacer()
            if fixed { Button("إلغاء", role: .destructive) { fixed = false; _ = recorder.stop(keep: false) }.font(.footnote.bold()) }
            else { Text(abs(slide) > 90 ? "اترك عشان تلغي" : "لجنب بتلغي، لفوق بيثبت").font(.footnote).foregroundStyle(.secondary) }
        }
        .padding(.horizontal, 14).padding(.vertical, 10)
        .onDisappear { fixed = false }
    }
}

/// A word from the app itself, small and in the middle, with the one touch that helps.
struct HintRow: View {
    @EnvironmentObject private var chat: ChatModel
    let hint: Hint
    let files: () -> Void
    var body: some View {
        VStack(spacing: 6) {
            Text(hint.text).font(.footnote).foregroundStyle(.secondary).multilineTextAlignment(.center)
            HStack(spacing: 18) {
                switch hint.fix {
                case .part(let group): Button("نزّله هسا (\(Device.gigabytes(UInt64(PartsStore.shared.size(group)))))") { PartsStore.shared.download(group); chat.hint = nil; files() }
                case .again: Button("خليها تجرّب كمان مرة") { chat.hint = nil; chat.tryAgain() }
                case .phone: Button("افتح إعدادات الآيفون") { if let u = URL(string: UIApplication.openSettingsURLString) { UIApplication.shared.open(u) }; chat.hint = nil }
                case .news(let n): Button("حدّثه") { chat.learn(n); chat.hint = nil }
                case .files: Button("افتح الملفات") { chat.hint = nil; files() }
                case .none: EmptyView()
                }
                Button("تمام") { chat.hint = nil }.foregroundStyle(.secondary)
            }.font(.footnote.bold()).buttonStyle(.borderless)
        }
        .padding(.horizontal, 16).padding(.vertical, 10).frame(maxWidth: 330)
        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 14)).padding(.vertical, 8).frame(maxWidth: .infinity)
    }
}

/// The iPhone's own camera.
struct Camera: UIViewControllerRepresentable {
    @Environment(\.dismiss) private var dismiss
    let done: (UIImage) -> Void
    func makeUIViewController(context: Context) -> UIImagePickerController {
        let c = UIImagePickerController()
        c.sourceType = .camera
        c.delegate = context.coordinator
        return c
    }
    func updateUIViewController(_ c: UIImagePickerController, context: Context) {}
    func makeCoordinator() -> Hand { Hand(self) }
    final class Hand: NSObject, UIImagePickerControllerDelegate, UINavigationControllerDelegate {
        let parent: Camera
        init(_ p: Camera) { parent = p }
        func imagePickerController(_ c: UIImagePickerController, didFinishPickingMediaWithInfo info: [UIImagePickerController.InfoKey: Any]) {
            if let image = info[.originalImage] as? UIImage { parent.done(image) }
            parent.dismiss()
        }
        func imagePickerControllerDidCancel(_ c: UIImagePickerController) { parent.dismiss() }
    }
}

/// What lies behind the messages.
struct Wall: View {
    let number: Int
    static let names = ["بدون", "ليل", "رمل", "زهري هادي", "بحر", "ورد: نهار وليل"]
    @Environment(\.colorScheme) private var scheme
    private static let colors: [[Color]] = [[], [Color(red: 0.16, green: 0.17, blue: 0.32), Color(red: 0.35, green: 0.22, blue: 0.42)], [Color(red: 0.93, green: 0.86, blue: 0.75), Color(red: 0.80, green: 0.68, blue: 0.55)],
                                            [Color(red: 0.97, green: 0.82, blue: 0.85), Color(red: 0.86, green: 0.70, blue: 0.80)], [Color(red: 0.62, green: 0.82, blue: 0.87), Color(red: 0.36, green: 0.58, blue: 0.72)]]
    var body: some View {
        if number == 5 { Backdrop(name: scheme == .dark ? "night" : "day") } else if number > 0, number < Self.colors.count { LinearGradient(colors: Self.colors[number], startPoint: .top, endPoint: .bottom).opacity(0.45).ignoresSafeArea() } else { Color.clear }
    }
}

struct HerFace: View {
    /// The one he chose at home, else the one she moved in with.
    private static func load() -> UIImage? { (UIImage(contentsOfFile: Home.facePicture.path) ?? Persona.face.flatMap { UIImage(contentsOfFile: $0.path) }).map(square) }
    private static func square(_ i: UIImage) -> UIImage { // a tall portrait is cut to the head, not squeezed
        let w = min(i.size.width, i.size.height), k = 480 / w
        return UIGraphicsImageRenderer(size: CGSize(width: 480, height: 480)).image { _ in i.draw(in: CGRect(x: 0, y: i.size.height > i.size.width ? -(i.size.height - w) * 0.12 * k : 0, width: i.size.width * k, height: i.size.height * k)) }
    }
    private static var image = load()
    @MainActor static func fresh() { image = load() }
    var body: some View {
        if let image = Self.image { Image(uiImage: image).resizable().scaledToFill() } else { Circle().fill(.quaternary) }
    }
}

struct MomentsView: View {
    @EnvironmentObject private var chat: ChatModel
    let all: JSON
    @State private var gone: Set<Int> = []

    var body: some View {
        let kept = (all["moments"] as? [JSON] ?? []).filter { !gone.contains($0["id"] as? Int ?? 0) }, loved = all["loved"] as? [JSON] ?? []
        List {
            if !kept.isEmpty {
                Section("إشي صار بينكم") {
                    ForEach(kept.indices, id: \.self) { i in
                        VStack(alignment: .leading, spacing: 3) {
                            Text(kept[i]["text"] as? String ?? "")
                            if let at = kept[i]["created"] as? Int { Text(Date(timeIntervalSince1970: Double(at)), format: .dateTime.day().month().year()).font(.caption).foregroundStyle(.secondary) }
                        }
                        .swipeActions { Button("حذف", role: .destructive) { if let id = kept[i]["id"] as? Int { gone.insert(id); chat.change("delete_memory", ["id": id]) } } }
                    }
                }
            }
            if !loved.isEmpty {
                Section("رسائل عليها ❤️") {
                    ForEach(loved.indices, id: \.self) { i in LabeledContent(loved[i]["mine"] as? Int == 1 ? "أنا" : Persona.name) { Text(loved[i]["text"] as? String ?? "").multilineTextAlignment(.leading) } }
                }
            }
        }
        .overlay { if kept.isEmpty, loved.isEmpty { ContentUnavailableView("لسا بأولها", systemImage: "heart", description: Text("اللحظات الحلوة بينكم بتنحفظ هون لحالها، وكل رسالة بتحط عليها ❤️.")) } }
        .navigationTitle("لحظاتنا").navigationBarTitleDisplayMode(.inline)
    }
}

/// A long press that never stands in the way of scrolling.
struct Held: ViewModifier {
    let act: () -> Void
    func body(content: Content) -> some View {
        if #available(iOS 18.0, *) { content.gesture(LongHold(act: act)) } else { content.onLongPressGesture(minimumDuration: 0.3, perform: act) }
    }
}
@available(iOS 18.0, *)
struct LongHold: UIGestureRecognizerRepresentable {
    let act: () -> Void
    final class Beside: NSObject, UIGestureRecognizerDelegate { func gestureRecognizer(_ g: UIGestureRecognizer, shouldRecognizeSimultaneouslyWith o: UIGestureRecognizer) -> Bool { true } }
    func makeCoordinator(converter: CoordinateSpaceConverter) -> Beside { Beside() }
    func makeUIGestureRecognizer(context: Context) -> UILongPressGestureRecognizer { let g = UILongPressGestureRecognizer(); g.minimumPressDuration = 0.3; g.cancelsTouchesInView = false; g.delegate = context.coordinator; return g }
    func handleUIGestureRecognizerAction(_ g: UILongPressGestureRecognizer, context: Context) { if g.state == .began { act() } }
}

struct Bubble: View {
    @EnvironmentObject private var lock: Lock
    @EnvironmentObject private var chat: ChatModel
    let message: Message
    let quoted: Message?
    let last: Bool
    let jump: (Int) -> Void
    @State private var signing = false
    @State private var acting = false
    @AppStorage("chat.size") private var size = 17.0
    @State private var anySign = ""
    @State private var pull: CGFloat = 0
    @State private var open: Sheet? = nil
    @State private var note: String? = nil
    @State private var paper: String? = nil

    private enum Sheet: Identifiable { case photo(String), words([Message]), web(URL); var id: String { switch self { case .photo(let f): return f; case .web(let u): return u.absoluteString; case .words: return "words" } } }

    var body: some View {
        Group {
            if message.media == "call" { callLine } else { bubble }
        }
        .onChange(of: lock.closed) { if lock.closed { open = nil } }
        .sheet(item: $open) { what in
            switch what {
            case .photo(let file): PhotoView(file: file)
            case .words(let list): WordsView(list: list)
            case .web(let url): WebPage(url: url).ignoresSafeArea()
            }
        }
        .alert(Persona.name, isPresented: Binding(get: { note != nil }, set: { if !$0 { note = nil } })) { Button("تمام") {} } message: { Text(note ?? "") }
        .sheet(isPresented: Binding(get: { paper != nil }, set: { if !$0 { paper = nil } })) {
            NavigationStack {
                ScrollView { Text(paper ?? "").textSelection(.enabled).frame(maxWidth: .infinity, alignment: .leading).padding() }
                    .navigationTitle("شو كان قدامها").navigationBarTitleDisplayMode(.inline)
                    .toolbar { Button("تمام") { paper = nil } }
            }
        }
    }

    private var callLine: some View {
        let seconds = Int(message.seconds ?? 0)
        return Button { open = .words(chat.callWords(before: message)) } label: {
            Label(seconds > 0 ? "مكالمة \(seconds / 60):\(String(format: "%02d", seconds % 60))" : "اتصلت فيك", systemImage: seconds > 0 ? "phone.fill" : "phone.arrow.down.left")
                .font(.footnote).foregroundStyle(.secondary)
        }
        .disabled(seconds == 0).padding(.vertical, 6).id(message.id)
    }

    private var bubble: some View {
        VStack(alignment: .trailing, spacing: 4) {
            if let quoted {
                Button { jump(quoted.id) } label: {
                    HStack(spacing: 6) {
                        RoundedRectangle(cornerRadius: 1).frame(width: 2.5).opacity(0.6)
                        Text(quoted.short).font(.footnote).lineLimit(2).multilineTextAlignment(.leading).opacity(0.8)
                    }.fixedSize(horizontal: false, vertical: true)
                }.buttonStyle(.plain).accessibilityLabel("رد على: \(quoted.short)")
            }
            if let status = message.status {
                HStack(spacing: 6) { RoundedRectangle(cornerRadius: 1).frame(width: 2.5).opacity(0.6); Text(status).font(.footnote).lineLimit(2).multilineTextAlignment(.leading).opacity(0.8) }.fixedSize(horizontal: false, vertical: true)
            }
            content
            if last || message.edited {
                HStack(spacing: 4) {
                    if message.edited { Text("معدّلة") }
                    Text(message.time, format: .dateTime.hour().minute())
                }.font(.caption2).opacity(0.65)
            }
        }
        .padding(.horizontal, 12).padding(.vertical, 8)
        .foregroundStyle(message.mine ? Color.white : Color.primary)
        .background(message.mine ? Look.mine : Look.hers, in: RoundedRectangle(cornerRadius: 18))
        .shadow(color: .black.opacity(message.mine ? 0 : 0.06), radius: 1, y: 0.5)
        .overlay(alignment: message.mine ? .bottomTrailing : .bottomLeading) {
            if let r = message.reaction { Text(r).font(.footnote).padding(4).background(.background, in: Circle()).offset(y: 14).transition(.scale) }
        }
        .padding(.bottom, message.reaction == nil ? 0 : 14)
        .alert("أي إيموجي", isPresented: $signing) { TextField("😊", text: $anySign); Button("حطه") { if let c = anySign.first(where: { $0.unicodeScalars.contains { $0.properties.isEmojiPresentation || $0.value == 0xFE0F } }) { chat.react(message, String(c)) }; anySign = "" }; Button("إلغاء", role: .cancel) { anySign = "" } }
        .accessibilityHint(message.reaction.map { "عليها \($0)" } ?? "")
        .onTapGesture(count: 2) { if !message.mine { chat.react(message, "❤️") } }
        .modifier(Held { UIImpactFeedbackGenerator(style: .medium).impactOccurred(); acting = true })
        .sheet(isPresented: $acting) { acts }
        .offset(x: pull)
        .overlay(alignment: .leading) {
            Image(systemName: "arrowshape.turn.up.left.fill").foregroundStyle(.secondary).opacity(min(1.0, Double(abs(pull)) / 50.0)).offset(x: -34)
        }
        // Pulling a message sideways answers it.
        .simultaneousGesture(DragGesture(minimumDistance: 24).onChanged { v in
            if abs(v.translation.width) > abs(v.translation.height) * 1.6 { pull = max(-70, min(70, v.translation.width * 0.7)) }
        }.onEnded { _ in
            if abs(pull) > 45 { UIImpactFeedbackGenerator(style: .light).impactOccurred(); chat.editing = nil; chat.replying = message }
            withAnimation(.spring(duration: 0.25)) { pull = 0 }
        })
        .frame(maxWidth: .infinity, alignment: message.mine ? .leading : .trailing)
        .padding(message.mine ? .trailing : .leading, 48)
        .id(message.id)
    }

    @ViewBuilder private var content: some View {
        switch message.media {
        case "voice":
            if let file = message.file { VoiceNote(file: file, seconds: message.seconds ?? 0) } else { Text(message.text) }
        case "photo":
            if let file = message.file { picture(file).onTapGesture { open = .photo(file) }.accessibilityLabel("صورة: \(message.about ?? "")").accessibilityAddTraits(.isButton) }
            if !message.text.isEmpty { Text(message.text) }
        case "link":
            VStack(alignment: .leading, spacing: 0) {
                if let file = message.file {
                    if message.more.isEmpty {
                        Color.clear.frame(width: 252, height: message.preview == nil ? 160 : 190).overlay { Thumbnail(file: file, fill: true) }.clipped()
                            .overlay { if message.preview != nil || message.link?.contains("youtu") == true { Image(systemName: "play.circle.fill").font(.system(size: 46)).symbolRenderingMode(.palette).foregroundStyle(.white, .black.opacity(0.45)).allowsHitTesting(false) } }
                            .contentShape(Rectangle()).onTapGesture { if let l = message.link.flatMap(URL.init(string:)) { open = .web(l) } else { open = .photo(file) } }
                    } else {
                        LazyVGrid(columns: [GridItem(.fixed(124), spacing: 4), GridItem(.fixed(124))], spacing: 4) {
                            ForEach([file] + message.more, id: \.self) { f in
                                Color.clear.frame(width: 124, height: 124).overlay { Thumbnail(file: f, fill: true) }.clipped().contentShape(Rectangle()).onTapGesture { open = .photo(f) }
                            }
                        }.frame(width: 252)
                    }
                }
                VStack(alignment: .leading, spacing: 5) {
                    if let link = message.link.flatMap(URL.init(string:)) {
                        Button { open = .web(link) } label: {
                            VStack(alignment: .leading, spacing: 2) {
                                Text(message.title ?? "").font(.subheadline.bold()).lineLimit(2).multilineTextAlignment(.leading)
                                Text(message.source ?? link.host() ?? "").font(.caption).opacity(0.7)
                            }.frame(maxWidth: .infinity, alignment: .leading).contentShape(Rectangle())
                        }.buttonStyle(.plain)
                    }
                    if let song = message.preview { VoiceNote(file: song, seconds: 30) }
                    if let more = message.extraLink.flatMap(URL.init(string:)) { Button(more.absoluteString.contains("google.") ? "شوف أكثر بجوجل" : more.absoluteString.contains("youtube.") ? "شوفها بيوتيوب" : "Apple Music") { open = .web(more) }.font(.caption.bold()).buttonStyle(.borderless) }
                }.padding(10).frame(width: 252, alignment: .leading)
            }
            .background(Look.page.opacity(0.6)).clipShape(RoundedRectangle(cornerRadius: 13)).padding(.horizontal, -6).padding(.top, -2)
            if !message.text.isEmpty { Text(message.text) }
        default:
            Text(message.text).font(.system(size: Self.onlySigns(message.text) ? size * 1.9 : size)).textSelection(.disabled)
        }
    }

    private func picture(_ file: String) -> some View {
        Thumbnail(file: file).frame(width: 230).clipShape(RoundedRectangle(cornerRadius: 12))
    }

    static func onlySigns(_ t: String) -> Bool { let c = t.filter { !$0.isWhitespace }; return !c.isEmpty && c.count <= 3 && c.allSatisfy { ch in ch.unicodeScalars.contains { $0.properties.isEmojiPresentation || $0.value == 0xFE0F } } }
    private var acts: some View {
        VStack(spacing: 14) {
            if !message.mine {
                HStack(spacing: 4) {
                    ForEach(["❤️", "😂", "😍", "😮", "😢", "👍"], id: \.self) { e in
                        Button { chat.react(message, e); acting = false } label: { Text(e).font(.system(size: 30)).frame(maxWidth: .infinity, minHeight: 48).background(message.reaction == e ? Color.accentColor.opacity(0.2) : .clear, in: Circle()) }.accessibilityLabel("تفاعل \(e)")
                    }
                    Button { acting = false; Task { _ = await pause(0.4); signing = true } } label: { Image(systemName: "plus").font(.title3).frame(maxWidth: .infinity, minHeight: 48) }.accessibilityLabel("إيموجي ثاني")
                }.padding(.horizontal, 10).background(Look.hers, in: Capsule()).padding(.horizontal, 12)
            }
            Text(message.short).font(.footnote).foregroundStyle(.secondary).lineLimit(2).padding(.horizontal, 20)
            List { menu.simultaneousGesture(TapGesture().onEnded { Task { _ = await pause(0.1); acting = false } }) }.scrollContentBackground(.hidden)
        }.padding(.top, 20).presentationDetents([.medium, .large]).presentationDragIndicator(.visible)
    }

    @ViewBuilder private var menu: some View {
        Button { chat.editing = nil; chat.replying = message } label: { Label("رد", systemImage: "arrowshape.turn.up.left") }
        if message.mine, message.media == nil { Button { chat.replying = nil; chat.editing = message } label: { Label("تعديل", systemImage: "pencil") } }
        if !message.text.isEmpty { Button { UIPasteboard.general.string = message.text } label: { Label("نسخ", systemImage: "doc.on.doc") } }
        if message.media == "voice" { Button { note = message.text } label: { Label("اقرأ الكلام", systemImage: "text.alignright") } }
        if let before = message.before { Button { note = before } label: { Label("قبل التعديل", systemImage: "clock.arrow.circlepath") } }
        if !message.mine { Button { let s = chat.sheet(of: message.id); paper = s.isEmpty ? "هاي رسالة قديمة، ورقتها مش محفوظة." : s } label: { Label("شو كان قدامها؟", systemImage: "doc.text.magnifyingglass") } }
        if let file = message.file {
            if message.media != "voice" {
                Button { Task { do { try await Media.saveToPhotos(file); note = "انحفظت بالصور." } catch { note = error.localizedDescription } } } label: { Label("احفظها بالصور", systemImage: "square.and.arrow.down") }
            }
            ShareLink(item: Media.url(file)) { Label("مشاركة أو حفظ بالملفات", systemImage: "square.and.arrow.up") }
        }
        Button(role: .destructive) { chat.delete(message) } label: { Label("حذف", systemImage: "trash") }
    }
}

struct Thumbnail: View {
    let file: String
    var fill = false
    @State private var image: UIImage?
    var body: some View {
        ZStack {
            if let image { Image(uiImage: image).resizable().aspectRatio(contentMode: fill ? .fill : .fit) }
            else { Rectangle().fill(.quaternary).aspectRatio(0.8, contentMode: .fit) }
        }
        .task(id: file) {
            let url = Media.url(file)
            image = await Task.detached { UIImage(contentsOfFile: url.path)?.preparingThumbnail(of: CGSize(width: 700, height: 875)) }.value
        }
    }
}

struct VoiceNote: View {
    @ObservedObject private var speaker = Speaker.shared
    let file: String
    let seconds: Double
    @State private var bars: [Float] = []

    var body: some View {
        let on = speaker.playing == file
        HStack(spacing: 10) {
            Button { speaker.toggle(file) } label: { Image(systemName: on ? "stop.circle.fill" : "play.circle.fill").font(.system(size: 32)) }
                .accessibilityLabel(on ? "إيقاف" : "تشغيل الرسالة الصوتية")
            GeometryReader { box in
                HStack(alignment: .center, spacing: 2) {
                    ForEach(bars.indices, id: \.self) { i in
                        Capsule().frame(height: max(3, CGFloat(bars[i]) * 26)).opacity(on && Double(i) / Double(max(bars.count, 1)) < speaker.progress ? 1 : 0.4)
                    }
                }
                .frame(maxHeight: .infinity)
                .contentShape(Rectangle())
                .gesture(DragGesture(minimumDistance: 6).onChanged { v in speaker.jump(file, to: Double(v.location.x / max(box.size.width, 1))) })
            }
            .frame(width: 124, height: 30)
            .environment(\.layoutDirection, .leftToRight)
            if on { Button(speaker.fast ? "1.5×" : "1×") { speaker.fast.toggle() }.font(.caption.bold()).buttonStyle(.bordered).controlSize(.mini) }
            else { Text("\(Int(seconds.rounded())) ث").font(.caption.monospacedDigit()).opacity(0.7) }
        }
        .task(id: file) { let f = file; bars = await Task.detached { Media.outline(f) }.value }
    }
}

struct PhotoView: View {
    @Environment(\.dismiss) private var dismiss
    let file: String
    var body: some View {
        NavigationStack {
            Group { if let image = UIImage(contentsOfFile: Media.url(file).path) { Image(uiImage: image).resizable().scaledToFit() } }
                .frame(maxWidth: .infinity, maxHeight: .infinity).background(.black)
                .toolbar {
                    ToolbarItem(placement: .topBarLeading) { ShareLink(item: Media.url(file)) }
                    ToolbarItem(placement: .topBarTrailing) { Button("تم") { dismiss() } }
                }
        }
    }
}

/// What was said in a call.
struct WordsView: View {
    @Environment(\.dismiss) private var dismiss
    let list: [Message]
    var body: some View {
        NavigationStack {
            List(list) { m in LabeledContent(m.mine ? "أنا" : Persona.name) { Text(m.text).multilineTextAlignment(.leading) } }
                .navigationTitle("المكالمة").navigationBarTitleDisplayMode(.inline)
                .toolbar { ToolbarItem(placement: .topBarTrailing) { Button("تم") { dismiss() } } }
        }
    }
}

struct SearchView: View {
    @EnvironmentObject private var chat: ChatModel
    @State private var text = ""
    @State private var hits: [Message] = []
    var body: some View {
        List(hits) { m in
            VStack(alignment: .leading, spacing: 3) {
                HStack { Text(m.mine ? "أنا" : Persona.name).bold(); Spacer(); Text(m.time, format: .dateTime.day().month().year().hour().minute()) }.font(.caption).foregroundStyle(.secondary)
                Text(m.text).textSelection(.enabled)
            }
        }
        .overlay { if hits.isEmpty { ContentUnavailableView(text.isEmpty ? "اكتب كلمة من رسالة قديمة" : "ما في نتيجة", systemImage: "magnifyingglass") } }
        .searchable(text: $text, prompt: "ابحث بالمحادثة")
        .onChange(of: text) { hits = text.count < 2 ? [] : chat.search(text) }
        .navigationTitle("البحث").navigationBarTitleDisplayMode(.inline)
    }
}

struct GalleryView: View {
    @EnvironmentObject private var chat: ChatModel
    @State private var items: [Message] = []
    @State private var shown: String?
    var body: some View {
        List {
            let photos = items.filter { $0.media == "photo" }, voices = items.filter { $0.media == "voice" }
            if !photos.isEmpty {
                Section("الصور") {
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: 100), spacing: 6)], spacing: 6) {
                        ForEach(photos) { m in
                            Button { shown = m.file } label: { Thumbnail(file: m.file!).clipShape(RoundedRectangle(cornerRadius: 8)) }.buttonStyle(.plain).accessibilityLabel(m.about ?? "صورة")
                        }
                    }
                }
            }
            if !voices.isEmpty {
                Section("التسجيلات") {
                    ForEach(voices) { m in
                        VStack(alignment: .leading, spacing: 4) {
                            VoiceNote(file: m.file!, seconds: m.seconds ?? 0).buttonStyle(.plain)
                            Text(m.text).font(.footnote).foregroundStyle(.secondary).lineLimit(2)
                        }
                        .swipeActions { ShareLink(item: Media.url(m.file!)) }
                    }
                }
            }
        }
        .overlay { if items.isEmpty { ContentUnavailableView("لسا ما في إشي", systemImage: "photo.on.rectangle", description: Text("كل صورها وتسجيلاتها بتنحفظ هون لحالها.")) } }
        .navigationTitle("الصور والتسجيلات").navigationBarTitleDisplayMode(.inline)
        .onAppear { items = chat.gallery() }
        .sheet(item: Binding(get: { shown.map { Name(id: $0) } }, set: { shown = $0?.id })) { PhotoView(file: $0.id) }
    }
    private struct Name: Identifiable { let id: String }
}

/// Three dots while she prepares a message.
struct TypingBubble: View {
    @Environment(\.accessibilityReduceMotion) private var still

    private func glow(_ dot: Int, at time: Date) -> Double {
        if still { return 0.6 }
        let wave: Double = sin(time.timeIntervalSinceReferenceDate * 5 - Double(dot) * 0.9)
        return 0.35 + 0.5 * max(0, wave)
    }

    var body: some View {
        TimelineView(.animation(minimumInterval: 0.05, paused: still)) { timeline in
            HStack(spacing: 5) {
                ForEach(0..<3, id: \.self) { i in
                    Circle().frame(width: 7, height: 7).opacity(glow(i, at: timeline.date))
                }
            }
        }
        .foregroundStyle(.secondary)
        .padding(.horizontal, 14).padding(.vertical, 13)
        .background(Color(.secondarySystemBackground), in: RoundedRectangle(cornerRadius: 16))
        .frame(maxWidth: .infinity, alignment: .trailing)
        .accessibilityLabel("\(Persona.name) تكتب")
    }
}

struct MemoriesView: View {
    @EnvironmentObject private var chat: ChatModel
    @Environment(\.dismiss) private var dismiss
    @State private var search = ""
    @State private var editing: Memory?
    @State private var plans: [ChatModel.Plan] = []
    @State private var recaps: [ChatModel.Recap] = []
    @State private var adding = false
    @State private var text = ""

    private var shown: [Memory] {
        search.isEmpty ? chat.memories : chat.memories.filter { $0.text.localizedStandardContains(search) || $0.subject.localizedStandardContains(search) }
    }

    var body: some View {
        NavigationStack {
            List {
                let asks = shown.filter(\.waiting)
                if !asks.isEmpty {
                    Section {
                        ForEach(asks) { m in
                            VStack(alignment: .leading, spacing: 8) {
                                Text(m.text)
                                HStack {
                                    Button("احفظيها") { chat.change("accept_memory", ["id": m.id]) }.buttonStyle(.borderedProminent)
                                    Button("لا") { chat.change("refuse_memory", ["id": m.id]) }.buttonStyle(.bordered)
                                }.controlSize(.small)
                            }
                        }
                    } header: { Text("بتستنى موافقتك") } footer: { Text("أشياء خاصة، ما بتحفظها ولا بتستعملها إلا إذا وافقت.") }
                }
                if search.isEmpty, !plans.isEmpty {
                    Section {
                        ForEach(plans) { p in
                            VStack(alignment: .leading, spacing: 2) {
                                Text(p.text)
                                if let at = p.at { Group { if p.timed { Text(at, format: .dateTime.weekday(.wide).day().month().hour().minute()) } else { Text(at, format: .dateTime.weekday(.wide).day().month()) } }.font(.caption).foregroundStyle(.secondary) }
                            }.swipeActions { Button("حذف", role: .destructive) { chat.dropPlan(p.id); plans = chat.plans() } }
                        }
                    } header: { Text("مواعيدك") } footer: { Text("لقطتها من حكيك. هي بتعرف فيها، وإيمتى تحكي عنها قرارها.") }
                }
                let kept = recaps.filter { search.isEmpty || $0.text.localizedStandardContains(search) }
                ForEach(Array(Set(kept.map(\.month))).sorted(by: >), id: \.self) { month in
                    Section("ملخص \(HouseView.name(month))") {
                        ForEach(kept.filter { $0.month == month }) { r in Text(r.text).swipeActions { Button("حذف", role: .destructive) { chat.dropRecap(r.id); recaps = chat.recaps() } } }
                    }
                }
                ForEach(["شخصي", "تفضيل", "حدث", "موضوع", "كلمة"], id: \.self) { kind in
                    let list = shown.filter { !$0.waiting && $0.kind == kind }
                    if !list.isEmpty {
                        Section(title(kind)) {
                            ForEach(list) { m in
                                Button { text = m.text; editing = m } label: { Text(m.text).foregroundStyle(Color.primary) }
                                    .accessibilityHint("تعديل")
                                    .swipeActions { Button("حذف", role: .destructive) { chat.change("delete_memory", ["id": m.id]) } }
                            }
                        }
                    }
                }
            }
            .overlay {
                if shown.isEmpty, recaps.isEmpty {
                    ContentUnavailableView(search.isEmpty ? "لسا ما بتعرف عنك إشي" : "ما في نتيجة", systemImage: "brain.head.profile",
                                           description: Text(search.isEmpty ? "بتتعلم من حكيك معها، أو أضف إشي بنفسك." : ""))
                }
            }
            .searchable(text: $search, prompt: "ابحث")
            .navigationTitle("شو بتعرف عني").navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .topBarLeading) { Button { text = ""; adding = true } label: { Image(systemName: "plus") }.accessibilityLabel("إضافة") }
                ToolbarItem(placement: .topBarTrailing) { Button("تم") { dismiss() } }
            }
            .alert("تعديل", isPresented: Binding(get: { editing != nil }, set: { if !$0 { editing = nil } }), presenting: editing) { m in
                TextField("الذكرى", text: $text)
                Button("حفظ") { chat.change("edit_memory", ["id": m.id, "text": text]) }
                Button("حذف", role: .destructive) { chat.change("delete_memory", ["id": m.id]) }
                Button("إلغاء", role: .cancel) {}
            }
            .alert("إشي بدك إياها تعرفه", isPresented: $adding) {
                TextField("مثلًا: بحب المشي بالليل", text: $text)
                Button("حفظ") { chat.change("add_memory", ["text": text]) }
                Button("إلغاء", role: .cancel) {}
            }
        }
        .onAppear { chat.loadMemories(); plans = chat.plans(); recaps = chat.recaps() }
    }

    private func title(_ kind: String) -> String {
        switch kind {
        case "شخصي": return "عنك"
        case "تفضيل": return "شو بتحب وشو بتكره"
        case "حدث": return "أشياء صارت"
        case "كلمة": return "شو بتقصد لما تحكي"
        default: return "أشياء بدها تسألك عنها"
        }
    }
}

struct PartRow: View {
    @EnvironmentObject private var parts: PartsStore
    let group: String
    var what = "تنزيل الملفات"
    var body: some View {
        switch parts.states[group] ?? .missing {
        case .ready:
            LabeledContent("الملفات", value: "جاهزة ✓").swipeActions { Button("حذف", role: .destructive) { parts.delete(group) } }
        case .downloading(let x):
            HStack { ProgressView(value: x); Text("\(Int(x * 100))%").font(.footnote.monospacedDigit()); Button("وقّف") { parts.stop(group) }.font(.footnote) }
        case .missing:
            Button { parts.download(group) } label: { HStack { Text(what).multilineTextAlignment(.leading); Spacer(); Text(Device.gigabytes(UInt64(parts.size(group)))).font(.footnote).foregroundStyle(.secondary) } }
        }
    }
}

struct SettingsView: View {
    @EnvironmentObject private var parts: PartsStore
    @EnvironmentObject private var store: ModelStore
    @EnvironmentObject private var chat: ChatModel
    @Environment(\.dismiss) private var dismiss
    @State private var notices = true
    @State private var confirm: Confirm?
    @State private var asking: PasswordFor?
    @State private var password = ""
    @State private var export: BackupFile?
    @State private var picking = false
    @State private var picked: URL?
    @State private var done: String?
    @State private var counted = ""
    @AppStorage("awake.mode") private var awake = Awake.mode
    @AppStorage("awake.battery") private var least = 30
    @AppStorage("send.right") private var sendRight = true
    @AppStorage("chat.size") private var size = 17.0
    @AppStorage("lock") private var locked = true
    @AppStorage("lock.minutes") private var minutes = 1
    @AppStorage("notice.quiet") private var quiet = false
    @AppStorage("bigring") private var bigring = false
    @AppStorage("wall") private var wall = 5

    private enum Confirm: String, Identifiable { case chat, memories, album, everything, model; var id: String { rawValue } }
    private enum PasswordFor: String, Identifiable { case export, restore; var id: String { rawValue } }

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    toggle("مكالمات", chat.calls, "calls")
                    toggle("صور إلها", chat.photos, "photos")
                    toggle("تدوّر على الإنترنت", chat.internet, "internet")
                } footer: { Text("من الإنترنت بتطلع كلمات البحث بس. محادثاتكم ما بتطلع.") }
                Section {
                    NavigationLink("بروفايلي") { MeView() }
                    NavigationLink("بيتها") { HouseView() }
                }
                Section {
                    Picker("تبعتلك من حالها", selection: Binding(get: { chat.initiative == "off" ? "off" : "some" }, set: { chat.set("initiative", $0) })) {
                        Text("آه، براحتها").tag("some"); Text("لا").tag("off")
                    }
                    if !notices {
                        Button("اسمح بالإشعارات من إعدادات الآيفون") {
                            if let url = URL(string: UIApplication.openNotificationSettingsURLString) { UIApplication.shared.open(url) }
                        }
                    }
                    Picker("صاحية بالخلفية", selection: $awake) { Text("لا").tag("off"); Text("عالشاحن بس").tag("charging"); Text("دايماً").tag("always") }
                    if awake != "off" { Stepper("بتوقف تحت \(least)%", value: $least, in: 10...80, step: 10) }
                    if awake != "off" { Toggle("اتصالها يرن بشاشة كاملة (تجربة)", isOn: $bigring) }
                    Toggle("زر الإرسال عاليمين", isOn: $sendRight)
                    VStack(alignment: .leading) { Text("حجم الكتابة").font(.system(size: size)); Slider(value: $size, in: 14...26, step: 1) }
                    Picker("خلفية المحادثة", selection: $wall) { ForEach(Wall.names.indices, id: \.self) { Text(Wall.names[$0]).tag($0) } }
                } header: { Text("المراسلة") } footer: { Text("رسائلها الجاي بتكتبها وإنتو بتحكوا وبتوصلك حتى والتطبيق مسكّر. «صاحية» بتخليها تكتب جديد بعدها كمان، وبتاخذ بطارية، وبتوقف لحالها لما يسخن التلفون أو إذا سكّرت التطبيق بالسحب.") }
                Section {
                    Toggle("قفل بالوجه", isOn: $locked)
                    if locked {
                        Picker("يقفل", selection: $minutes) { Text("على طول").tag(0); Text("بعد دقيقة").tag(1); Text("بعد 5 دقايق").tag(5); Text("بعد ساعة").tag(60) }
                        Text("بيقفل لما تطلع، ولما تتركه مفتوح بدون ما تلمسه.").font(.footnote).foregroundStyle(.secondary)
                    }
                    Toggle("الإشعار بدون نص الرسالة", isOn: $quiet)
                    Button("امسح المحادثة", role: .destructive) { confirm = .chat }
                    Button("امسح ذكرياتها عني", role: .destructive) { confirm = .memories }
                    Button("امسح ألبومها من التلفون", role: .destructive) { confirm = .album }
                    Button("امسح كل إشي", role: .destructive) { confirm = .everything }
                } header: { Text("الخصوصية") } footer: { Text("كل بياناتك على هالجهاز بس. صوركم وتسجيلاتكم صارت جوا التطبيق ورا القفل، ومش بتطبيق «الملفات».") }
                Section {
                    Button("اعمل نسخة احتياطية") { password = ""; asking = .export }
                    Button("رجّع نسخة") { picking = true }
                } header: { Text("النسخة الاحتياطية") } footer: {
                    Text(done ?? "ملف واحد مشفّر فيه الذكريات والمحادثة والصور والتسجيلات. إذا نسيت كلمة سره ما حدا بيقدر يفتحه.")
                }
                Section {
                    NavigationLink("قيس السرعة") { NumbersView() }
                }
            }
            .navigationTitle("الإعدادات").navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .topBarTrailing) { Button("تم") { dismiss() } } }
            .task { notices = await Notices.shared.allowed() }
            .confirmationDialog(question, isPresented: Binding(get: { confirm != nil }, set: { if !$0 { confirm = nil } }), titleVisibility: .visible, presenting: confirm) { what in
                Button("امسح", role: .destructive) {
                    switch what {
                    case .chat: chat.clearChat()
                    case .memories: chat.clearMemories()
                    case .album: chat.clearAlbum()
                    case .everything: chat.wipe()
                    case .model: Task { await chat.close(); store.delete(); dismiss() }
                    }
                }
            }
            .alert(asking == .restore ? "كلمة سر النسخة" : "اختار كلمة سر للنسخة", isPresented: Binding(get: { asking != nil }, set: { if !$0 { asking = nil } }), presenting: asking) { what in
                SecureField("كلمة السر", text: $password)
                Button(what == .export ? "اعمل النسخة" : "رجّع") { run(what) }
                Button("إلغاء", role: .cancel) {}
            } message: { what in
                Text(what == .export ? "6 خانات أو أكثر. احفظها عندك." : "الذكريات والمحادثة الموجودة هسا بتتبدّل باللي بالنسخة.")
            }
            .fileExporter(isPresented: Binding(get: { export != nil }, set: { if !$0 { export = nil } }), document: export, contentType: .data,
                          defaultFilename: "\(Persona.id)-backup.\(Persona.id)") { result in
                if case .success = result { done = "انحفظت النسخة. " + counted }
            }
            .fileImporter(isPresented: $picking, allowedContentTypes: [.data]) { result in
                guard case .success(let url) = result else { return }
                let scoped = url.startAccessingSecurityScopedResource()
                defer { if scoped { url.stopAccessingSecurityScopedResource() } }
                let copy = URL.temporaryDirectory.appending(path: "restore-\(Persona.id)"); try? FileManager.default.removeItem(at: copy)
                do { try FileManager.default.copyItem(at: url, to: copy); picked = copy } catch { let why = error.localizedDescription; done = why; return }
                password = ""
                asking = .restore
            }
        }
    }

    private var missing: Int { PartsStore.groups.filter { !parts.ready($0) }.count }

    private func toggle(_ title: String, _ on: Bool, _ key: String) -> some View {
        Toggle(title, isOn: Binding(get: { on }, set: { chat.set(key, $0 ? "on" : "off") }))
    }

    private var question: String {
        switch confirm {
        case .chat: return "بتنمسح كل الرسائل. الذكريات بتضل."
        case .memories: return "بتنمسح الأشياء اللي حفظتها من الحكي. المحادثة وألبومها ومعلوماتك بيضلوا."
        case .album: return "بتنمسح صورها من التلفون بس. على الكمبيوتر بتضل، وبترجع لما تكبس «حدّث»."
        case .everything: return "بتنمسح الرسائل والذكريات والألبوم والإعدادات. إذا ما عندك نسخة احتياطية ما بترجع. مين هي ومين إنت (الأعصاب) بيضلوا."
        default: return "بينمسح ملف عقلها بس، ولازم تنزّله من جديد عشان ترجع تحكي. المحادثة والذكريات والصور بيضلوا."
        }
    }

    private func run(_ what: PasswordFor) {
        do {
            if what == .export {
                guard password.count >= 6 else { throw MindError(errorDescription: "كلمة السر قصيرة. لازم 6 خانات أو أكثر.") }
                let made = try chat.exportBackup(password: password)
                counted = made.missing == 0 ? "فيها \(made.pictures) صورة وتسجيل، كلهم." : "فيها \(made.pictures) صورة وتسجيل. ناقص \(made.missing) لأن ملفاتهم مش موجودة."
                // The save window can only open after the password window is gone.
                Task { try? await Task.sleep(for: .milliseconds(400)); export = BackupFile(url: made.url) }
            } else if let picked {
                try chat.importBackup(picked, password: password)
                done = "رجعت النسخة."
            }
        } catch { let why = error.localizedDescription; done = why }
        password = ""
    }
}

struct NumbersView: View {
    @EnvironmentObject private var chat: ChatModel
    @EnvironmentObject private var store: ModelStore
    @State private var copied = false

    var body: some View {
        TimelineView(.periodic(from: .now, by: 1)) { _ in
            List {
                Section("الجهاز هسا") {
                    LabeledContent("ذاكرة \(Persona.name)", value: Device.gigabytes(Device.footprint))
                    LabeledContent("ذاكرة متاحة إلها", value: Device.gigabytes(Device.available))
                    if let t = CallModel.shared.times { LabeledContent("آخر رد بمكالمة", value: String(format: "سمعت %.1f، فكّرت %.1f، جهّزت الصوت %.1f ث", locale: Locale(identifier: "en_US_POSIX"), t.hear, t.think, t.speak)) }
                    LabeledContent("الحرارة", value: Device.heat)
                    if let battery = Device.battery { LabeledContent("البطارية", value: "\(battery)%") }
                    LabeledContent("وقت فتح العقل", value: ChatModel.number(chat.loadSeconds) + " ث")
                }
                Section {
                    if chat.testing {
                        HStack { ProgressView(); Text("سؤال \(min(chat.measures.count + 1, ChatModel.questions.count)) من \(ChatModel.questions.count)") }
                        Button("وقّف الاختبار", role: .destructive) { chat.stopTest() }
                    } else {
                        Button("ابدأ الاختبار") { copied = false; Task { await chat.runTest() } }.disabled(chat.phase != .ready)
                    }
                    Button(copied ? "انتسخ" : "انسخ التقرير") {
                        UIPasteboard.general.string = chat.report
                        copied = true
                    }.disabled(chat.measures.isEmpty || chat.testing)
                } header: { Text("الاختبار") } footer: { Text("ثلاث رسايل ثابتة بتمشي بنفس طريق الرد الحقيقي: تفكير وبعده كتابة. ما بتدخل بمحادثتك. لما يخلص انسخ التقرير وابعتلي ياه.") }
                ForEach(chat.measures) { m in
                    VStack(alignment: .leading, spacing: 4) {
                        Text(m.question).lineLimit(1)
                        Text("تفكير \(ChatModel.number(m.thinking)) ث، كتابة \(ChatModel.number(m.writing)) ث · \(ChatModel.number(m.speed)) رمز/ث").font(.caption).foregroundStyle(.secondary)
                    }
                }
                Section {
                    LabeledContent("النموذج", value: chat.modelName.isEmpty ? "—" : chat.modelName)
                    if case .ready(let size) = store.state { LabeledContent("الحجم", value: Device.gigabytes(size)) }
                }
            }
        }
        .safeAreaInset(edge: .bottom) { NavigationLink { FreezeView() } label: { Label("سجل التعليق", systemImage: "waveform.path.ecg").font(.footnote.bold()).padding(10) } }
        .navigationTitle("عن التطبيق").navigationBarTitleDisplayMode(.inline)
    }
}
