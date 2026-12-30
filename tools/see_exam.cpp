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
    auto ep = mtmd_context_params_default(); ep.use_gpu = false; ep.n_threads = 4; ep.warmup = false; ep.print_timings = false; ep.image_max_tokens = atoi(getenv("LOOK") ? getenv("LOOK") : "280"); mtmd::context_ptr eyes(mtmd_init_from_file(v[2], model, ep)); if (!eyes || !mtmd_support_vision(eyes.get())) { puts("NO EYES"); return 2; }
    const string me = string(v[3]) + ":";
    struct ask { const char * name; string before, after, stop; };
    struct shot { const char * en, * col, * ar; };
    const std::vector<shot> all = {{"a boy in a yellow shirt playing football in the street", "yellow, grey", "ولد لابس بلوزة صفرا بيلعب طابة بالحارة"}, {"red tomatoes and green cucumbers in a wooden box at the market", "red, green, brown", "بندورة حمرا وخيار أخضر بصندوق خشب بالسوق"}, {"a mountain with snow under a clear sky", "white, blue", "جبل عليه ثلج أبيض والسما زرقا"}, {"a bunch of keys on a black table", "silver, black", "مفاتيح فضية على طاولة سودا"}, {"an old man in a brown jacket sitting on a bench", "brown, green", "ختيار لابس جاكيت بني وقاعد على بنك"},
        {"two purple flowers in a glass of water", "purple, green", "وردتين بنفسجي بكاسة مي"}, {"a girl with an orange umbrella walking in the rain", "orange, grey", "بنت معها شمسية برتقالية وماشية بالمطر"}, {"a pair of white shoes next to a door", "white, brown", "حذا أبيض جنب الباب"}};
    auto sheet = [&](int from, int n) { string o = "Photos from a phone. What each one shows, its colors, and the same in Palestinian Arabic.\n\n"; for (int k = 0; k < n; ++k) { auto & x = all[from + k]; o += "Photo " + std::to_string(k + 1) + "\nShows: " + x.en + "\nColors: " + x.col + "\nعربي: " + x.ar + "\n\n"; } return o + "Photo " + std::to_string(n + 1) + "\n"; };
    const std::vector<ask> asks = { {"أول", sheet(0, 5), "\nShows:", "\n\n"}, {"ثاني", sheet(4, 4), "\nShows:", "\n\n"} };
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
            auto * s = llama_sampler_chain_init(llama_sampler_chain_default_params()); llama_sampler_chain_add(s, llama_sampler_init_top_k(1)); llama_sampler_chain_add(s, llama_sampler_init_temp(0.1f)); llama_sampler_chain_add(s, llama_sampler_init_dist(7)); string out;
            for (int g = 0; g < 64; ++g) { auto t = llama_sampler_sample(s, ctx, -1); if (llama_vocab_is_eog(vocab, t)) break; char b[256]; int m = llama_token_to_piece(vocab, t, b, sizeof b, 0, false); if (m > 0) out.append(b, m); size_t e = out.find(q.stop, 1); if (e != string::npos) { out.resize(e); break; } auto bt = llama_batch_get_one(&t, 1); if (llama_decode(ctx, bt)) break; }
            llama_sampler_free(s); for (char & c : out) if (c == '\n') c = ' '; printf("  %s =>%s\n", q.name, out.c_str()); fflush(stdout);
        }
    }
}
