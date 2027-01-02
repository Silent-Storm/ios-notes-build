#include "room_core.h"
#include "llama.h"
#ifdef ROOM_EYES
#include "mtmd.h"
#include "mtmd-helper.h"
#endif
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
using clk = std::chrono::steady_clock;
double ms_since(clk::time_point t) {
    return std::chrono::duration<double, std::milli>(clk::now() - t).count();
}
// Moves whole UTF-8 characters out of `pending`. An unfinished character stays for the next token;
// bytes that can never become a character turn into U+FFFD, so callers always get valid text.
std::string take_utf8(std::string & pending) {
    std::string out;
    size_t i = 0;
    while (i < pending.size()) {
        unsigned char c = (unsigned char) pending[i];
        size_t need = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c >> 4) == 14 ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
        size_t have = need ? 1 : 0;
        while (have && have < need && i + have < pending.size() && ((unsigned char) pending[i + have] & 0xC0) == 0x80) ++have;
        if (need && have == need) { out.append(pending, i, need); i += need; continue; }
        if (need && i + have == pending.size()) break; // unfinished
        out += "\xEF\xBF\xBD";
        i += have ? have : 1;
    }
    pending.erase(0, i);
    return out;
}
struct turn { std::string user, reply; };
}

struct room_engine {
    llama_model *       model = nullptr;
    llama_context *     ctx   = nullptr;
    llama_sampler *     smpl  = nullptr;
    uint32_t            seed  = 1;         // moved on with every new chain, so two drafts never repeat each other
    llama_batch_ext *   batch = nullptr;
    const llama_vocab * vocab = nullptr;
    room_options       opts{};
    std::string         system;
    std::deque<turn>    history;
    std::vector<turn>   behind;             // the last turns of `history` that were not read yet
    std::vector<turn>   given;              // sample exchanges from an update file
    int32_t             pos = 0, side_pos = 0;
    std::vector<llama_token> paged;         // what stands in the conversation when it is written as one page
    std::vector<llama_token> side;          // what the last side thought began with; the next one of the same kind does not read it again
    int32_t             mark = -1;          // where the last exchange begins, so it can be taken back
    int32_t             seq = 0;            // 0 the conversation, 1 a side thought that leaves it untouched
    bool                primed = false;
    bool                gemma  = false;     // Gemma 4 turns, otherwise ChatML (Qwen)
    std::string         open_turn;          // what comes before each new reply
    std::atomic<bool>   cancel{false}, enough{false};
    std::atomic<int32_t> pace{0};
    std::atomic<int64_t> touched{0};        // ms, when he last touched the screen
    bool                 clean = false;     // stopped between two steps: what was read until there is whole
    static int64_t clock_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    // Between two steps the screen gets its turn. False when the work was cancelled meanwhile.
    bool breathe(bool reading) {
        const int p = opts.n_gpu_layers == 0 ? 0 : pace.load();
        if (p > 0) { llama_synchronize(ctx); std::this_thread::sleep_for(std::chrono::milliseconds(p == 1 ? 8 : reading ? 24 : 12)); }
        while (p == 2 && !cancel.load() && clock_ms() - touched.load() < 1500) std::this_thread::sleep_for(std::chrono::milliseconds(40));
        return !cancel.load();
    }
    std::mutex          mu;

