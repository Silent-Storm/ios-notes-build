// Whole little conversations against the real model: what the rules let through, and how long each step takes.
#include "room_core.h"
#include "room_mind.h"
#include "third_party/json.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>
using json = nlohmann::json; using std::string;
static double ms_since(std::chrono::steady_clock::time_point s) { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s).count(); }
int main(int argc, char ** argv) {
    if (argc < 3) return 2;
    json who = json::parse(std::ifstream(argv[2])); char err[128] = "";
    auto o = room_default_options(); o.n_gpu_layers = 0; o.seed = argc > 3 ? atoi(argv[3]) : 5; auto * e = room_open(argv[1], "", o, err, sizeof err); if (!e) { puts(err); return 1; }
    std::vector<std::vector<string>> talks = {
        {"السلام عليكم ورحمة الله وبركاته", "منيح", "رجعت من الشغل", "كتير تعبان", "المدير بضل يحكي علي قدام الكل", "ما بعرف شو أعمل معه"},
        {"هاي", "شو بتعملي", "طيب ومتى بدك تنامي؟", "كم الساعة عندك"},
        {"عندي خبر حلو", "قبلوني بالشغل الجديد!!", "رح أبلش الأسبوع الجاي", "بس خايف ما أقدر عليه"},
        {"زهقان", "من كل إشي", "ما في إشي بيفرح", "بحكي معك أحسن"},
        {"بفكر أترك الشغل وأفتح مطعم", "معي شوية مصاري", "شو رأيك إنتي؟", "ليش لأ؟"},
        {"ليش ما رديتي علي مبارح", "زعلت منك", "إنتي دايمًا هيك", "خلص ماشي"},
        {"الجو خربان اليوم", "لا قصدي بالبيت، كلهم متوترين", "أمي وأبوي متخانقين", "طيب شو أحكيلهم"},
        {"وقعت وأنا بلعب طابة", "ركبتي", "لا ما رحت عالدكتور", "طيب طيب بروح"},
        {"احزري شو أكلت", "لا غلط", "مسخن", "أمي عاملته"},
        {"أشوف شطارتك ابعتيلي أحلى صورة من النت"}, {"بدي أسمع إشي هادي"}, {"صوريلي حالك وإنتي بتغمزي"}, {"صوريلي حالك بتعملي قهوة وشعرك مرفوع"}, {"ورجيني كيف بتعملي بوز زعلانة"}, {"بدي أشوفك بفستان أزرق عالبلكونة"},
        {"طيب", "اه", "امم"}, {"بكره الشتا", "بالبرد", "إنتي بتحبيه؟"}, {"صاحبي ماهر خطب اليوم", "وأنا لسا ولا إشي", "عادي مش فارقة"},
        {"بكرا عندي دكتور", "عالعشرة", "ركبتي منفخة"}, {"عندي مشمرت بالليل", "المزجان خربان هناك"}, {"تعبااااان", "طالع مع الشباب"}, {"زبطت الهيك مع هداك", "الإشي تبع المحل"}, {"المدير مدحني اليوم", "أول مرة من سنة"}, {"كيفك يا حلوة", "شو صار معك اليوم"}};
    if (argc > 4) talks = { // never looked at while the answers were written
        {"اليوم طلعت عالسطح أنظف الخزان", "لقيت فيه عصفور ميت", "نظفته مرتين"}, {"واحد سألني عن الطريق وضيعته", "بعثته عكس الاتجاه", "حاسس بالذنب"}, {"ابن أختي سألني من وين بيجوا الولاد", "قلتله اسأل أمك", "راح سألها قدام الكل"},
        {"لقيت دفتر من الصف الثاني", "خطي كان أحلى من هسا", "وفيه رسمة لبيت"}, {"المي بتنقط من السقف", "الجار اللي فوق مش راضي يصلح", "حطيت سطل"}, {"بفكر أسمي السيارة", "اسم بنت ولا شب؟"}, {"نزلت أشتري خبز ونسيت المصاري", "صاحب الفرن قالي خليها عليك"},
        {"بنتي رسمتني اليوم", "عملتلي راس كبير كثير", "علقتها عالثلاجة"}, {"صار لي شهر ما ضحكت من قلبي", "بس اليوم ضحكت", "بسبب فيديو سخيف"}, {"حجزت عند الحلاق وما إجا", "استنيت ساعة"}};
    int instant = 0, twice_ = 0; int answers = 0, wrong = 0, twice = 0, thought = 0, reread = 0; double think_ms = 0, first_ms = 0, all_ms = 0;
    long long T = 1798401600; int c = 0;
    for (auto & talk : talks) {
        remove("/tmp/x.db"); remove("/tmp/x.db-wal"); remove("/tmp/x.db-shm"); auto * m = room_mind_open("/tmp/x.db"); T += 3 * 3600;
        auto call = [&](json q) { q["now"] = T; q["utc_offset"] = 7200; char * r = room_mind_call(m, q.dump().c_str()); json j = json::parse(r); room_mind_free(r); if (j["ok"] != true) printf("FAIL %s\n", j.dump().c_str()); return j; };
        auto ask = [&](const json & t, float heat, int most) { string out; room_ask(e, t["system"].get<string>().c_str(), t["prompt"].get<string>().c_str(), t.contains("grammar") && t["grammar"].is_string() ? t["grammar"].get<string>().c_str() : nullptr, heat, most, [](const char * p, void * u) { *(string *) u += p; }, &out); return out; };
        call({{"do", "base"}, {"id", "exam"}, {"name", "سما"}, {"character", who}});
        printf("\n===== %d\n", ++c);
        for (auto & his : talk) {
            auto h = call({{"do", "heard"}, {"text", his}}); printf("HE   %s\n", his.c_str());
            string want = h["wants"]; auto in = call({{"do", "intent"}}); if (in["none"] == false) want = call({{"do", "intent_done"}, {"text", in["text"]}, {"output", ask(in, 0.1f, 8)}})["wish"];
            if (want == "photo") { auto t = call({{"do", "photo"}, {"text", his}}); if (t.contains("prompt")) { string raw = ask(t, 0.6f, 260); auto r = call({{"do", "photo_ready"}, {"text", his}, {"output", raw}}); printf("PLAN %s\n     => %s\n", raw.c_str(), r.dump().c_str()); } }
            if (want == "search") { auto t = call({{"do", "search"}, {"text", his}}); if (t.contains("prompt")) { string raw = ask(t, 0.4f, 60); printf("NET  %s => %s\n", raw.c_str(), call({{"do", "search_done"}, {"text", his}, {"output", raw}}).dump().c_str()); } }
            auto s0 = std::chrono::steady_clock::now(); auto th = call({{"do", "think"}});
            if (th["none"] == false) { string raw = ask(th, 0.3f, 90); ++thought; if (call({{"do", "think_done"}, {"text", th["text"]}, {"output", raw}}).value("again", false)) { ++twice_; th = call({{"do", "think"}, {"again", true}}); if (th["none"] == false) { raw = ask(th, 0.6f, 90); call({{"do", "think_done"}, {"text", th["text"]}, {"output", raw}}); } } think_ms += ms_since(s0); for (auto & ch : raw) if (ch == '\n') ch = '|'; printf("  (  %s\n", raw.c_str()); }
            auto n = call({{"do", "prepare"}}); if (n["waiting"] != true) continue;
            std::vector<string> u, r; for (auto & x : n["turns"]) { u.push_back(x["user"]); r.push_back(x["reply"]); } std::vector<const char *> up, rp; for (size_t i = 0; i < u.size(); ++i) { up.push_back(u[i].c_str()); rp.push_back(r[i].c_str()); }
            std::vector<string> su, sr; for (auto & x : n["samples"]) { su.push_back(x[0]); sr.push_back(x[1]); } std::vector<const char *> sup, srp; for (size_t i = 0; i < su.size(); ++i) { sup.push_back(su[i].c_str()); srp.push_back(sr[i].c_str()); }
            json shape, drafts = json::array(); room_stats st{};
            const float heat[] = {0.5f, 0.75f, 0.95f, 0.95f, 0.95f}; const int several = n.value("several", 3);
            if (n["instant"] == true) { ++instant; shape = call({{"do", "choose"}, {"texts", json::array()}, {"last", true}}); }
            else for (int from = 0; from < several + 2; from += from ? 2 : several) {
                const int k = from ? 2 : several; string raw[4];
                room_set_system(e, n["system"].get<string>().c_str()); room_set_samples(e, sup.data(), srp.data(), (int) sup.size()); room_set_history(e, up.data(), rp.data(), (int) up.size());
                auto s = std::chrono::steady_clock::now(); room_drafts(e, n["text"].get<string>().c_str(), heat + from, k, [](int32_t w, const char * p, void * x) { if (p) ((string *) x)[w] += p; }, raw, &st); all_ms += ms_since(s); first_ms += st.first_token_ms; ++answers; reread += st.prompt_tokens;
                for (int w = 0; w < k; ++w) drafts.push_back(raw[w]);
                shape = call({{"do", "choose"}, {"texts", drafts}, {"last", from > 0}});
                if (shape["more"] != true) break; ++twice;
            }
            for (size_t i = 0; i < drafts.size(); ++i) { string one = drafts[i]; for (auto & ch : one) if (ch == '\n') ch = '|'; printf("     %5.1f  %s\n", i < shape["scores"].size() ? shape["scores"][i].get<double>() : 0.0, one.c_str()); }
            if (shape["own"] != true) { ++wrong; printf("     (her own words)\n"); }
            json parts = json::array(); for (auto & p : shape["parts"]) { printf("SHE  %s\n", p.get<string>().c_str()); parts.push_back({{"text", p}, {"at", T + 2}}); }
            T += 3; call({{"do", "said"}, {"parts", parts}}); T += 40;
            for (auto & x : h["planned"]) printf("     [%+.1f h] %s\n", (x["at"].get<long long>() - T) / 3600.0, x["text"].get<string>().c_str());
        }
        if (c == 1 || c == 3 || c == 5 || c == 7 || c == 8 || c == 18) { // what she writes when he is silent
            auto weigh = [&](const json & t, const char * kind) { json d = json::array(); for (int i = 0; i < 3; ++i) d.push_back(ask(t, 0.85f, 60)); auto r = call({{"do", "first"}, {"texts", d}, {"kind", t.value("list", string(kind))}}); for (auto & x : d) { string o = x; for (auto & ch : o) if (ch == '\n') ch = '|'; printf("       %s\n", o.c_str()); } printf("%s%s  %s\n", kind, r["own"] == true ? "" : " (ready line)", r["parts"].dump().c_str()); };
            auto nu = call({{"do", "nudge"}}); if (nu["none"] == false) weigh(nu, "nudge");
            T += 5 * 3600; const json ro = call({{"do", "reach_out"}}); for (auto & t : ro["tasks"]) if (t.contains("prompt")) weigh(t, t["kind"].get<string>().c_str()); else printf("%s\n", t["kind"].get<string>().c_str());
            auto co = call({{"do", "call_open"}}); printf("CALL %s\n", co.contains("line") ? co["line"].get<string>().c_str() : "?");
        }
        room_mind_close(m);
    }
    printf("\nTALK RESULT at once %d, thought again %d, rounds %d, own words %d, more drafts %d, thought %d (%.0f ms each), first word %.0f ms, whole %.0f ms, read %d tokens each\n", instant, twice_, answers, wrong, twice, thought, think_ms / std::max(thought, 1), first_ms / answers, all_ms / answers, reread / answers);
}
