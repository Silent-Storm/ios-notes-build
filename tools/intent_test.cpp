// Does the brain understand what is being asked for? Ordinary sentences against the real model.
#include "room_core.h"
#include "room_mind.h"
#include "third_party/json.hpp"
#include <chrono>
#include <cstdio>
#include <string>
using json = nlohmann::json;
int main(int argc, char ** argv) {
    if (argc < 2) return 2;
    remove("/tmp/i.db"); auto * m = room_mind_open("/tmp/i.db"); long long T = 1798401600; char err[128] = "";
    auto o = room_default_options(); o.n_gpu_layers = 0; o.seed = 5; auto * e = room_open(argv[1], "", o, err, sizeof err); if (!e) { puts(err); return 1; }
    auto call = [&](json q) { q["now"] = T; q["utc_offset"] = 7200; char * r = room_mind_call(m, q.dump().c_str()); json j = json::parse(r); room_mind_free(r); return j; };
    const char * t[][2] = {{"وريني شو لابسة", "photo"}, {"بدي أشوف وجهك", "photo"}, {"كيف شكلك اليوم؟ ابعتي", "photo"}, {"ابعتيلي إشي منك عالمطبخ", "photo"}, {"فرجيني حالك", "photo"}, {"صوريلي حالك", "photo"}, {"نفسي أشوفك", "longing"}, {"نفسي أشوفك والله اشتقت", "longing"}, {"ياريت بقدر أشوفك هسا", "longing"},
        {"بدي أسمع صوتك", "voice"}, {"سمعيني إشي بصوتك", "voice"}, {"احكيلي إشي بصوتك مش كتابة", "voice"}, {"هاتي غنية حلوة", "search"}, {"شغليلي إشي نسمعه سوا", "search"}, {"لاقيلي وصفة كنافة", "search"}, {"ابعتي اليوتيوب تبع فيروز", "search"}, {"دوريلي على كوكب زحل", "search"},
        {"احكيلي قصة", "story"}, {"نيّميني على حكاية", "story"}, {"كملي القصة", "story"}, {"بدي أتصل فيكي", "call"}, {"تعي نحكي صوت", "call"}, {"قديش صارت الساعة", "time"}, {"كم الساعة عندك؟", "time"}, {"الوقت متأخر؟ قديش هسا", "time"},
        {"احكيلي كيف كان يومك", ""}, {"بدي أنام", ""}, {"بدي قهوة", ""}, {"ممكن أسألك إشي", ""}, {"اشتريت غنية جديدة للسيارة", ""}, {"سمعت غنية حلوة اليوم", ""}, {"بدي أحكيلك شو صار معي", ""}, {"شفت صورة قديمة إلي", ""}, {"نفسي بكنافة", ""}, {"وصلت البيت من الشغل", ""}, {"احكيلي شو بتحبي", ""}, {"أمي اتصلت فيي", ""},
        // not seen while the rules were written
        {"خليني أشوف هالوجه الحلو", "photo"}, {"بعثيلي صورة إلك وإنتي بالمحل", "photo"}, {"ممكن أشوفك هسا بصورة", "photo"}, {"لو بقدر أشوفك وأحضنك", "longing"}, {"ابعتيلي بصوتك تصبح على خير", "voice"}, {"اشتقت أسمعك", "voice"}, {"في غنية ببالك ابعتيها", "search"}, {"ابعتيلي لينك الغنية اللي حكيتي عنها", "search"},
        {"خرفيني خرافية", "story"}, {"احكيلي سالفة تضحك", "story"}, {"رني علي بس تفضي", "call"}, {"ممكن أتصل هسا؟", "call"}, {"شو الساعة هلأ", "time"}, {"بدي أروح عالسوق", ""}, {"ابعت لأبوي مصاري اليوم", ""}, {"بدي أشوف مباراة بالليل", ""}, {"احكيلي رأيك بصراحة", ""}, {"صوت الجيران عالي", ""}, {"الوقت بيمشي بسرعة معك", ""}, {"وجهي تعبان من الشغل", ""}};
    int ok = 0, n = 0; double ms = 0; int asked = 0;
    for (auto & x : t) {
        T += 100; auto h = call({{"do", "heard"}, {"text", x[0]}}); std::string w = h["wants"]; auto k = call({{"do", "intent"}}); std::string raw;
        if (k["none"] == false) {
            auto s = std::chrono::steady_clock::now();
            room_ask(e, k["system"].get<std::string>().c_str(), k["prompt"].get<std::string>().c_str(), k["grammar"].get<std::string>().c_str(), 0.1f, 8, [](const char * p, void * u) { *(std::string *) u += p; }, &raw);
            ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - s).count(); ++asked;
            w = call({{"do", "intent_done"}, {"text", k["text"]}, {"output", raw}})["wish"];
        }
        const bool good = w == x[1]; ok += good; ++n; printf("INTENT %s %s -> %s (%s) %s\n", good ? "ok   " : "WRONG", x[0], w.empty() ? "-" : w.c_str(), *x[1] ? x[1] : "-", raw.c_str());
        call({{"do", "said"}, {"parts", json::array({{{"text", "."}, {"at", T}}})}});
    }
    printf("INTENT RESULT %d of %d, thought about %d, %.0f ms each\n", ok, n, asked, ms / std::max(asked, 1)); return 0;
}