    void tok(std::vector<llama_token> & out, const std::string & s, bool special) const {
        if (s.empty()) return;
        int n = -llama_tokenize(vocab, s.data(), (int) s.size(), nullptr, 0, false, special);
        if (n <= 0) return;
        size_t at = out.size();
        out.resize(at + n);
        llama_tokenize(vocab, s.data(), (int) s.size(), out.data() + at, n, false, special);
    }
    // The text of the user is never parsed for control tokens.
    void put_turn(std::vector<llama_token> & o, const char * role, const std::string & t) const {
        tok(o, std::string(gemma ? "<|turn>" : "<|im_start|>") + role + "\n", true);
        tok(o, t, false);
        tok(o, turn_end(), true);
    }
    const char * turn_end() const { return gemma ? "<turn|>\n" : "<|im_end|>\n"; }
    void put_user(std::vector<llama_token> & o, const std::string & t) const { put_turn(o, "user", t); }
    void put_reply(std::vector<llama_token> & o, const std::string & t) const { put_turn(o, gemma ? "model" : "assistant", t); }
    void open_reply(std::vector<llama_token> & o) const { tok(o, open_turn, true); }
    // The persona and a few sample exchanges that set the dialect. The samples are never part of the history.
    void put_system(std::vector<llama_token> & o) const {
        if (llama_vocab_get_add_bos(vocab)) o.push_back(llama_vocab_bos(vocab));
        put_turn(o, "system", system);
        for (auto & s : given.empty() ? samples() : given) put_exchange(o, s);
    }
    void put_exchange(std::vector<llama_token> & o, const turn & t) const {
        if (!t.user.empty()) put_user(o, t.user);
        if (!t.reply.empty()) put_reply(o, t.reply);
    }
    static const std::vector<turn> & samples() {
        static const std::vector<turn> s = { // used when no file gives others
            {"كيفك؟", "منيحة، وإنت؟ شو أخبارك اليوم؟"},
            {"رجعت من الشغل", "الحمدلله عالسلامة\nكيف كان يومك؟"},
            {"زهقان", "يلا لعبة: بحر ولا جبل؟"},
        };
        return s;
    }
    void wipe() {
        llama_memory_clear(llama_get_memory(ctx), true);
        pos = side_pos = 0; mark = -1;
        primed = false; behind.clear(); side.clear(); paged.clear();
    }
    void forget_side() { if (side.empty()) return; side.clear(); if (!llama_memory_seq_rm(llama_get_memory(ctx), 1, -1, -1)) wipe(); }
    std::atomic<float> again{0.5f}; // how far she keeps from the words she has just used
    room_status tell(int fed, const char * grammar, float temperature, int32_t max_tokens, room_piece_cb cb, void * user);
    // 0 ok, 1 cancelled, 2 failed
    int feed(const std::vector<llama_token> & t) {
        int32_t & at = seq ? side_pos : pos;
        clean = false;
        for (size_t i = 0; i < t.size(); ) {
            if (!breathe(t.size() > 1)) { clean = true; return 1; }
            const int p = opts.n_gpu_layers == 0 ? 0 : pace.load(), step = std::min<int>((int) llama_n_batch(ctx), p == 0 ? 256 : p == 1 ? 96 : 48); // one long step is one long wait for the screen
            int n = std::min<int>(step, (int) (t.size() - i));
            llama_batch_ext_clear(batch);
            for (int k = 0; k < n; ++k) {
                int32_t idx = llama_batch_ext_add_token(batch, seq, t[i + k]);
                if (idx < 0) return 2;
                llama_pos p = at + k;
                llama_batch_ext_set_pos(batch, idx, &p);
            }
            llama_batch_ext_set_output_logits(batch, n - 1, true);
            int r = llama_process(ctx, LLAMA_PROCESS_TYPE_DECODE, batch);
            if (r == 2) return 1;
            if (r != 0) return 2;
            at += n; i += (size_t) n;
            if (t.size() > 1 && opts.n_gpu_layers != 0) llama_synchronize(ctx); // steps do not pile up on the chip, so a cancel is felt at once
        }
        return 0;
    }
};

room_options room_default_options(void) {
    room_options o;
    o.n_ctx = 8192; o.n_threads = 4; o.n_gpu_layers = -1;
    o.max_reply = 320; o.temperature = 0.95f; o.seed = 0;
    return o;
}

static llama_sampler * make_chain(room_engine * e, float temperature) {
    llama_sampler * c = llama_sampler_chain_init(llama_sampler_chain_default_params());
    llama_sampler_chain_add(c, llama_sampler_init_penalties(llama_vocab_n_tokens(e->vocab), 128, 1.0f, 0.0f, e->again));
    llama_sampler_chain_add(c, llama_sampler_init_top_k(40));
    llama_sampler_chain_add(c, llama_sampler_init_top_p(0.9f, 1));
    llama_sampler_chain_add(c, llama_sampler_init_temp(temperature));
    llama_sampler_chain_add(c, llama_sampler_init_dist(e->seed++));
    return c;
}

void room_pace(room_engine * e, int32_t pace) { if (e) e->pace = pace; }
void room_set_again(room_engine * e, float weight) { if (e) e->again = weight < 0 ? 0 : weight > 1.5f ? 1.5f : weight; }
void room_touched(room_engine * e) { if (e) e->touched = room_engine::clock_ms(); }

void room_set_heat(room_engine * e, float temperature) {
    if (!e) return;
    std::lock_guard<std::mutex> l(e->mu);
    if (e->smpl) llama_sampler_free(e->smpl);
    e->smpl = make_chain(e, temperature);
}

