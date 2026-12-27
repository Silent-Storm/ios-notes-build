import SwiftUI
import UniformTypeIdentifiers

struct RootView: View {
    @EnvironmentObject private var store: ModelStore
    @EnvironmentObject private var chat: ChatModel
    @EnvironmentObject private var call: CallModel
    @EnvironmentObject private var lock: Lock
    @Environment(\.scenePhase) private var scene
    @State private var update: Data?
    @State private var done: String?

    private func open(_ url: URL) {
        let scoped = url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        update = try? Data(contentsOf: url)
        if update == nil { done = "ما قدرت أفتح الملف." }
    }

    var body: some View {
        NavigationStack {
            Group {
                if store.isReady { ChatView() } else { SetupView() }
            }
            .navigationTitle(Persona.name)
            .navigationBarTitleDisplayMode(.inline)
        }
        .alert(Persona.name, isPresented: Binding(get: { chat.problem != nil }, set: { if !$0 { chat.problem = nil } })) {
            Button("تمام") {}
        } message: { Text(chat.problem ?? "") }
        .fullScreenCover(isPresented: Binding(get: { call.state != .none }, set: { if !$0 { call.hangUp() } })) { CallView() }
        .task(id: store.isReady) {
            if store.isReady { await chat.open(store.file) }
        }
        .onOpenURL { open($0) }
        .alert("تحديث \(Persona.name)", isPresented: Binding(get: { update != nil }, set: { if !$0 { update = nil } }), presenting: update) { data in
            Button("حدّث") { do { done = "تحدّثت: " + (try chat.update(from: data)) } catch { done = error.localizedDescription } }
            Button("إلغاء", role: .cancel) {}
        } message: { _ in Text("بتتغيّر شخصيتها وأسلوبها حسب الملف. رسائلكم وذكرياتها بتضل زي ما هي. افتح بس ملفات إنت بتعرف مصدرها.") }
        .alert("تحديث \(Persona.name)", isPresented: Binding(get: { done != nil }, set: { if !$0 { done = nil } })) { Button("تمام") {} } message: { Text(done ?? "") }
        .onChange(of: scene) { _, now in
            if now == .background { call.hold(); Speaker.shared.stop(); chat.wentAway(); lock.close() }
            if now == .active { chat.becameActive(); call.resume(); Task { await lock.open() } }
        }
        .overlay { if lock.closed || (scene != .active && Lock.wanted && call.state == .none) { LockView() } }
        .task { await lock.open() }
    }
}

struct SetupView: View {
    @EnvironmentObject private var store: ModelStore
    @State private var picking = false

