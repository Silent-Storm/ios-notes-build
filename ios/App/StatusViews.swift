import PhotosUI
import SwiftUI

/// Her picture, with a ring around it while there is something new to look at.
struct StoryRing: View {
    let new: Bool
    let any: Bool
    var size: CGFloat = 34
    var body: some View {
        HerFace().frame(width: size, height: size).clipShape(Circle())
            .padding(any ? 3 : 0)
            .overlay { if any { Circle().strokeBorder(new ? AnyShapeStyle(LinearGradient(colors: [Look.rose, Color(red: 0.93, green: 0.72, blue: 0.55)], startPoint: .topLeading, endPoint: .bottomTrailing)) : AnyShapeStyle(Color.secondary.opacity(0.4)), lineWidth: new ? 2.5 : 1.5) } }
    }
}

/// What the words of a status stand on. The same words always get the same colour.
struct StatusPaper: View {
    let text: String
    private static let colours: [(Color, Color)] = [(.init(red: 0.45, green: 0.20, blue: 0.42), .init(red: 0.78, green: 0.36, blue: 0.45)), (.init(red: 0.10, green: 0.30, blue: 0.38), .init(red: 0.16, green: 0.50, blue: 0.50)),
                                                    (.init(red: 0.20, green: 0.18, blue: 0.40), .init(red: 0.42, green: 0.32, blue: 0.62)), (.init(red: 0.45, green: 0.26, blue: 0.14), .init(red: 0.74, green: 0.47, blue: 0.26))]
    var body: some View {
        let c = Self.colours[text.unicodeScalars.reduce(0) { ($0 &+ Int($1.value)) & 0xFFFF } % Self.colours.count]
        LinearGradient(colors: [c.0, c.1], startPoint: .top, endPoint: .bottom)
    }
}

/// One after the other: a touch on the left goes on, on the right goes back. He can answer any of hers.
struct StatusView: View {
    @EnvironmentObject private var chat: ChatModel
    @EnvironmentObject private var lock: Lock
    @ObservedObject private var speaker = Speaker.shared
    @Environment(\.dismiss) private var dismiss
    let list: [Status]
    @State private var at = 0
    @State private var answer = ""
    @FocusState private var writing: Bool

    private var one: Status? { list.indices.contains(at) ? list[at] : nil }

    var body: some View {
        ZStack {
            Color.black.ignoresSafeArea()
            if let one {
                page(one)
                HStack(spacing: 0) { // reading order: the next one is on the left
                    Color.clear.contentShape(Rectangle()).onTapGesture { step(-1) }.accessibilityLabel("اللي قبلها").accessibilityAddTraits(.isButton)
                    Color.clear.contentShape(Rectangle()).onTapGesture { step(1) }.accessibilityLabel("اللي بعدها").accessibilityAddTraits(.isButton)
                }
                VStack(spacing: 10) {
                    HStack(spacing: 4) { ForEach(list.indices, id: \.self) { i in Capsule().fill(.white.opacity(i <= at ? 0.95 : 0.35)).frame(height: 3) } }.accessibilityHidden(true)
                    HStack(spacing: 10) {
                        if !one.mine { HerFace().frame(width: 34, height: 34).clipShape(Circle()) }
                        VStack(alignment: .leading, spacing: 0) {
                            Text(one.mine ? "حالتك" : Persona.name).font(.subheadline.bold())
                            Text(one.time, format: .relative(presentation: .named)).font(.caption).opacity(0.8)
                        }
                        Spacer()
                        if one.mine { Button(role: .destructive) { chat.dropStatus(one); dismiss() } label: { Image(systemName: "trash").font(.title3).frame(width: 44, height: 44) }.accessibilityLabel("احذفها") }
                        Button { dismiss() } label: { Image(systemName: "xmark").font(.title3).frame(width: 44, height: 44) }.accessibilityLabel("سكّر")
                    }
                    Spacer()
                    if one.kind == "song" { song(one) }
                    if !one.mine { reply(one) } else if one.seen { Label("شافتها", systemImage: "eye").font(.footnote) }
                }
                .foregroundStyle(.white).padding(.horizontal, 14).padding(.vertical, 8)
            }
        }
        .onAppear { guard !list.isEmpty else { dismiss(); return }; at = list.firstIndex { !$0.seen && !$0.mine } ?? 0; look() }
        .onChange(of: list.count) { if list.isEmpty { dismiss() } else if at >= list.count { at = list.count - 1 } } // the last one may run out while it is open
        .onChange(of: at) { speaker.stop(); look() }
        .onDisappear { speaker.stop(); chat.loadStatuses() }
        .onChange(of: lock.closed) { if lock.closed { dismiss() } }
    }

    private func look() { if let one { chat.see(one) } }
    private func step(_ n: Int) {
        if writing { writing = false; return }
        let next = at + n
        if next < 0 { return }
        if next >= list.count { dismiss() } else { withAnimation(.easeInOut(duration: 0.15)) { at = next } }
    }

    @ViewBuilder private func page(_ s: Status) -> some View {
        if let file = s.file, let image = UIImage(contentsOfFile: Media.url(file).path) {
            Image(uiImage: image).resizable().scaledToFit().ignoresSafeArea(edges: .bottom)
                .overlay(alignment: .bottom) { if !s.text.isEmpty { Text(s.text).font(.title3).multilineTextAlignment(.center).padding(12).background(.black.opacity(0.45), in: RoundedRectangle(cornerRadius: 12)).foregroundStyle(.white).padding(.bottom, 110) } }
        } else {
            StatusPaper(text: s.kind == "song" ? (s.title ?? "") : s.text).ignoresSafeArea()
            Text(s.kind == "song" ? "🎵\n" + (s.title ?? "") : s.text).font(.title.bold()).multilineTextAlignment(.center).foregroundStyle(.white).minimumScaleFactor(0.6).padding(34)
        }
    }