room_engine * room_open(const char * path, const char * system, room_options o, char * err, int32_t err_len) {
    auto fail = [&](const char * m) { if (err && err_len > 0) snprintf(err, err_len, "%s", m); };
    static std::once_flag once;
    std::call_once(once, [] {
        llama_log_set([](enum ggml_log_level l, const char * t, void *) {
            if (l >= GGML_LOG_LEVEL_ERROR) fputs(t, stderr);
        }, nullptr);
        llama_backend_init();
    });
    auto * e = new room_engine;
    e->opts = o;
    e->system = system ? system : "";

    llama_model_params mp = llama_model_default_params();
    mp.n_gpu_layers = o.n_gpu_layers;
    static ggml_backend_dev_t none[] = {nullptr};
    if (o.n_gpu_layers == 0) mp.devices = none; // the graphics chip is not touched at all, iOS forbids it in the background
    e->model = llama_model_load_from_file(path, mp);
    if (!e->model) { fail("model_load_failed"); room_close(e); return nullptr; }
    e->vocab = llama_model_get_vocab(e->model);

    llama_context_params cp = llama_context_default_params();
    cp.n_ctx = o.n_ctx; cp.n_batch = 512; cp.n_ubatch = 512;
    cp.n_seq_max = 2 + ROOM_MOST_DRAFTS; cp.kv_unified = true;
    if (o.n_gpu_layers == 0) { cp.offload_kqv = false; cp.op_offload = false; }
    cp.n_threads = o.n_threads; cp.n_threads_batch = o.n_threads;
    // On the chip the steps are short and a cancel waits for the end of one: without this callback each step goes out in small
    // pieces that leave the screen its turns. On the ordinary processor a step is slow, there it is broken off inside.
    if (o.n_gpu_layers == 0) { cp.abort_callback = [](void * u) { return ((room_engine *) u)->cancel.load(); }; cp.abort_callback_data = e; }
    e->ctx = llama_init_from_model(e->model, cp);
    if (!e->ctx) { fail("context_failed"); room_close(e); return nullptr; }

    auto single = [&](const char * t) { std::vector<llama_token> v; e->tok(v, t, true); return v.size() == 1; };
    e->gemma = single("<|turn>") && single("<turn|>");
    if (!e->gemma && !(single("<|im_start|>") && single("<|im_end|>"))) { fail("unsupported_model"); room_close(e); return nullptr; }
    const char * tmpl = llama_model_chat_template(e->model, nullptr);
    const std::string t = tmpl ? tmpl : "";
    if (e->gemma) {
        // Larger Gemma 4 models want an empty thought before a direct answer; the small ones do not.
        const bool empty_thought = t.find("<|channel>thought\\n<channel|>") != std::string::npos;
        e->open_turn = std::string("<|turn>model\n") + (empty_thought ? "<|channel>thought\n<channel|>" : "");
    } else {
        e->open_turn = "<|im_start|>assistant\n<think>\n\n</think>\n\n";
    }

    e->batch = llama_batch_ext_init(e->ctx);
    e->seed = o.seed ? o.seed : LLAMA_DEFAULT_SEED;
    room_set_heat(e, o.temperature);
    return e;
}

void room_close(room_engine * e) {
    if (!e) return;
    e->cancel = true;
    {
        std::lock_guard<std::mutex> l(e->mu);
        if (e->smpl)  llama_sampler_free(e->smpl);
        if (e->batch) llama_batch_ext_free(e->batch);
        if (e->ctx)   llama_free(e->ctx);
        if (e->model) llama_model_free(e->model);
    }
    delete e;
}

void room_cancel(room_engine * e) { if (e) e->cancel = true; }
void room_enough(room_engine * e) { if (e) e->enough = true; }

void room_reset(room_engine * e) {
    if (!e) return;
    std::lock_guard<std::mutex> l(e->mu);
    e->history.clear();
    e->wipe();
    llama_sampler_reset(e->smpl);
}

namespace {
std::string no_space(const std::string & s) {
    std::string o;
    for (char c : s) if (c != ' ' && c != '\n' && c != '\r' && c != '\t') o += c;
    return o;
}
// Her words are tidied after she writes them (an emoji less, a line cut). That is still the same reply,
// and reading the whole conversation again for it would only make her slow.
bool nearly(const std::string & a, const std::string & b) {
    if (no_space(a) == no_space(b)) return true;
    auto split = [](const std::string & s) { std::vector<std::string> v; std::string w; for (char c : s + " ") if (strchr(" \n\r\t.,!?", c)) { if (!w.empty()) v.push_back(w); w.clear(); } else w += c; return v; };
    const auto x = split(a), y = split(b);
    if (x.empty() || y.empty()) return false;
    std::vector<std::string> rest = y; size_t hit = 0;
    for (auto & w : x) { auto f = std::find(rest.begin(), rest.end(), w); if (f != rest.end()) { ++hit; rest.erase(f); } }
    return hit * 10 >= 7 * std::max(x.size(), y.size());
}
bool same(const turn & a, const turn & b) { return no_space(a.user) == no_space(b.user) && nearly(a.reply, b.reply); }
}

void room_set_system(room_engine * e, const char * text) {
    if (!e || !text) return;
    std::lock_guard<std::mutex> l(e->mu);
    if (e->system == text) return;
    e->system = text;
    e->wipe();
}