    var body: some View {
        VStack(spacing: 20) {
            Spacer()
            Text("أول مرة لازم عقل").font(.title2.bold())
            Text("ملف واحد حجمه تقريبًا 3.1 جيجا. بينزل مرة وحدة، وبعدها كل إشي بيشتغل بدون إنترنت.")
                .multilineTextAlignment(.center).foregroundStyle(.secondary)

            switch store.state {
            case .downloading(let received, let total):
                ProgressView(value: min(Double(received), Double(total)), total: Double(max(total, 1)))
                Text("\(Device.gigabytes(UInt64(max(received, 0)))) من \(Device.gigabytes(UInt64(max(total, 0))))")
                    .font(.footnote.monospacedDigit()).foregroundStyle(.secondary)
                Button("إيقاف مؤقت") { store.pause() }.buttonStyle(.bordered)
            case .copying:
                ProgressView("عم بنسخ الملف…")
            default:
                Button { store.download() } label: {
                    Text(store.canResume ? "كمّل التنزيل" : "تنزيل (الأفضل Wi‑Fi)").frame(maxWidth: .infinity)
                }
                .buttonStyle(.borderedProminent).controlSize(.large)
                Button("عندي الملف على الجهاز") { picking = true }
            }
            if let problem = store.problem {
                Text(problem).font(.footnote).foregroundStyle(.red).multilineTextAlignment(.center)
            }
            Spacer()
        }
        .padding(24)
        .frame(maxWidth: 520)
        .fileImporter(isPresented: $picking, allowedContentTypes: [UTType(filenameExtension: "gguf") ?? .data, .data]) { result in
            if case .success(let url) = result { store.importModel(from: url) }
        }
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

    private enum Page: String, Identifiable { case memories, settings; var id: String { rawValue } }

    var body: some View {
        VStack(spacing: 0) {
            if chat.showHelp { HelpCard { chat.showHelp = false } }
            ScrollViewReader { proxy in
                ScrollView {
                    LazyVStack(spacing: 6) {
                        if chat.messages.isEmpty { hint }
                        ForEach(Array(chat.messages.enumerated()), id: \.element.id) { i, message in
                            if i == 0 || !Calendar.current.isDate(message.time, inSameDayAs: chat.messages[i - 1].time) {
                                Text(message.time, format: .dateTime.weekday(.wide).day().month())
                                    .font(.caption).foregroundStyle(.secondary).padding(.top, 10)
                            }
                            Bubble(message: message, quoted: chat.quoted(message.replyTo)) { id in
                                withAnimation { proxy.scrollTo(id, anchor: .center) }
                            }
                                .padding(.top, i > 0 && chat.messages[i - 1].mine != message.mine ? 6 : 0)
                        }
                        if chat.typing { TypingBubble().transition(.opacity) }
                        Color.clear.frame(height: 1).id("end")
                    }
                    .padding()
                }
                .scrollDismissesKeyboard(.interactively)
                .defaultScrollAnchor(.bottom)
                .onChange(of: chat.messages.last?.id) { withAnimation { proxy.scrollTo("end", anchor: .bottom) } }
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
                    Button("جرّب مرة ثانية") { Task { await chat.open(store.file) } }.font(.footnote.bold())
                }
                .padding(12).background(Color(.secondarySystemBackground))
            }
            Divider()
            if let m = chat.editing ?? chat.replying { attached(m) }
            input
        }
        .toolbar {
            ToolbarItem(placement: .principal) {
                VStack(spacing: 0) {
                    Text(Persona.name).font(.headline)
                    if let status { Text(status).font(.caption2).foregroundStyle(chat.typing || chat.drawing != nil ? Color.accentColor : .secondary) }
                }
            }
            ToolbarItem(placement: .topBarLeading) {
                Button { page = .memories } label: { Image(systemName: chat.waitingMemories > 0 ? "brain.head.profile.fill" : "brain.head.profile") }
                    .accessibilityLabel(chat.waitingMemories > 0 ? "الذكريات، في إشي بستنى موافقتك" : "الذكريات")
            }
            if chat.calls {
                ToolbarItem(placement: .topBarTrailing) {
                    Button { call.dial() } label: { Image(systemName: "phone") }.accessibilityLabel("اتصل فيها").disabled(chat.phase != .ready || chat.drawing != nil)
                }
            }
            ToolbarItem(placement: .topBarTrailing) {
                Button { page = .settings } label: { Image(systemName: "gearshape") }.accessibilityLabel("الإعدادات")
            }
        }
        .onChange(of: lock.closed) { if lock.closed { page = nil } } // nothing stays open over the lock
        .sheet(item: $page) { page in
            switch page {
            case .memories: MemoriesView()
            case .settings: SettingsView()
            }
        }
    }

    private var status: String? {
        if let drawing = chat.drawing { return drawing }
        if chat.typing { return "تكتب…" }
        return chat.phase == .opening || chat.phase == .closed ? "عم تصحى…" : nil
    }

