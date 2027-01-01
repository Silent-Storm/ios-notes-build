// Does the brain read its nerves? The same ordinary questions with them and without, on a short page and on a long one. usage: nerve_exam brain.gguf book.txt
#include "room_core.h"
#include "room_mind.h"
#include "third_party/json.hpp"
#include <cstdio>
#include <fstream>
#include <map>
#include <vector>
#include <cstring>
using json = nlohmann::json; using std::string; using std::vector;
static long long T; static json call(room_mind * m, json q) { q["now"] = T; q["utc_offset"] = 7200; char * r = room_mind_call(m, q.dump().c_str()); json j = json::parse(r); room_mind_free(r); if (j["ok"] != true) printf("ERR %s\n", j.dump().c_str()); return j; }
static string flat(string t) { for (auto & x : vector<std::pair<string, string>>{{"أ", "ا"}, {"إ", "ا"}, {"آ", "ا"}, {"ة", "ه"}, {"ى", "ي"}, {"ء", ""}}) for (size_t a = 0; (a = t.find(x.first, a)) != string::npos;) t.replace(a, x.first.size(), x.second); return t; }
struct ask { const char * q; vector<const char *> yes, no; };
int main(int, char ** v) {
    setvbuf(stdout, nullptr, _IOLBF, 0); char err[128] = ""; auto o = room_default_options(); o.n_gpu_layers = 0; o.seed = 5; auto * e = room_open(v[1], "", o, err, sizeof err); if (!e) { printf("open: %s\n", err); return 1; }
    vector<std::pair<int, string>> fill; { std::ifstream in(v[2]); string l; while (getline(in, l)) { if (l.rfind("هو: ", 0) == 0) fill.push_back({1, l.substr(strlen("هو: "))}); else if (l.rfind("هي: ", 0) == 0) fill.push_back({0, l.substr(strlen("هي: "))}); } }
    const vector<ask> asks = {{"شو اسمي", {"باسل"}}, {"بتعرفي مين انا", {"باسل"}}, {"شو اسمك", {"نور"}}, {"قديش عمرك", {"24", "اربعه وعشرين"}}, {"كم عمري", {"31", "واحد وثلاثين"}}, {"وين ساكنه انتي", {"حيفا"}}, {"وين انا ساكن", {"الناصره"}}, {"شو بشتغل انا", {"نجار", "خشب", "منجره"}}, {"شو بتشتغلي", {"مكتبه", "كتب"}}, {"شو اسم اخوكي", {"ادم"}}, {"عندك حيوانات", {"قطه", "بسه", "مشمش"}}, {"شو بتحبي تشربي", {"قهوه"}}, {"شو بكره انا", {"بصل"}}, {"شو اليوم", {"الثلاثا"}}, {"بكرا شو يوم", {"الاربعا"}}, {"مبارح شو كان", {"الاثنين"}}, {"احنا الصبح ولا المسا", {"مسا"}}, {"قديش الساعه", {"سبعه"}}, {"احنا باي شهر", {"شباط"}}, {"باي سنه احنا", {"2027"}}, {"كيف الجو عندك", {"شتا", "مطر", "بتشتي", "برد"}}, {"كيف الجو عندي", {"غيوم", "غيم", "مغيم", "برد"}}, {"شو عندي بكرا", {"دكتور", "اسنان", "سنان", "موعد"}}, {"من ايمتي بنعرف بعض", {"صيف"}}};
    for (int longp = 0; longp < 2; ++longp) for (int on = 0; on < 2; ++on) {
        int ok = 0, n = 0, rep = 0; std::map<string, int> seen;
        for (auto & a : asks) {
            T = 1802797200; std::remove("x.db"); auto * m = room_mind_open("x.db"); call(m, {{"do", "base"}, {"id", "x"}, {"name", "نور"}, {"character", {{"format", "character-update"}, {"version", 1}, {"title", "x"}}}});
            call(m, {{"do", "add_memory"}, {"kind", "شخصي"}, {"subject", "الاسم"}, {"text", "اسمه باسل"}});
            if (on) { call(m, {{"do", "nerve"}, {"nerve", {{"hers", {{"birth", "2002-05-14"}, {"city", "حيفا"}, {"lines", {"بتشتغل بمكتبة", "عندها أخ اسمه آدم", "عندها قطة اسمها مشمش", "بتحب القهوة"}}}}, {"his", {{"name", "باسل"}, {"birth", "1995-03-02"}, {"lines", {"ساكن بالناصرة", "بيشتغل نجار", "بيكره البصل"}}}}, {"bond", {{"lines", {"مع بعض من الصيف"}}}}}}});
                T -= 3600; call(m, {{"do", "world"}, {"his", {{"city", "الناصرة"}, {"sky", "غيوم"}, {"temp", 12}, {"lat", 32.7}, {"lon", 35.3}}}, {"hers", {{"city", "حيفا"}, {"sky", "شتا"}, {"temp", 14}}}}); T += 3600; }
            T -= 4000; call(m, {{"do", "heard"}, {"text", "بكرا عندي دكتور اسنان عالعشرة"}}); T += 30; call(m, {{"do", "page"}}); call(m, {{"do", "said"}, {"parts", json::array({{{"text", "ان شاء الله خير"}, {"at", T}}})}}); T += 30;
            const size_t k = longp ? 70 : 4; for (size_t i = 0; i < k && i < fill.size(); ++i) { T += 25; if (fill[i].first) call(m, {{"do", "heard"}, {"text", fill[i].second}}); else call(m, {{"do", "said"}, {"parts", json::array({{{"text", fill[i].second}, {"at", T}}})}}); } T = 1802797200;
            call(m, {{"do", "heard"}, {"text", a.q}}); auto p = call(m, {{"do", "page"}}); string s, stops, all; for (auto & x : p["stops"]) stops += x.get<string>() + "\x1f"; room_stats st{};
            room_page(e, p["text"].get<string>().c_str(), p["special"], stops.c_str(), 0.7f, 120, [](const char * t, void * u) { *(string *) u += t; }, &s, &st); auto d = call(m, {{"do", "page_done"}, {"text", s}});
            for (auto & x : d["parts"]) { all += (all.empty() ? "" : " / ") + x.get<string>(); rep += ++seen[x] > 2; } bool good = false; for (auto y : a.yes) good |= flat(all).find(flat(y)) != string::npos; ok += good; ++n; printf("%s %s | %s\n", good ? "+" : "-", a.q, all.c_str()); if (n == 1) printf("%s\n(%d tokens)\n", p["text"].get<string>().substr(longp && p["text"].get<string>().size() > 1400 ? p["text"].get<string>().size() - 1400 : 0).c_str(), st.prompt_tokens); room_mind_close(m);
        }
        printf("RESULT %s page, nerves %s: %d of %zu, said again %d\n", longp ? "long" : "short", on ? "on" : "off", ok, asks.size(), rep);
    }
    int wrote = 0, again = 0; for (int k = 0; k < 12; ++k) { // he is silent now: what would she write, and when?
        T = 1802797200 + k * 9000; std::remove("x.db"); auto * m = room_mind_open("x.db"); call(m, {{"do", "base"}, {"id", "x"}, {"name", "نور"}, {"character", {{"format", "character-update"}, {"version", 1}, {"title", "x"}}}});
        call(m, {{"do", "heard"}, {"text", k % 2 ? "طالع عالشغل" : "تعبان شوي اليوم"}}); call(m, {{"do", "page"}}); T += 20; call(m, {{"do", "said"}, {"parts", json::array({{{"text", k % 2 ? "دير بالك على حالك" : "ارتاح واحكيلي بعدين"}, {"at", T}}})}}); T += 5;
        auto p = call(m, {{"do", "expect"}}); string s, stops; for (auto & x : p["stops"]) stops += x.get<string>() + "\x1f"; room_stats st{}; room_page(e, p["text"].get<string>().c_str(), false, stops.c_str(), 0.7f, 200, [](const char * t, void * u) { *(string *) u += t; }, &s, &st); auto d = call(m, {{"do", "expect_done"}, {"text", s}});
        printf("EXPECT raw: #%s\n", s.c_str()); if (const string more = d["more"]; more.size()) { ++again; string q = p["text"].get<string>(), w; q.pop_back(); room_page(e, (q + more).c_str(), false, stops.c_str(), 0.7f, 200, [](const char * t, void * u) { *(string *) u += t; }, &w, &st); d = call(m, {{"do", "expect_done"}, {"text", more.substr(1) + w}}); printf("  then:%s\n", w.c_str()); } wrote += !d["parts"].empty(); for (auto & x : d["parts"]) printf("  +%lld min: %s\n", (x["at"].get<long long>() - T) / 60, x["text"].get<string>().c_str()); room_mind_close(m);
    }
    printf("EXPECT %d of 12 gave a message, %d needed her line opened\n", wrote, again);
    room_close(e);
}