void room_set_history(room_engine * e, const char * const * users, const char * const * replies, int32_t n) {
    if (!e) return;
    std::lock_guard<std::mutex> l(e->mu);
    std::deque<turn> want;
    for (int32_t i = 0; i < n; ++i) want.push_back({users[i], replies[i]});
    // The engine may have dropped its oldest turns, so its history has to be the end of the wanted one.
    const size_t have = e->history.size();
    bool ok = have <= want.size() && (have > 0 || want.empty());
    for (size_t i = 0; ok && i < have; ++i) ok = same(e->history[i], want[want.size() - have + i]);
    if (ok) return;
    // Only the end differs: the last answer is tried again, another draft was sent, or something was added.
    // What stands before it was read already and stays; the new end is read together with the next message.
    if (e->primed && e->behind.empty() && !want.empty()) {
        size_t like = 0; // the oldest turns may have been dropped here, so the wanted ones are lined up with the first turn still known
        size_t skip = 0; if (have) { while (skip < want.size() && !same(e->history[0], want[skip])) ++skip; } else skip = want.size();
        if (skip < want.size()) while (like < have && skip + like < want.size() && same(e->history[like], want[skip + like])) ++like;
        const bool whole = like == have, but_last = like + 1 == have && e->mark >= 0;
        const size_t rest = want.size() - skip - like;
        if (like && (whole || but_last) && (skip == 0 || want.size() > have) && rest <= 6) {
            if (but_last) { if (!llama_memory_seq_rm(llama_get_memory(e->ctx), 0, e->mark, -1)) { e->history = std::move(want); e->wipe(); return; } e->pos = e->mark; e->mark = -1; e->history.pop_back(); }
            for (size_t i = skip + like; i < want.size(); ++i) { e->history.push_back(want[i]); e->behind.push_back(want[i]); }
            return;
        }
    }
    if (e->primed && e->mark >= 0 && have == 1 && want.empty() && llama_memory_seq_rm(llama_get_memory(e->ctx), 0, e->mark, -1)) { e->pos = e->mark; e->mark = -1; e->history.clear(); return; }
    e->history = std::move(want);
    e->wipe();
}

// Checking the rules against every token of the vocabulary is slow, so the free choice is tried first
// and the whole vocabulary is only filtered when that choice breaks the rules.
static llama_token pick(room_engine * e, llama_sampler * chain, llama_sampler * rules) {
    const float * logits = llama_get_logits_ith(e->ctx, -1);
    const int n = llama_vocab_n_tokens(e->vocab);
    std::vector<llama_token_data> all((size_t) n);
    auto choose = [&](bool filtered) {
        for (int i = 0; i < n; ++i) all[i] = {i, logits[i], 0.0f};
        llama_token_data_array a = {all.data(), all.size(), -1, false};
        if (filtered) llama_sampler_apply(rules, &a);
        llama_sampler_apply(chain, &a);
        return a.data[a.selected].id;
    };
    llama_token t = choose(false);
    if (rules) {
        llama_token_data one = {t, 1.0f, 0.0f};
        llama_token_data_array a = {&one, 1, -1, false};
        llama_sampler_apply(rules, &a);
        if (a.data[0].logit == -INFINITY) t = choose(true);
        llama_sampler_accept(rules, t);
    }
    llama_sampler_accept(chain, t);
    return t;
}

room_status room_engine::tell(int r, const char * grammar, float temperature, int32_t max_tokens, room_piece_cb cb, void * user) {
    llama_sampler * chain = llama_sampler_chain_init(llama_sampler_chain_default_params());
    llama_sampler * rules = nullptr;
    room_status status = ROOM_TRUNCATED;
    if (grammar) {
        rules = llama_sampler_init_grammar(vocab, grammar, "root");
        if (!rules) r = 2;
    }
    llama_sampler_chain_add(chain, llama_sampler_init_top_k(40));
    llama_sampler_chain_add(chain, llama_sampler_init_top_p(0.9f, 1));
    llama_sampler_chain_add(chain, llama_sampler_init_temp(temperature));
    llama_sampler_chain_add(chain, llama_sampler_init_dist(seed++));
    std::string pending;
    if (r != 0) status = r == 1 ? ROOM_CANCELLED : ROOM_ERROR;
    for (int i = 0; r == 0 && i < max_tokens; ++i) {
        llama_token t = pick(this, chain, rules);
        if (llama_vocab_is_eog(vocab, t)) { status = ROOM_OK; break; }
        char buf[256];
        int n = llama_token_to_piece(vocab, t, buf, sizeof buf, 0, false);
        if (n > 0) {
            pending.append(buf, n);
            std::string part = take_utf8(pending);
            if (!part.empty() && cb) cb(part.c_str(), user);
        }
        r = feed({t});
        if (r != 0) status = r == 1 ? ROOM_CANCELLED : ROOM_ERROR;
    }
    llama_sampler_free(chain);
    if (rules) llama_sampler_free(rules);
    // The question stays, the answer goes.
    if (!llama_memory_seq_rm(llama_get_memory(ctx), 1, status == ROOM_OK || status == ROOM_TRUNCATED ? (llama_pos) side.size() : -1, -1) || status == ROOM_ERROR) wipe();
    else if (status == ROOM_CANCELLED) side.clear();
    seq = 0; side_pos = 0;
    return status;
}

void room_set_samples(room_engine * e, const char * const * users, const char * const * replies, int32_t n) {
    if (!e) return;
    std::lock_guard<std::mutex> l(e->mu);
    std::vector<turn> want;
    for (int32_t i = 0; i < n; ++i) want.push_back({users[i], replies[i]});
    bool same_ones = want.size() == e->given.size();
    for (size_t i = 0; same_ones && i < want.size(); ++i) same_ones = want[i].user == e->given[i].user && want[i].reply == e->given[i].reply;
    if (same_ones) return;
    e->given = std::move(want);
    e->wipe();
}

