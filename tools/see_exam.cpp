// What does a brain see in ordinary pictures, asked in the ways of her page? usage: see_exam brain.gguf eyes.gguf name name:w:h:file.rgb ...
#include "llama.h"
#include "mtmd.h"
#include "mtmd-helper.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>
using std::string;
int main(int n, char ** v) {
    llama_log_set([](ggml_log_level l, const char * t, void *) { if (l >= GGML_LOG_LEVEL_ERROR) fputs(t, stderr); }, nullptr); mtmd_helper_log_set([](ggml_log_level l, const char * t, void *) { if (l >= GGML_LOG_LEVEL_ERROR) fputs(t, stderr); }, nullptr);
    llama_backend_init(); auto mp = llama_model_default_params(); mp.n_gpu_layers = 0; auto * model = llama_model_load_from_file(v[1], mp); if (!model) return 1;
    auto cp = llama_context_default_params(); cp.n_ctx = 2048; cp.n_batch = 512; cp.n_threads = cp.n_threads_batch = 4; auto * ctx = llama_init_from_model(model, cp); auto * vocab = llama_model_get_vocab(model);
    auto ep = mtmd_context_params_default(); ep.use_gpu = false; ep.n_threads = 4; ep.warmup = false; ep.print_timings = false; ep.image_max_tokens = 280; mtmd::context_ptr eyes(mtmd_init_from_file(v[2], model, ep)); if (!eyes || !mtmd_support_vision(eyes.get())) { puts("NO EYES"); return 2; }
    const string me = string(v[3]) + ":", shown = "# الأربعاء المسا.\nهو: (صورة: كاسة شاي حمرا على طاولة خشب بنية، وجنبها كعك) شوفي\n" + me + " صحتين\nهو: (صورة: شارع فاضي وسيارتين بيض، والسما زرقا)\n" + me + " وين هاد؟\n# الأربعاء المسا.\nهو: ";
    struct ask { const char * name; string before, after, stop; };
    const std::vector<ask> asks = {
        {"وصف بصفحتها", "# الأربعاء المسا.\nهو: ", "(صورة:", ")"}, {"وصف مع مثالين", shown, "(صورة:", ")"},
        {"سؤال شو هاي", "# الأربعاء المسا.\nهو: ", "\nهو: شو في بالصورة؟\n" + me, "\n"}, {"سؤال الألوان", "# الأربعاء المسا.\nهو: ", "\nهو: شو الألوان اللي بالصورة؟\n" + me, "\n"},
        {"وصف عام", "", "\nوصف الصورة بالعربي:", "\n"}, {"english", "", "\nCaption:", "\n"} };
    for (int i = 4; i < n; ++i) {
        string a = v[i]; size_t x = a.find(':'), y = a.find(':', x + 1), z = a.find(':', y + 1); int w = atoi(a.c_str() + x + 1), h = atoi(a.c_str() + y + 1); std::ifstream f(a.substr(z + 1), std::ios::binary); std::vector<uint8_t> px((std::istreambuf_iterator<char>(f)), {});
        printf("\nPIC %s\n", a.substr(0, x).c_str()); mtmd::bitmap_ptr pic(mtmd_bitmap_init(w, h, px.data())); std::vector<float> seen;
        for (auto & q : asks) {
            const auto t0 = std::chrono::steady_clock::now(); llama_memory_clear(llama_get_memory(ctx), true); const string text = q.before + mtmd_default_marker() + q.after; mtmd_input_text in{}; in.text = text.c_str(); in.text_len = text.size(); in.add_special = true; in.parse_special = true;
            mtmd::input_chunks_ptr ch(mtmd_input_chunks_init()); const mtmd_bitmap * ps[] = {pic.get()}; if (mtmd_tokenize(eyes.get(), ch.get(), &in, ps, 1)) { puts("tokenize"); return 3; }
            llama_pos at = 0; int bad = 0; const size_t k = mtmd_input_chunks_size(ch.get());
            for (size_t c = 0; c < k && !bad; ++c) { auto * one = mtmd_input_chunks_get(ch.get(), c);
                if (mtmd_input_chunk_get_type(one) == MTMD_INPUT_CHUNK_TYPE_TEXT) bad = mtmd_helper_eval_chunk_single(eyes.get(), ctx, one, at, 0, 512, c + 1 == k, &at);
                else { if (seen.empty()) { if (mtmd_encode_chunk(eyes.get(), one)) { bad = 1; break; } const size_t len = mtmd_input_chunk_get_n_tokens(one) * llama_model_n_embd_inp(model); auto * e = mtmd_get_output_embd(eyes.get()); seen.assign(e, e + len); printf("  tokens %zu, eye %.1fs\n", mtmd_input_chunk_get_n_tokens(one), std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()); }
                    bad = mtmd_helper_decode_image_chunk(eyes.get(), ctx, one, seen.data(), at, 0, 512, &at, nullptr, nullptr); } }
            if (bad) { printf("  eval failed %d\n", bad); return 4; }
            auto * s = llama_sampler_chain_init(llama_sampler_chain_default_params()); llama_sampler_chain_add(s, llama_sampler_init_top_k(20)); llama_sampler_chain_add(s, llama_sampler_init_temp(0.2f)); llama_sampler_chain_add(s, llama_sampler_init_dist(7)); string out;
            for (int g = 0; g < 48; ++g) { auto t = llama_sampler_sample(s, ctx, -1); if (llama_vocab_is_eog(vocab, t)) break; char b[256]; int m = llama_token_to_piece(vocab, t, b, sizeof b, 0, false); if (m > 0) out.append(b, m); size_t e = out.find(q.stop, 1); if (e != string::npos) { out.resize(e); break; } auto bt = llama_batch_get_one(&t, 1); if (llama_decode(ctx, bt)) break; }
            llama_sampler_free(s); for (char & c : out) if (c == '\n') c = ' '; printf("  %s =>%s\n", q.name, out.c_str()); fflush(stdout);
        }
    }
}