    private var hint: some View {
        Text("ابعتلها أول رسالة.").foregroundStyle(.secondary).padding(.top, 80)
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

    private var input: some View {
        HStack(alignment: .bottom, spacing: 10) {
            TextField("رسالة", text: $draft, axis: .vertical)
                .lineLimit(1...5).focused($writing)
                .padding(.horizontal, 14).padding(.vertical, 10)
                .background(Color(.secondarySystemBackground), in: RoundedRectangle(cornerRadius: 20))
            Button {
                chat.send(draft)
                draft = ""
            } label: { Image(systemName: "arrow.up.circle.fill").font(.system(size: 34)) }
                .accessibilityLabel("إرسال")
                .disabled(chat.testing || draft.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
        }
        .padding(12)
    }
}

/// Pictures taken ahead of time, so one can arrive at once.
struct AlbumView: View {
    @EnvironmentObject private var chat: ChatModel
    @EnvironmentObject private var parts: PartsStore
    @State private var items: [String] = []
    @State private var count = 6

    var body: some View {
        List {
            Section {
                if let s = chat.session {
                    HStack { ProgressView(value: Double(s.done), total: Double(max(s.total, 1))); Text("\(s.done) من \(s.total)").font(.footnote.monospacedDigit()) }
                    Button("وقّف الجلسة", role: .destructive) { chat.stopSession() }
                } else if (parts.states["photos"] ?? .missing) == .ready {
                    Picker("كم صورة", selection: $count) { ForEach([3, 6, 10, 16], id: \.self) { Text("\($0)").tag($0) } }
                    Button("ابدأ جلسة تصوير") { chat.startSession(count) }
                } else { Text("نزّل ملفات الصور أول إشي من الإعدادات.").foregroundStyle(.secondary) }
            } footer: { Text("أحسن وقت بالليل، والتلفون عالشاحن وهالصفحة مفتوحة. ما بتقدر ترد عليك لحد ما تخلص أو توقّفها. كل صورة بتنبعت مرة وحدة.") }
            if !items.isEmpty {
                Section("جاهزة") {
                    LazyVGrid(columns: [GridItem(.adaptive(minimum: 100), spacing: 6)], spacing: 6) {
                        ForEach(items, id: \.self) { f in
                            Thumbnail(file: f).clipShape(RoundedRectangle(cornerRadius: 8))
                                .contextMenu { Button("امسحها", role: .destructive) { chat.dropFromAlbum(f); items = chat.album().map(\.file) } }
                        }
                    }
                }
            }
        }
        .navigationTitle("ألبومها").navigationBarTitleDisplayMode(.inline)
        .onAppear { items = chat.album().map(\.file) }
        .onChange(of: chat.albumReady) { items = chat.album().map(\.file) }
    }
}

/// Shown when a message sounds like danger. It comes from the app, not from her.
struct HelpCard: View {
    let close: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text("إذا في خطر عليك هسا، لا تضل لحالك.").font(.headline)
            Text("هالتطبيق ما بيقدر يساعدك زي إنسان. اتصل بحدا قريب منك، أو بأحد هالأرقام.").font(.subheadline)
            HStack {
                Link("إسعاف 101", destination: URL(string: "tel:101")!).buttonStyle(.borderedProminent)
                Link("دعم نفسي 1201", destination: URL(string: "tel:1201")!).buttonStyle(.bordered)
                Spacer()
                Button("إخفاء", action: close).font(.footnote)
            }
        }
        .padding(16)
        .background(Color(.secondarySystemBackground))
    }
}

struct Bubble: View {
    @EnvironmentObject private var lock: Lock
    @EnvironmentObject private var chat: ChatModel
    let message: Message
    let quoted: Message?
    let jump: (Int) -> Void
    @State private var pull: CGFloat = 0
    @State private var open: Sheet? = nil
    @State private var note: String? = nil

    private enum Sheet: Identifiable { case photo(String), words([Message]); var id: String { if case .photo(let f) = self { return f }; return "words" } }