room_status room_ask(room_engine * e, const char * system, const char * prompt, const char * grammar,
                       float temperature, int32_t max_tokens, room_piece_cb cb, void * user) {
    if (!e || !prompt) return ROOM_ERROR;
    std::lock_guard<std::mutex> l(e->mu);
    e->cancel = false;
    std::vector<llama_token> in;
    if (llama_vocab_get_add_bos(e->vocab)) in.push_back(llama_vocab_bos(e->vocab));
    if (system && *system) e->put_turn(in, "system", system);
    e->put_user(in, prompt);
    e->open_reply(in);
    if ((int) in.size() + max_tokens + 8 > (int) llama_n_ctx(e->ctx)) return ROOM_TOO_LONG;
    if (e->pos + (int) in.size() + max_tokens + 8 > (int) llama_n_ctx(e->ctx)) e->wipe(); // no room for both
    size_t known = 0; while (known < e->side.size() && known + 1 < in.size() && e->side[known] == in[known]) ++known;
    if (known < 64 || !llama_memory_seq_rm(llama_get_memory(e->ctx), 1, (llama_pos) known, -1)) { known = 0; llama_memory_seq_rm(llama_get_memory(e->ctx), 1, -1, -1); }
    e->seq = 1; e->side_pos = (int32_t) known;
    const int r = e->feed(std::vector<llama_token>(in.begin() + (long) known, in.end()));
    e->side = in;
    return e->tell(r, grammar, temperature, max_tokens, cb, user);
}

room_status room_page(room_engine * e, const char * text, bool special, const char * stops, float temperature, int32_t max_tokens,
                        room_piece_cb cb, void * user, room_stats * out) {
    room_stats st{};
    if (!e || !text) return ROOM_ERROR;
    std::lock_guard<std::mutex> l(e->mu);
    e->cancel = false; e->enough = false;
    const auto t0 = clk::now(); const int n_ctx = (int) llama_n_ctx(e->ctx); st.context_size = n_ctx;
    auto done = [&](room_status s) { st.context_used = e->pos; if (out) *out = st; return s; };
    std::vector<llama_token> in;
    if (llama_vocab_get_add_bos(e->vocab)) in.push_back(llama_vocab_bos(e->vocab));
    e->tok(in, text, special);
    if ((int) in.size() + max_tokens + 8 > n_ctx) return done(ROOM_TOO_LONG);
    if (e->primed || (e->paged.empty() && e->pos)) e->wipe();
    if ((int) (in.size() + e->side.size()) + max_tokens + 8 > n_ctx) e->forget_side();
    size_t known = 0; while (known < e->paged.size() && known + 1 < in.size() && e->paged[known] == in[known]) ++known;
    if (known < (size_t) e->pos && !llama_memory_seq_rm(llama_get_memory(e->ctx), 0, (llama_pos) known, -1)) { e->wipe(); known = 0; }
    e->pos = (int32_t) known; e->paged.assign(in.begin(), in.begin() + (long) known);
    st.prompt_tokens = (int) (in.size() - known);
    int r = e->feed(std::vector<llama_token>(in.begin() + (long) known, in.end()));
    if (r == 1 && e->clean) { e->paged.assign(in.begin(), in.begin() + (long) e->pos); return done(ROOM_CANCELLED); } // what she has read stays read
    if (r != 0) { e->wipe(); return done(r == 1 ? ROOM_CANCELLED : ROOM_ERROR); }
    e->paged = in;
    if (max_tokens < 1) return done(ROOM_OK); // only read in advance
    std::vector<std::string> ends; { std::string s = stops ? stops : "", cur; for (char c : s + "\x1f") if (c == '\x1f') { if (!cur.empty()) ends.push_back(cur); cur.clear(); } else cur += c; }
    llama_sampler * chain = make_chain(e, temperature);
    std::string pending, all; size_t sent = 0; room_status status = ROOM_TRUNCATED; clk::time_point t1 = t0;
    auto send = [&](bool last) { // a piece that could still become a stop is held back
        size_t cut = all.size(); bool stop = false;
        for (auto & x : ends) if (const size_t at = all.find(x); at != std::string::npos && at < cut) { cut = at; stop = true; }
        size_t safe = cut;
        if (!stop && !last) for (auto & x : ends) for (size_t k = std::min(x.size() - 1, all.size()); k > 0; --k) if (all.compare(all.size() - k, k, x, 0, k) == 0) { safe = std::min(safe, all.size() - k); break; }
        if (safe > sent) { if (cb) cb(all.substr(sent, safe - sent).c_str(), user); sent = safe; }
        return stop;
    };
    while (st.reply_tokens < max_tokens) {
        if (e->cancel.load()) { status = ROOM_CANCELLED; break; }
        if (e->enough.load()) { status = ROOM_OK; break; }
        llama_token t = llama_sampler_sample(chain, e->ctx, -1);
        if (st.reply_tokens == 0) { st.first_token_ms = ms_since(t0); t1 = clk::now(); }
        if (llama_vocab_is_eog(e->vocab, t)) { status = ROOM_OK; break; }
        ++st.reply_tokens; char buf[256];
        const int n = llama_token_to_piece(e->vocab, t, buf, sizeof buf, 0, false);
        if (n > 0) { pending.append(buf, n); all += take_utf8(pending); if (send(false)) { status = ROOM_OK; break; } }
        if ((r = e->feed({t})) != 0) { status = r == 1 ? ROOM_CANCELLED : ROOM_ERROR; break; }
        e->paged.push_back(t);
    }
    if (status != ROOM_ERROR) send(true);
    if (st.reply_tokens > 1) st.tokens_per_second = st.reply_tokens * 1000.0 / std::max(1.0, ms_since(t1));
    llama_sampler_free(chain);
    if (r != 0 && !(r == 1 && e->clean)) e->wipe();
    return done(status);
}

