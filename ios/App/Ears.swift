import Foundation
import whisper

/// Turns what he says in a call into text, on this device.
final class Ears: @unchecked Sendable {
    static let shared = Ears()
    private let queue = DispatchQueue(label: "room.ears", qos: .userInitiated)
    private var context: OpaquePointer?

    func open(_ file: URL) async -> Bool {
        await withCheckedContinuation { done in
            queue.async {
                if self.context == nil {
                    var options = whisper_context_default_params()
                    options.use_gpu = true
                    options.flash_attn = true
                    self.context = whisper_init_from_file_with_params(file.path, options)
                }
                done.resume(returning: self.context != nil)
            }
        }
    }

    func close() async {
        await withCheckedContinuation { (done: CheckedContinuation<Void, Never>) in
            queue.async {
                if let c = self.context { whisper_free(c) }
                self.context = nil
                done.resume()
            }
        }
    }

    /// 16 kHz sound in, Arabic text out. Empty when nothing was really said.
    func hear(_ sound: [Float]) async -> String {
        await withCheckedContinuation { done in
            queue.async {
                guard let c = self.context else { done.resume(returning: ""); return }
                var p = whisper_full_default_params(WHISPER_SAMPLING_GREEDY)
                p.n_threads = 4
                p.no_timestamps = true
                p.single_segment = true
                p.print_progress = false; p.print_realtime = false; p.print_special = false; p.print_timestamps = false
                p.suppress_nst = true
                p.audio_ctx = Int32(min(1500, max(512, sound.count / 320 + 128))) // she listens only as long as he spoke
                // Very short sounds are padded, the model expects at least one second.
                let audio = sound.count < 17_600 ? sound + [Float](repeating: 0, count: 17_600 - sound.count) : sound
                let result = "ar".withCString { language in "حكي فلسطيني عادي بين اثنين: شو، هسا، بدي، كيفك، وينك، منيح.".withCString { hint in
                    p.language = language
                    p.initial_prompt = hint
                    return whisper_full(c, p, audio, Int32(audio.count))
                } }
                var text = ""
                if result == 0 {
                    for i in 0..<whisper_full_n_segments(c) where whisper_full_get_segment_no_speech_prob(c, i) < 0.7 {
                        text += String(cString: whisper_full_get_segment_text(c, i))
                    }
                }
                done.resume(returning: Self.real(text))
            }
        }
    }

    /// Whisper learned from subtitles and invents their closing lines when it hears noise.
    static func real(_ raw: String) -> String {
        let text = raw.replacingOccurrences(of: #"[\[(\*♪].*?[\])\*♪]"#, with: "", options: .regularExpression).trimmingCharacters(in: .whitespacesAndNewlines)
        let invented = ["نانسي قنقر", "اشترك", "القناة", "شكرا على المشاهدة", "شكرًا على المشاهدة", "شكراً على المشاهدة", "ترجمة", "حكي فلسطيني عادي بين اثنين"]
        if invented.contains(where: { text.contains($0) }) { return "" }
        return text.contains(where: \.isLetter) ? text : ""
    }
}
