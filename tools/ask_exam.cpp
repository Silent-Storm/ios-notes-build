// Two hundred questions of every kind against the real model, each in a fresh talk, and some of them again on many days.
#include "room_core.h"
#include "room_mind.h"
#include "third_party/json.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>
using json = nlohmann::json; using std::string;
static double ms_since(std::chrono::steady_clock::time_point s) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s).count(); }
static string flat(string s) { for (auto & c : s) if (c == '\n') c = '|'; return s; }
int main(int argc, char ** argv) {
    if (argc < 5) return 2;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    json who = json::parse(std::ifstream(argv[2])); char err[128] = ""; const int part = atoi(argv[4]), parts_ = 3;
    auto o = room_default_options(); o.n_gpu_layers = 0; o.seed = 11; auto * e = room_open(argv[1], "", o, err, sizeof err); if (!e) { puts(err); return 1; }
    long long T = 1798401600; room_mind * m = nullptr;
    auto call = [&](json q) { q["now"] = T; q["utc_offset"] = 7200; char * r = room_mind_call(m, q.dump().c_str()); json j = json::parse(r); room_mind_free(r); if (j["ok"] != true) printf("FAIL %s\n", j.dump().c_str()); return j; };
    auto open = [&] { if (m) room_mind_close(m); for (auto x : {"/tmp/x.db", "/tmp/x.db-wal", "/tmp/x.db-shm"}) remove(x); m = room_mind_open("/tmp/x.db"); call({{"do", "base"}, {"id", "exam"}, {"name", "سما"}, {"character", who}}); };
    auto ask = [&](const json & t, float heat, int most) { string out; room_ask(e, t["system"].get<string>().c_str(), t["prompt"].get<string>().c_str(), t.contains("grammar") && t["grammar"].is_string() ? t["grammar"].get<string>().c_str() : nullptr, heat, most, [](const char * p, void * u) { *(string *) u += p; }, &out); return out; };
    int n = 0, empty = 0, second = 0; double ms = 0;
    auto turn = [&](const string & his, bool show) {
        call({{"do", "heard"}, {"text", his}}); auto s0 = std::chrono::steady_clock::now();
        auto th = call({{"do", "think"}}); if (th["none"] == false) { string raw = ask(th, 0.3f, 90); call({{"do", "think_done"}, {"text", th["text"]}, {"output", raw}}); if (show) printf("  (  %s\n", flat(raw).c_str()); }
        auto p = call({{"do", "prepare"}});
        if (const string q = p.value("look_up", ""); !q.empty()) { // what the app does with the encyclopedia
            string out; const string cmd = "curl -s -m 12 -G 'https://ar.wikipedia.org/w/api.php' --data-urlencode 'gsrsearch=" + q + "' -d 'action=query&format=json&generator=search&gsrlimit=1&prop=extracts&exintro=1&explaintext=1&exchars=500'"; if (FILE * f = popen(cmd.c_str(), "r")) { char b[4096]; size_t k; while ((k = fread(b, 1, sizeof b, f)) > 0) out.append(b, k); pclose(f); }
            json f; try { json j = json::parse(out); for (auto & x : j["query"]["pages"]) f = {{"title", x["title"]}, {"text", x.value("extract", "")}}; } catch (...) {} if (!f.is_object()) f = {{"title", ""}, {"text", ""}};
            call({{"do", "found"}, {"title", f["title"]}, {"text", f["text"]}}); p = call({{"do", "prepare"}}); if (show) printf("  [  %s -> %s%s\n", q.c_str(), f["title"].get<string>().c_str(), p["text"].get<string>().find("قريتي هسا") != string::npos ? " (used)" : " (not used)");
        }
        std::vector<string> u, r, su, sr; for (auto & x : p["turns"]) { u.push_back(x["user"]); r.push_back(x["reply"]); } for (auto & x : p["samples"]) { su.push_back(x[0]); sr.push_back(x[1]); }
        auto c = [](std::vector<string> & v) { std::vector<const char *> o; for (auto & x : v) o.push_back(x.c_str()); return o; }; auto up = c(u), rp = c(r), sup = c(su), srp = c(sr);
        json shape, drafts = json::array(); const float heat[] = {0.5f, 0.75f, 0.95f, 0.95f, 0.95f, 1.0f, 1.0f}; const int several = p.value("several", 3);
        for (int round = 0, from = 0; round < 3; ++round) { const int k = round ? 2 : several; string raw[4]; room_stats st{};
            room_set_system(e, p["system"].get<string>().c_str()); room_set_samples(e, sup.data(), srp.data(), (int) sup.size()); room_set_history(e, up.data(), rp.data(), (int) up.size());
            room_drafts(e, p["text"].get<string>().c_str(), heat + from, k, [](int32_t w, const char * q, void * x) { if (q) ((string *) x)[w] += q; }, raw, &st); from += k;
            for (int w = 0; w < k; ++w) drafts.push_back(raw[w]); shape = call({{"do", "choose"}, {"texts", drafts}, {"last", round > 0}}); if (round) ++second; if (!shape["parts"].empty() && shape["more"] != true) break; }
        ms += ms_since(s0); ++n; if (shape["parts"].empty()) ++empty;
        if (show) for (size_t i = 0; i < drafts.size(); ++i) printf("     %5.1f  %s\n", i < shape["scores"].size() ? shape["scores"][i].get<double>() : 0.0, flat(drafts[i]).c_str());
        json ps = json::array(); string all; for (auto & x : shape["parts"]) { all += (all.empty() ? "" : " / ") + x.get<string>(); ps.push_back({{"text", x}, {"at", T + 2}}); } T += 3; if (!ps.empty()) call({{"do", "said"}, {"parts", ps}}); T += 40; return all; };
    std::ifstream f(argv[3]); string l; int i = 0; string head;
    while (std::getline(f, l)) { if (l.empty()) continue; if (l[0] == '#') { head = l; continue; } if (i++ % parts_ != part) continue; open(); T += 5 * 3600; printf("\nHE   %s\n", l.c_str()); printf("SHE  %s\n", turn(l, true).c_str()); }
    // the same words, day after day, in one long talk
    open(); const char * daily[] = {"صباح الخير", "كيفك", "تعبان", "تصبحي على خير"}; std::map<string, std::map<string, int>> got; printf("\n##### twelve days\n");
    for (int d = 0; d < 12; ++d) for (int k = 0; k < 4; ++k) { T = 1798520400 + d * 86400LL + k * 4 * 3600; const string a = turn(daily[k], false); ++got[daily[k]][a]; printf("%2d %s -> %s\n", d, daily[k], a.c_str()); }
    for (auto & [k, v] : got) printf("DAYS %s: %zu different of 12\n", k.c_str(), v.size());
    // what is written ahead of time
    T = 1798455600; open(); call({{"do", "heard"}, {"text", "بكرا عندي دكتور الساعة 10"}}); call({{"do", "said"}, {"parts", {{{"text", "ماشي"}, {"at", T}}}}}); call({{"do", "missed"}}); call({{"do", "status_tick"}}); T += 86400; call({{"do", "status_tick"}}); T -= 86400;
    for (int z = 0; z < 12; ++z) { auto t = call({{"do", "own"}}); if (t["none"] == true) break; json d = json::array(); for (int w = 0; w < 3; ++w) d.push_back(ask(t, 0.85f, 60)); auto r = call({{"do", "own_done"}, {"table", t["table"]}, {"id", t["id"]}, {"texts", d}}); printf("\nOWN  %s\n", flat(t["prompt"]).substr(0, 260).c_str()); for (auto & x : d) printf("       %s\n", flat(x).c_str()); printf("  => %s\n", r["text"].get<string>().c_str()); }
    open(); { auto h = call({{"do", "hello"}}); json d = json::array(); for (int w = 0; w < 3; ++w) d.push_back(ask(h, 0.8f, 60)); printf("\nHELLO %s\n", d.dump().c_str()); printf("  => %s\n", call({{"do", "hello"}, {"texts", d}})["parts"].dump().c_str()); }
    for (auto w : {"again", "back", "quiet", "quiet2"}) printf("CALL %s: %s\n", w, ask(call({{"do", "phone_line"}, {"what", w}}), 0.8f, 40).c_str());
    for (int w = 0; w < 4; ++w) printf("CALL open: %s\n", ask(call({{"do", "call_open"}}), 0.8f, 40).c_str());
    printf("\nASK RESULT %d answers, %d without one, %d extra rounds, %.1f s each\n", n, empty, second, ms / n / 1000);
}
