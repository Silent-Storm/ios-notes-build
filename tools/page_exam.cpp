// The real road of the app: his message, the page, the brain, her words. usage: page_exam brain.gguf name own|old [character.json]
#include "room_core.h"
#include "room_mind.h"
#include "third_party/json.hpp"
#include <cstdio>
#include <ctime>
#include <fstream>
#include <map>
using json = nlohmann::json; using std::string;
static long long T = 1798362000; static json call(room_mind * m, json q) { q["now"] = T; q["utc_offset"] = 7200; char * r = room_mind_call(m, q.dump().c_str()); json j = json::parse(r); room_mind_free(r); if (j["ok"] != true) printf("ERR %s\n", j.dump().c_str()); return j; }
int main(int, char ** v) {
    const bool own = string(v[3]) == "own"; char err[128] = ""; auto o = room_default_options(); o.n_gpu_layers = 0; o.seed = 5;
    auto * e = room_open(v[1], "", o, err, sizeof err); if (!e) { printf("open: %s\n", err); return 1; } char d[128]; room_describe(e, d, 128); printf("%s\n", d);
    std::remove("x.db"); auto * m = room_mind_open("x.db"); json c = {{"format", "character-update"}, {"version", 1}, {"title", "x"}}; if (v[4]) c = json::parse(std::ifstream(v[4])); call(m, {{"do", "base"}, {"id", "x"}, {"name", v[2]}, {"character", c}});
    call(m, {{"do", "add_memory"}, {"kind", "شخصي"}, {"subject", "الاسم"}, {"text", "اسمه سامي"}});
    auto write = [&](const json & p) { string s, stops; for (auto & x : p["stops"]) stops += x.get<string>() + "\x1f"; room_stats st{}; room_page(e, p["text"].get<string>().c_str(), p["special"], stops.c_str(), 0.7f, p["limit"], [](const char * t, void * u) { *(string *) u += t; }, &s, &st); printf("   [read %d, wrote %d, first %.1fs]\n", st.prompt_tokens, st.reply_tokens, st.first_token_ms / 1000); return s; };
    std::map<string, int> seen; int empty = 0, all = 0;
    for (auto t : {"السلام عليكم", "كيفك اليوم", "انا تعبان من الشغل", "حملت بضاعة من الصبح", "شو بتعملي هسا", "وينك", "شو اكلتي", "بتعرفي شو اسمي", "زهقان", "احكيلي اشي", "اشتقتلك", "ليش ساكته", "الجو برد", "بدي انام", "صباح الخير", "شو رأيك نطلع", "سيارتي خربت", "كم الساعة", "ابعتيلي اغنية", "بحبك"}) {
        T += 50; call(m, {{"do", "heard"}, {"text", t}}); auto p = call(m, {{"do", "page"}, {"raw", own}}); json r; for (int k = 0; k < 3; ++k) { r = call(m, {{"do", "page_done"}, {"raw", own}, {"text", write(p)}}); if (r["again"] == false) break; }
        printf("هو: %s\n", t); ++all; if (r["parts"].empty()) ++empty; json say = json::array(); for (auto & x : r["parts"]) { printf("  هي: %s\n", x.get<string>().c_str()); ++seen[x]; say.push_back({{"text", x}, {"at", T + 4}}); } for (auto & x : r["marks"]) printf("  * %s\n", x.dump().c_str());
        T += 10; if (!say.empty()) call(m, {{"do", "said"}, {"parts", say}});
    }
    T += 8 * 3600; auto p = call(m, {{"do", "page"}, {"raw", own}, {"kind", "first"}, {"at", T}}); printf("هي أول: %s\n", call(m, {{"do", "page_done"}, {"raw", own}, {"text", write(p)}})["parts"].dump().c_str());
    int twice = 0; for (auto & x : seen) twice += x.second > 1; printf("RESULT empty %d of %d, repeated lines %d\n", empty, all, twice);
    room_close(e); room_mind_close(m); return empty > 2;
}