room_status room_look(room_engine * e, const char * eyes_path, const uint8_t * rgb, int32_t width, int32_t height,
                        const char * page, const char * stops, int32_t max_tokens, room_piece_cb cb, void * user) {
#ifndef ROOM_EYES
    (void) e; (void) eyes_path; (void) rgb; (void) width; (void) height; (void) page; (void) stops; (void) max_tokens; (void) cb; (void) user;
    return ROOM_ERROR;
#else
    if (!e || !eyes_path || !rgb || !page || width < 1 || height < 1) return ROOM_ERROR;
    std::lock_guard<std::mutex> l(e->mu);
    if (!e->gemma) return ROOM_ERROR;
    e->cancel = false;
    mtmd_log_set([](enum ggml_log_level level, const char * t, void *) { if (level >= GGML_LOG_LEVEL_ERROR) fputs(t, stderr); }, nullptr);
    auto p = mtmd_context_params_default();
    p.use_gpu = e->opts.n_gpu_layers != 0; p.print_timings = false; p.n_threads = e->opts.n_threads; p.warmup = false; p.image_max_tokens = 280;
    mtmd::context_ptr eyes(mtmd_init_from_file(eyes_path, e->model, p));
    if (!eyes || !mtmd_support_vision(eyes.get())) return ROOM_ERROR;
    mtmd::bitmap_ptr picture(mtmd_bitmap_init((uint32_t) width, (uint32_t) height, rgb));
    std::string text = page; const size_t at = text.find('\x1e'); if (at == std::string::npos) return ROOM_ERROR;
    text.replace(at, 1, mtmd_default_marker());
    mtmd_input_text in{};
    in.text = text.c_str(); in.text_len = text.size(); in.add_special = true; in.parse_special = true; // the page is ours, none of his words are on it
    mtmd::input_chunks_ptr chunks(mtmd_input_chunks_init());
    const mtmd_bitmap * pictures[] = {picture.get()};
    if (mtmd_tokenize(eyes.get(), chunks.get(), &in, pictures, 1) != 0) return ROOM_ERROR;
    const int need = (int) mtmd_helper_get_n_pos(chunks.get());
    if (need + max_tokens + 8 > (int) llama_n_ctx(e->ctx)) return ROOM_TOO_LONG;
    if (e->pos + need + max_tokens + 8 > (int) llama_n_ctx(e->ctx)) e->wipe();
    e->side.clear(); e->seq = 1; e->side_pos = 0;
    llama_memory_seq_rm(llama_get_memory(e->ctx), 1, -1, -1);
    llama_pos after = 0;
    int32_t r = mtmd_helper_eval_chunks(eyes.get(), e->ctx, chunks.get(), 0, 1, e->opts.n_gpu_layers == 0 ? (int32_t) llama_n_batch(e->ctx) : 256, true, &after);
    e->side_pos = after;
    chunks.reset(); picture.reset(); eyes.reset(); // closed before the brain writes
    std::vector<std::string> ends; { std::string s = stops ? stops : "", cur; for (char c : s + "\x1f") if (c == '\x1f') { if (!cur.empty()) ends.push_back(cur); cur.clear(); } else cur += c; }
    std::string all, pending; room_status status = r ? ROOM_ERROR : ROOM_TRUNCATED;
    llama_sampler * sure = llama_sampler_init_greedy(); // what is in the picture is not a matter of mood
    for (int n = 0; !r && n < max_tokens; ++n) {
        if (e->cancel.load()) break;
        const llama_token t = llama_sampler_sample(sure, e->ctx, -1);
        if (llama_vocab_is_eog(e->vocab, t)) { status = ROOM_OK; break; }
        char buf[256]; const int k = llama_token_to_piece(e->vocab, t, buf, sizeof buf, 0, false); if (k > 0) { pending.append(buf, k); all += take_utf8(pending); }
        size_t cut = std::string::npos; for (auto & x : ends) cut = std::min(cut, all.find(x)); if (cut != std::string::npos) { all.resize(cut); status = ROOM_OK; break; }
        r = e->feed({t});
    }
    llama_sampler_free(sure);
    if (e->cancel.load()) status = ROOM_CANCELLED; else if (r) status = ROOM_ERROR;
    e->seq = 0; e->side_pos = 0;
    if (!llama_memory_seq_rm(llama_get_memory(e->ctx), 1, -1, -1)) e->wipe();
    if (status != ROOM_CANCELLED && status != ROOM_ERROR && cb && !all.empty()) cb(all.c_str(), user);
    return status;
#endif
}