    private func song(_ s: Status) -> some View {
        HStack(spacing: 14) {
            if let file = s.preview { VoiceNote(file: file, seconds: 30).foregroundStyle(.white) }
            if let link = s.link.flatMap(URL.init(string:)) { Link(destination: link) { Label(s.source ?? "الرابط", systemImage: "arrow.up.forward").font(.footnote) } }
        }.padding(.bottom, 6)
    }

    private func reply(_ s: Status) -> some View {
        HStack(spacing: 8) {
            TextField("ردّ على حالتها", text: $answer, prompt: Text("ردّ على حالتها").foregroundStyle(.white.opacity(0.7))).focused($writing)
                .padding(.horizontal, 14).padding(.vertical, 10).background(.white.opacity(0.18), in: Capsule()).submitLabel(.send).onSubmit { send(s) }
            if answer.trimmingCharacters(in: .whitespaces).isEmpty {
                Button { chat.answer(s, "❤️"); dismiss() } label: { Image(systemName: "heart").font(.title2).frame(width: 44, height: 44) }.accessibilityLabel("ابعت قلب")
            } else { Button { send(s) } label: { Image(systemName: "arrow.up.circle.fill").font(.system(size: 34)) }.accessibilityLabel("إرسال") }
        }
    }
    private func send(_ s: Status) {
        guard !answer.trimmingCharacters(in: .whitespaces).isEmpty else { return }
        chat.answer(s, answer); answer = ""; dismiss()
    }
}

/// His own status: words, a picture, or both. Only she sees it.
struct NewStatusView: View {
    @EnvironmentObject private var chat: ChatModel
    @EnvironmentObject private var lock: Lock
    @Environment(\.dismiss) private var dismiss
    @State private var text = ""
    @State private var picture: UIImage?
    @State private var chosen: PhotosPickerItem?
    @FocusState private var writing: Bool

    var body: some View {
        NavigationStack {
            ZStack {
                if let picture { Color.black; Image(uiImage: picture).resizable().scaledToFit() } else { StatusPaper(text: text) }
                TextField("شو في ببالك؟", text: $text, prompt: Text("شو في ببالك؟").foregroundStyle(.white.opacity(0.7)), axis: .vertical).focused($writing)
                    .font(.title2.bold()).multilineTextAlignment(.center).foregroundStyle(.white).lineLimit(1...7).padding(18)
                    .background(picture == nil ? Color.clear : Color.black.opacity(0.4), in: RoundedRectangle(cornerRadius: 12)).padding(24)
                    .frame(maxHeight: .infinity, alignment: picture == nil ? .center : .bottom)
            }
            .ignoresSafeArea(edges: .bottom)
            .navigationTitle("حالة جديدة").navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .topBarLeading) { Button("إلغاء") { dismiss() } }
                ToolbarItem(placement: .topBarLeading) { PhotosPicker(selection: $chosen, matching: .images) { Image(systemName: "photo") }.accessibilityLabel("صورة") }
                ToolbarItem(placement: .topBarTrailing) {
                    Button("نزّلها") { chat.post(text.trimmingCharacters(in: .whitespacesAndNewlines), picture: picture); dismiss() }.bold()
                        .disabled(text.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty && picture == nil)
                }
            }
        }
        .onAppear { writing = true }
        .onChange(of: chosen) { _, item in
            guard let item else { return }
            Task { if let d = try? await item.loadTransferable(type: Data.self), let i = UIImage(data: d) { picture = i }; chosen = nil }
        }
        .onChange(of: lock.closed) { if lock.closed { dismiss() } }
    }
}

/// The row of statuses on her page.
struct StatusRow: View {
    @EnvironmentObject private var chat: ChatModel
    @State private var open: Which?
    private enum Which: String, Identifiable { case hers, his, new; var id: String { rawValue } }
    var body: some View {
        HStack(spacing: 22) {
            if chat.statusesOn {
                Button { if !chat.hers.isEmpty { open = .hers } } label: {
                    VStack(spacing: 6) { StoryRing(new: chat.hers.contains { !$0.seen }, any: !chat.hers.isEmpty, size: 58); Text(chat.hers.isEmpty ? "ما نزّلت إشي" : "حالتها").font(.caption) }
                }.disabled(chat.hers.isEmpty)
            }
            Button { open = chat.his.isEmpty ? .new : .his } label: {
                VStack(spacing: 6) {
                    ZStack { Circle().fill(Color.accentColor.opacity(0.15)); Image(systemName: chat.his.isEmpty ? "plus" : "person.fill").font(.title3) }.frame(width: 64, height: 64)
                    Text(chat.his.isEmpty ? "نزّل حالة" : "حالتك").font(.caption)
                }
            }
            if !chat.his.isEmpty { Button { open = .new } label: { VStack(spacing: 6) { ZStack { Circle().fill(Color.accentColor.opacity(0.15)); Image(systemName: "plus").font(.title3) }.frame(width: 64, height: 64); Text("كمان وحدة").font(.caption) } } }
            Spacer(minLength: 0)
        }
        .buttonStyle(.plain).foregroundStyle(Color.primary)
        .fullScreenCover(item: $open) { w in
            switch w {
            case .hers: StatusView(list: chat.hers)
            case .his: StatusView(list: chat.his)
            case .new: NewStatusView()
            }
        }
    }
}