    var body: some View {
        Group {
            if message.media == "call" { callLine } else { bubble }
        }
        .onChange(of: lock.closed) { if lock.closed { open = nil } }
        .sheet(item: $open) { what in
            switch what {
            case .photo(let file): PhotoView(file: file)
            case .words(let list): WordsView(list: list)
            }
        }
        .alert(Persona.name, isPresented: Binding(get: { note != nil }, set: { if !$0 { note = nil } })) { Button("تمام") {} } message: { Text(note ?? "") }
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
            content
            HStack(spacing: 4) {
                if message.edited { Text("معدّلة") }
                Text(message.time, format: .dateTime.hour().minute())
            }.font(.caption2).opacity(0.65)
        }
        .padding(.horizontal, 12).padding(.vertical, 8)
        .foregroundStyle(message.mine ? Color.white : Color.primary)
        .background(message.mine ? Color.accentColor : Color(.secondarySystemBackground), in: RoundedRectangle(cornerRadius: 16))
        .contextMenu { menu }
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
            if let file = message.file { picture(file).onTapGesture { open = .photo(file) } }
            if !message.text.isEmpty { Text(message.text) }
            if let link = message.link.flatMap(URL.init(string:)) {
                Link(destination: link) {
                    VStack(alignment: .leading, spacing: 1) {
                        Text(message.title ?? "").font(.footnote.bold()).lineLimit(2).multilineTextAlignment(.leading)
                        Label(message.source ?? "", systemImage: "arrow.up.forward").font(.caption2).opacity(0.7)
                    }
                }
            }
            if let more = message.extraLink.flatMap(URL.init(string:)) { Link("Apple Music", destination: more).font(.caption2) }
        default:
            Text(message.text).textSelection(.disabled)
        }
    }

    private func picture(_ file: String) -> some View {
        Thumbnail(file: file).frame(width: 230).clipShape(RoundedRectangle(cornerRadius: 12))
    }

    @ViewBuilder private var menu: some View {
        Button { chat.editing = nil; chat.replying = message } label: { Label("رد", systemImage: "arrowshape.turn.up.left") }
        if message.mine { Button { chat.replying = nil; chat.editing = message } label: { Label("تعديل", systemImage: "pencil") } }
        if !message.text.isEmpty { Button { UIPasteboard.general.string = message.text } label: { Label("نسخ", systemImage: "doc.on.doc") } }
        if message.media == "voice" { Button { note = message.text } label: { Label("اقرأ الكلام", systemImage: "text.alignright") } }
        if let before = message.before { Button { note = before } label: { Label("قبل التعديل", systemImage: "clock.arrow.circlepath") } }
        if let file = message.file {
            if message.media != "voice" {
                Button { Task { do { try await Media.saveToPhotos(file); note = "انحفظت بالصور." } catch { note = error.localizedDescription } } } label: { Label("احفظها بالصور", systemImage: "square.and.arrow.down") }
            }
            ShareLink(item: Media.url(file)) { Label("مشاركة أو حفظ بالملفات", systemImage: "square.and.arrow.up") }
        }
    }
}