int32_t room_describe(room_engine * e, char * buf, int32_t len) {
    return e ? llama_model_desc(e->model, buf, len) : 0;
}

room_status room_warm(room_engine * e) {
    if (!e) return ROOM_ERROR;
    std::lock_guard<std::mutex> l(e->mu);
    e->cancel = false;
    if (e->primed && e->behind.empty()) return ROOM_OK;
    std::vector<llama_token> all;
    if (e->primed) { for (auto & h : e->behind) e->put_exchange(all, h); }
    else { e->put_system(all); for (auto & h : e->history) e->put_exchange(all, h); }
    if (e->pos + (int) all.size() > (int) llama_n_ctx(e->ctx) * 3 / 4) return ROOM_TOO_LONG; // the reply trims it
    const int r = e->feed(all);
    if (r != 0) { e->wipe(); return r == 1 ? ROOM_CANCELLED : ROOM_ERROR; }
    e->primed = true; e->behind.clear();
    return ROOM_OK;
}

room_status room_reply(room_engine * e, const char * text, room_piece_cb cb, void * user, room_stats * out) {
    return room_reply_as(e, text, text, cb, user, out);
}

// Reads his message, and whatever before it was not read yet. `begins` is where this exchange starts.
static room_status read_message(room_engine * e, const char * text, int room, room_stats & st, int32_t & begins) {
    if (!e->paged.empty()) e->wipe();
    std::vector<llama_token> prompt;
    if (!e->primed) {
        e->put_system(prompt);
        for (auto & h : e->history) e->put_exchange(prompt, h);
    } else for (auto & h : e->behind) e->put_exchange(prompt, h);
    e->put_user(prompt, text);
    e->open_reply(prompt);

    const int n_ctx = (int) llama_n_ctx(e->ctx);
    if (e->pos + (int) prompt.size() + room + (int) e->side.size() + 8 > n_ctx) { const bool was = e->primed; e->forget_side(); if (was && !e->primed) return read_message(e, text, room, st, begins); }
    // Keep room for a reply. If there is none, start over with the most recent turns that fit.
    
    if (e->pos + (int) prompt.size() + room > n_ctx) {
        std::vector<llama_token> head, tail;
        e->put_system(head);
        e->put_user(tail, text);
        e->open_reply(tail);
        if ((int) (head.size() + tail.size()) + room > n_ctx) return ROOM_TOO_LONG;
        int budget = n_ctx / 2 - (int) (head.size() + tail.size());
        std::vector<std::vector<llama_token>> kept;
        size_t keep = 0;
        for (auto it = e->history.rbegin(); it != e->history.rend(); ++it) {
            std::vector<llama_token> one;
            e->put_exchange(one, *it);
            if ((int) one.size() > budget) break;
            budget -= (int) one.size();
            kept.push_back(std::move(one));
            ++keep;
        }
        st.history_trimmed = keep < e->history.size();
        while (e->history.size() > keep) e->history.pop_front();
        prompt = head;
        for (auto it = kept.rbegin(); it != kept.rend(); ++it) prompt.insert(prompt.end(), it->begin(), it->end());
        prompt.insert(prompt.end(), tail.begin(), tail.end());
        e->wipe();
    }
    st.prompt_tokens = (int) prompt.size();
    std::vector<llama_token> last;
    e->put_user(last, text);
    e->open_reply(last);
    begins = e->pos + (int32_t) prompt.size() - (int32_t) last.size();

    int r = e->feed(prompt);
    if (r != 0) { e->wipe(); return r == 1 ? ROOM_CANCELLED : ROOM_ERROR; } // rebuilt from history next time
    e->primed = true; e->behind.clear();
    return ROOM_OK;
}

room_status room_reply_as(room_engine * e, const char * text, const char * plain, room_piece_cb cb, void * user, room_stats * out) {
    room_stats st{};
    if (!e || !text) return ROOM_ERROR;
    std::lock_guard<std::mutex> l(e->mu);
    e->cancel = false; e->enough = false;
    const auto t0 = clk::now();
    const int n_ctx = (int) llama_n_ctx(e->ctx);
    st.context_size = n_ctx;
    auto done = [&](room_status s) { st.context_used = e->pos; if (out) *out = st; return s; };

    int32_t begins = 0;
    if (const room_status s = read_message(e, text, std::min(e->opts.max_reply, n_ctx / 4), st, begins); s != ROOM_OK) return done(s);
    int r = 0;

    std::string reply, pending;
    room_status status = ROOM_TRUNCATED;
    clk::time_point t1 = t0;
    bool clean = true;
    while (st.reply_tokens < e->opts.max_reply && e->pos + 8 < n_ctx) {
        if (e->cancel.load()) { status = ROOM_CANCELLED; break; }
        if (e->enough.load()) { status = ROOM_OK; break; }
        llama_token t = llama_sampler_sample(e->smpl, e->ctx, -1);
        if (st.reply_tokens == 0) { st.first_token_ms = ms_since(t0); t1 = clk::now(); }
        if (llama_vocab_is_eog(e->vocab, t)) { status = ROOM_OK; break; }
        ++st.reply_tokens;
        char buf[256];
        int n = llama_token_to_piece(e->vocab, t, buf, sizeof buf, 0, false);
        if (n > 0) {
            pending.append(buf, n);
            std::string part = take_utf8(pending);
            if (!part.empty()) {
                reply += part;
                if (cb) cb(part.c_str(), user);
            }
        }
        r = e->feed({t});
        if (r != 0) { clean = false; status = r == 1 ? ROOM_CANCELLED : ROOM_ERROR; break; }
    }
    if (st.reply_tokens > 1) st.tokens_per_second = st.reply_tokens * 1000.0 / std::max(1.0, ms_since(t1));

    if (status == ROOM_ERROR && reply.empty()) { e->wipe(); return done(status); }
    e->history.push_back({plain ? plain : text, reply});
    if (clean) {
        std::vector<llama_token> end;
        e->tok(end, e->turn_end(), true);
        e->cancel = false;
        if (e->feed(end) != 0) e->wipe(); else e->mark = begins;
    } else {
        e->wipe();
    }
    return done(status);
}

