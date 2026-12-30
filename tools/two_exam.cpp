// One brain after another, as on the phone: opened, tried, talked with, shown a picture, closed; then the next one. usage: two_exam eyes.gguf name pic:w:h:file.rgb,... brain.gguf ...
#include "room_core.h"
#include "room_mind.h"
#include "third_party/json.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
using json = nlohmann::json; using std::string;
static long long T = 1798362000; static int bad = 0;
static json call(room_mind * m, json q) { q["now"] = T; q["utc_offset"] = 7200; char * r = room_mind_call(m, q.dump().c_str()); json j = json::parse(r); room_mind_free(r); if (j["ok"] != true) { printf("ERR %s\n", j.dump().c_str()); ++bad; } return j; }
int main(int n, char ** v) {
    std::remove("x.db"); auto * m = room_mind_open("x.db"); const string name = v[2]; call(m, {{"do", "base"}, {"id", "x"}, {"name", name}, {"character", {{"format", "character-update"}, {"version", 1}, {"title", "x"}}}});
    std::vector<string> pics; { string s = string(v[3]) + ",", c; for (char x : s) if (x == ',') { if (!c.empty()) pics.push_back(c); c.clear(); } else c += x; } size_t at = 0;
    for (int b = 4; b < n; ++b) {
        const bool own = string(v[b]).find("old") == string::npos; char err[128] = ""; auto o = room_default_options(); o.n_gpu_layers = 0; o.seed = 5; auto t0 = std::chrono::steady_clock::now();
        auto * e = room_open(v[b], "", o, err, sizeof err); printf("\n#### %s %s %.1fs\n", v[b], e ? "open" : err, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count()); if (!e) { ++bad; continue; }
        auto reply = [&] { auto p = call(m, {{"do", "page"}, {"raw", own}}); json r; string stops; for (auto & x : p["stops"]) stops += x.get<string>() + "\x1f";
            for (int k = 0; k < 4; ++k) { string s; room_stats st{}; room_page(e, p["text"].get<string>().c_str(), p["special"], stops.c_str(), 0.7f + 0.1f * k, p["limit"], [](const char * t, void * u) { *(string *) u += t; }, &s, &st); r = call(m, {{"do", "page_done"}, {"raw", own}, {"text", s}}); if (r["again"] == false) break; }
            json say = json::array(); for (auto & x : r["parts"]) { printf("  هي: %s\n", x.get<string>().c_str()); say.push_back({{"text", x}, {"at", T + 4}}); } for (auto & x : r["marks"]) printf("  * %s\n", x.dump().c_str()); if (say.empty()) { puts("  (nothing)"); } else { T += 10; call(m, {{"do", "said"}, {"parts", say}}); } return !say.empty(); };
        for (auto t : {"السلام عليكم", "كيفك اليوم"}) { T += 60; call(m, {{"do", "heard"}, {"text", t}}); printf("هو: %s\n", t); if (!reply()) ++bad; }
        for (int k = 0; k < 4 && at < pics.size(); ++k, ++at) {
            const string a = pics[at]; const size_t x = a.find(':'), y = a.find(':', x + 1), z = a.find(':', y + 1); const int w = atoi(a.c_str() + x + 1), h = atoi(a.c_str() + y + 1); std::ifstream f(a.substr(z + 1), std::ios::binary); std::vector<uint8_t> px((std::istreambuf_iterator<char>(f)), {});
            T += 60; const auto id = call(m, {{"do", "heard"}, {"text", k == 1 ? "شو رأيك" : ""}, {"media", "photo"}, {"file", a.substr(0, x)}})["id"]; string about; t0 = std::chrono::steady_clock::now();
            for (int turn = 0; turn < 2 && about.empty(); ++turn) { auto p = call(m, {{"do", "look"}, {"turn", turn}}); string s, stops; for (auto & q : p["stops"]) stops += q.get<string>() + "\x1f"; const auto st = room_look(e, v[1], px.data(), w, h, p["text"].get<string>().c_str(), stops.c_str(), p["limit"], [](const char * t, void * u) { *(string *) u += t; }, &s); if (st != ROOM_OK && st != ROOM_TRUNCATED) { printf("look %d\n", (int) st); ++bad; } about = call(m, {{"do", "look_done"}, {"turn", turn}, {"id", id}, {"output", s}})["about"]; }
            if (about.empty()) ++bad; printf("هو: [%s] (%.0fs) %s\n", a.substr(0, x).c_str(), std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), about.c_str()); reply();
        }
        room_close(e); if (!own) call(m, {{"do", "fresh_page"}});
    }
    printf("RESULT %d bad\n", bad); return bad;
}
