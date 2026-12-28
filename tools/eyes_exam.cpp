// Does she see, and does she read what is written? Pictures made on the spot, against the real eyes.
#include "room_core.h"
#include "room_mind.h"
#include "third_party/json.hpp"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>
using json = nlohmann::json; using std::string;
int main(int argc, char ** argv) { // brain, eyes, then name:w:h:file.rgb ...
    char err[128] = ""; auto o = room_default_options(); o.n_gpu_layers = 0; o.seed = 5; auto * e = room_open(argv[1], "", o, err, sizeof err); if (!e) { puts(err); return 1; }
    remove("/tmp/e.db"); auto * m = room_mind_open("/tmp/e.db");
    auto call = [&](json q) { q["now"] = 1798401600; q["utc_offset"] = 7200; char * r = room_mind_call(m, q.dump().c_str()); json j = json::parse(r); room_mind_free(r); return j; };
    auto t = call({{"do", "look"}});
    for (int i = 3; i < argc; ++i) {
        string a = argv[i]; size_t x = a.find(':'), y = a.find(':', x + 1), z = a.find(':', y + 1); int w = atoi(a.c_str() + x + 1), h = atoi(a.c_str() + y + 1);
        std::ifstream f(a.substr(z + 1), std::ios::binary); std::vector<uint8_t> px((std::istreambuf_iterator<char>(f)), {});
        string out; auto s = std::chrono::steady_clock::now();
        auto st = room_look(e, argv[2], px.data(), w, h, t["prompt"].get<string>().c_str(), t["grammar"].get<string>().c_str(), t["limit"], [](const char * p, void * u) { *(string *) u += p; }, &out);
        auto id = call({{"do", "heard"}, {"text", ""}, {"media", "photo"}, {"file", "x"}})["id"]; auto d = call({{"do", "look_done"}, {"id", id}, {"output", out}});
        printf("EYES %s  status %d  %.1f s\n%s\n  => %s\n", a.substr(0, x).c_str(), (int) st, std::chrono::duration<double>(std::chrono::steady_clock::now() - s).count(), out.c_str(), d["about"].get<string>().c_str());
    }
}