struct Thumbnail: View {
    let file: String
    @State private var image: UIImage?
    var body: some View {
        ZStack {
            if let image { Image(uiImage: image).resizable().scaledToFit() }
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

    var body: some View {
        let on = speaker.playing == file
        HStack(spacing: 10) {
            Button { speaker.toggle(file) } label: { Image(systemName: on ? "stop.circle.fill" : "play.circle.fill").font(.system(size: 32)) }
                .accessibilityLabel(on ? "إيقاف" : "تشغيل الرسالة الصوتية")
            ProgressView(value: on ? min(1, speaker.progress) : 0).frame(width: 110)
            Text("\(Int(seconds.rounded())) ث").font(.caption.monospacedDigit()).opacity(0.7)
        }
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
                ForEach(["شخصي", "تفضيل", "حدث", "موضوع"], id: \.self) { kind in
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
                if shown.isEmpty {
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
        .onAppear { chat.loadMemories() }
    }

    private func title(_ kind: String) -> String {
        switch kind {
        case "شخصي": return "عنك"
        case "تفضيل": return "شو بتحب وشو بتكره"
        case "حدث": return "أشياء صارت"
        default: return "أشياء بدها تسألك عنها"
        }
    }
}

struct PartRow: View {
    @EnvironmentObject private var parts: PartsStore
    let group: String
    var body: some View {
        switch parts.states[group] ?? .missing {
        case .ready:
            LabeledContent("الملفات", value: "جاهزة ✓").swipeActions { Button("حذف", role: .destructive) { parts.delete(group) } }
        case .downloading(let x):
            HStack { ProgressView(value: x); Text("\(Int(x * 100))%").font(.footnote.monospacedDigit()); Button("وقّف") { parts.stop(group) }.font(.footnote) }
        case .missing:
            Button("تنزيل الملفات (\(Device.gigabytes(UInt64(parts.size(group)))))") { parts.download(group) }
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
    @State private var picked: Data?
    @State private var done: String?
    @State private var pickingUpdate = false
    @AppStorage("awake") private var awake = false
    @AppStorage("lock") private var locked = true
    @State private var updated: String?

    private enum Confirm: String, Identifiable { case chat, everything, model; var id: String { rawValue } }
    private enum PasswordFor: String, Identifiable { case export, restore; var id: String { rawValue } }

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    Picker("الغياب", selection: Binding(get: { chat.absence }, set: { chat.set("absence", $0) })) {
                        Text("طبيعي").tag("natural"); Text("خفيف").tag("light"); Text("بدون").tag("off")
                    }
                    Picker("تبعتلك من حالها", selection: Binding(get: { chat.initiative }, set: { chat.set("initiative", $0) })) {
                        Text("أكثر").tag("more"); Text("شوي").tag("some"); Text("لا").tag("off")
                    }
                } header: { Text("طريقة المراسلة") } footer: {
                    Text("طبيعي: مرات بتتأخر لحد 10 دقايق. خفيف: لحد دقيقة. وإذا كنت متضايق بترد فورًا بكل الأحوال.")
                }
                if !notices {
                    Section {
                        Button("اسمح بالإشعارات من إعدادات الآيفون") {
                            if let url = URL(string: UIApplication.openNotificationSettingsURLString) { UIApplication.shared.open(url) }
                        }
                    } footer: { Text("بدونها ما بتوصلك رسائلها والتطبيق مسكّر.") }
                }
                Section {
                    NavigationLink("ابحث بالمحادثة") { SearchView() }
                    NavigationLink("الصور والتسجيلات") { GalleryView() }
                }
                Section {
                    toggle("رسائل صوتية", chat.voiceNotes, "voice")
                    toggle("صور إلها", chat.photos, "photos")
                    if chat.photos { PartRow(group: "photos") }
                    if chat.photos { NavigationLink("ألبومها (\(chat.albumReady) جاهزة)") { AlbumView() } }
                    toggle("مكالمات", chat.calls, "calls")
                    if chat.calls { PartRow(group: "calls") }
                } header: { Text("الصور والمكالمات") } footer: { Text(parts.problem ?? "بتنزل مرة وحدة، الأفضل Wi‑Fi. الصورة بتنرسم على تلفونك وبتاخذ وقت، وبهالوقت ما بتقدر ترد عليك.") }
                Section {
                    toggle("تدوّر على الإنترنت", chat.internet, "internet")
                } footer: { Text("لأغاني وصور ومعلومات بتشاركك إياها. بتطلع كلمات البحث بس، لمواقع Apple Music وويكيميديا. محادثاتكم وذكرياتها ما بتطلع.") }
                Section {
                    Toggle("خلّيها صاحية بالخلفية", isOn: $awake)
                    Toggle("قفل بالوجه", isOn: $locked)
                } footer: { Text("صاحية: بتكتبلك وإنت برا التطبيق بدون ما تفتحه. بتاخذ بطارية، وبتوقف لحالها تحت 30% أو لما يسخن التلفون. وإذا سكّرت التطبيق بالسحب بتوقف.") }
                Section {
                    Button("اعمل نسخة احتياطية") { password = ""; asking = .export }
                    Button("رجّع نسخة") { picking = true }
                } header: { Text("نسخة احتياطية") } footer: {
                    Text(done ?? "ملف واحد مشفّر فيه الذكريات ونص المحادثة. الصور والتسجيلات مش جواته، بتلاقيها بتطبيق «الملفات». إذا نسيت كلمة سره ما حدا بيقدر يفتحه.")
                }
                Section {
                    Button("حدّث \(Persona.name) من ملف") { pickingUpdate = true }
                    .fileImporter(isPresented: $pickingUpdate, allowedContentTypes: [UTType(filenameExtension: "chatup") ?? .data, .json, .data]) { result in
                        guard case .success(let url) = result else { return }
                        let scoped = url.startAccessingSecurityScopedResource()
                        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
                        do { updated = "تحدّثت: " + (try chat.update(from: Data(contentsOf: url))) } catch { updated = error.localizedDescription }
                    }
                    if chat.updateTitle != nil { Button("ارجع للشخصية الأصلية", role: .destructive) { chat.resetUpdate() } }
                } header: { Text("تحديث \(Persona.name)") } footer: { Text(updated ?? chat.updateTitle.map { "التحديث الحالي: \($0)" } ?? "ملف صغير بيغيّر شخصيتها وأسلوبها بدون تطبيق جديد.") }
                Section("العقل") {
                    NavigationLink("القياسات والاختبار") { NumbersView() }
                    if case .ready(let size) = store.state { LabeledContent("الحجم", value: Device.gigabytes(size)) }
                    Button("احذف العقل", role: .destructive) { confirm = .model }
                }
                Section {
                    Button("امسح المحادثة", role: .destructive) { confirm = .chat }
                    Button("امسح كل إشي بتعرفه عني", role: .destructive) { confirm = .everything }
                } footer: { Text("كل بياناتك على هالجهاز بس، محمية بقفل الآيفون.") }
            }
            .navigationTitle("الإعدادات").navigationBarTitleDisplayMode(.inline)
            .toolbar { ToolbarItem(placement: .topBarTrailing) { Button("تم") { dismiss() } } }
            .task { notices = await Notices.shared.allowed() }
            .confirmationDialog(question, isPresented: Binding(get: { confirm != nil }, set: { if !$0 { confirm = nil } }), titleVisibility: .visible, presenting: confirm) { what in
                Button("امسح", role: .destructive) {
                    switch what {
                    case .chat: chat.clearChat()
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
                if case .success = result { done = "انحفظت النسخة." }
            }
            .fileImporter(isPresented: $picking, allowedContentTypes: [.data]) { result in
                guard case .success(let url) = result else { return }
                let scoped = url.startAccessingSecurityScopedResource()
                defer { if scoped { url.stopAccessingSecurityScopedResource() } }
                picked = try? Data(contentsOf: url)
                password = ""
                asking = .restore
            }
        }
    }

    private func toggle(_ title: String, _ on: Bool, _ key: String) -> some View {
        Toggle(title, isOn: Binding(get: { on }, set: { chat.set(key, $0 ? "on" : "off") }))
    }

    private var question: String {
        switch confirm {
        case .chat: return "بتنمسح كل الرسائل. الذكريات بتضل."
        case .everything: return "بتنمسح الرسائل والذكريات والإعدادات نهائيًا. إذا ما عندك نسخة احتياطية ما بترجع."
        default: return "بينمسح عقلها ولازم تنزّله من جديد. الذكريات والمحادثة بتضل."
        }
    }

    private func run(_ what: PasswordFor) {
        do {
            if what == .export {
                guard password.count >= 6 else { throw MindError(errorDescription: "كلمة السر قصيرة. لازم 6 خانات أو أكثر.") }
                let data = try chat.exportBackup(password: password)
                // The save window can only open after the password window is gone.
                Task { try? await Task.sleep(for: .milliseconds(400)); export = BackupFile(data: data) }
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
                } header: { Text("الاختبار") } footer: { Text("ثلاث أسئلة ثابتة لقياس السرعة. ما بتأثر على محادثتك.") }
                ForEach(chat.measures) { m in
                    VStack(alignment: .leading, spacing: 4) {
                        Text(m.question).lineLimit(1)
                        Text("أول كلمة \(ChatModel.number(m.firstToken)) ث · \(ChatModel.number(m.speed)) رمز/ث").font(.caption).foregroundStyle(.secondary)
                    }
                }
                Section { LabeledContent("النموذج", value: chat.modelName.isEmpty ? "—" : chat.modelName) }
            }
        }
        .navigationTitle("القياسات").navigationBarTitleDisplayMode(.inline)
    }
}