// Several answers to the same message, written side by side: the conversation is read once and every step moves all of them on.
// None of them becomes part of the conversation; the one she sends comes back with the next history.
room_status room_drafts(room_engine * e, const char * text, const float * heats, int32_t n, room_draft_cb cb, void * user, room_stats * out) {
    room_stats st{};
    if (!e || !text || !heats || n < 1 || n > ROOM_MOST_DRAFTS) return ROOM_ERROR;
    std::lock_guard<std::mutex> l(e->mu);
    e->cancel = false; e->enough = false;
    const auto t0 = clk::now(); const int n_ctx = (int) llama_n_ctx(e->ctx); st.context_size = n_ctx;
    auto done = [&](room_status s) { st.context_used = e->pos; if (out) *out = st; return s; };
    int32_t begins = 0; const int each = std::min(e->opts.max_reply, n_ctx / 4 / n);
    if (const room_status s = read_message(e, text, each * n, st, begins); s != ROOM_OK) return done(s);
    llama_memory_t mem = llama_get_memory(e->ctx);
    struct one { llama_sampler * chain; std::string pending; llama_token next = -1; bool over = false; int at = -1; };
    std::vector<one> d((size_t) n);
    for (int i = 0; i < n; ++i) {
        d[i].chain = make_chain(e, heats[i]);
        llama_memory_seq_rm(mem, 2 + i, -1, -1); llama_memory_seq_cp(mem, 0, 2 + i, -1, -1);
    }
    room_status status = ROOM_OK; clk::time_point t1 = t0; int alive = n;
    for (int step = 0; alive > 0; ++step) {
        if (e->cancel.load()) { status = ROOM_CANCELLED; break; }
        if (e->enough.load()) break;
        for (int i = 0; i < n; ++i) if (!d[i].over) {
            const llama_token t = llama_sampler_sample(d[i].chain, e->ctx, step == 0 ? -1 : d[i].at);
            if (step == 0 && i == 0) { st.first_token_ms = ms_since(t0); t1 = clk::now(); }
            if (llama_vocab_is_eog(e->vocab, t) || step >= each) { d[i].over = true; --alive; if (cb) cb(i, nullptr, user); continue; }
            ++st.reply_tokens; d[i].next = t; char buf[256];
            const int k = llama_token_to_piece(e->vocab, t, buf, sizeof buf, 0, false);
            if (k > 0) { d[i].pending.append(buf, k); const std::string part = take_utf8(d[i].pending); if (!part.empty() && cb) cb(i, part.c_str(), user); }
        }
        if (!alive) break;
        llama_batch_ext_clear(e->batch); int at = 0; bool bad = false; const llama_pos p = e->pos + step;
        for (int i = 0; i < n; ++i) if (!d[i].over) { const int32_t idx = llama_batch_ext_add_token(e->batch, 2 + i, d[i].next); if (idx < 0) { bad = true; break; } llama_batch_ext_set_pos(e->batch, idx, &p); llama_batch_ext_set_output_logits(e->batch, idx, true); d[i].at = at++; }
        const int r = bad ? -1 : llama_process(e->ctx, LLAMA_PROCESS_TYPE_DECODE, e->batch);
        if (r != 0) { status = r == 2 ? ROOM_CANCELLED : ROOM_ERROR; break; }
    }
    if (st.reply_tokens > 1) st.tokens_per_second = st.reply_tokens * 1000.0 / std::max(1.0, ms_since(t1));
    bool kept = true;
    for (int i = 0; i < n; ++i) { llama_sampler_free(d[i].chain); kept &= llama_memory_seq_rm(mem, 2 + i, -1, -1); }
    if (!kept || status == ROOM_ERROR || !llama_memory_seq_rm(mem, 0, begins, -1)) e->wipe(); else { e->pos = begins; e->mark = -1; }
    return done(status);
}
