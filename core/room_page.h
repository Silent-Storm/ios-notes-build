// Members of struct room_mind. The raw way: the page is only the talk itself and what she knows, and what she writes goes out as it is.
// Two kinds of brain read it. Her own (trained from his books) sees a page of a book; the older one, used until hers arrives, sees the same talk in its own turns.
    struct limits_t { vector<string> to, act, part, how; };
    static const limits_t & limits() {
        static const limits_t l = [] {
            limits_t o; vector<string> * at = nullptr; string line; std::istringstream in(LIMITS_TEXT);
            while (std::getline(in, line)) {
                line = trim(line); if (line.empty() || line[0] == '#') continue;
                if (line[0] == '[') { at = line == "[فعل موجه]" ? &o.to : line == "[فعل]" ? &o.act : line == "[عضو]" ? &o.part : &o.how; continue; }
                if (at) at->push_back(line);
            }
            return o;
        }();
        return l;
    }
    static int hits(const string & t, const vector<string> & list) { int n = 0; for (auto & x : list) n += says(t, {x.c_str()}); return n; }
    // Only a plain description of the act. One word alone, a joke, a curse, a question about health: nothing happens.
    static bool describes_act(const string & t) {
        const auto & l = limits(); if (hits(t, l.to)) return words(t).size() > 1;
        const int a = hits(t, l.act), p = hits(t, l.part), h = hits(t, l.how);
        return (a && p) || (p && h) || (a && h && words(t).size() > 2) || (p >= 2 && words(t).size() > 3 && !says(t, {"دكتور*", "طبيب*", "فحص", "التهاب*", "مرض", "علاج"}));
    }
    bool barred(const string & t) {
        string x = " " + plain(t) + " ";
        const json his = setting("limits", json::object());
        for (auto & w : his.value("no", json::array())) { const string p = plain(w.get<string>()); if (!p.empty() && x.find(p) != string::npos) return true; }
        for (auto & w : his.value("ok", json::array())) { const string p = plain(w.get<string>()); if (p.empty() || describes_act(p)) continue; for (size_t at; (at = x.find(p)) != string::npos;) x.replace(at, p.size(), ""); }
        return describes_act(x);
    }
    // A child has the phone: no love, no pictures of her, nothing of the old talk.
    static bool not_for_a_child(const string & t) { return sweet(t) || heartfelt(t) || says(t, {"حبيبي", "حبيبتي", "حب", "بوسه", "بوس*", "قلبي", "اشتقت*", "بغار", "احضن*", "حضن*", "جسم*"}); }

    long long page_from(bool move) {
        const json g = setting("guard", nullptr); if (g.is_object() && g["kind"] == 2) return g["from"];
        long long from = setting("page_from", -1).get<long long>();
        if (from < 0) { // the first page of this version begins with what he writes now; what was said before stays in the chat and in her memory
            auto r = run("SELECT coalesce((SELECT min(id) FROM message WHERE mine=1 AND kind!='later' AND id>coalesce((SELECT max(id) FROM message WHERE mine=0 AND kind!='later'),0)),(SELECT coalesce(max(id),0)+1 FROM message)) i");
            from = r[0]["i"]; if (move) set("page_from", from);
        }
        auto n = run("SELECT count(*) n FROM message WHERE id>=? AND kind!='later'", {from})[0]["n"].get<long long>();
        const int keep = (int) dial("recent", 54, 6, 54); if (n > keep * 5 / 3) { from = run("SELECT id FROM message WHERE kind!='later' ORDER BY id DESC LIMIT 1 OFFSET " + std::to_string(keep - 1))[0]["id"]; if (move) set("page_from", from); } // forward in one step, so what was read stays read
        return from;
    }
    long long old_from() { return setting("old_from", 0); } // a new brain: what an older one said is not searched any more; what he chose from it stands in the recap
    string when_line(long long at) { const auto c = local(at, off); return string(weekday(c.wday)) + " " + part_at(at); }
    string known_line() {
        string o; const long long today = local(now, off).daynum; int n = 0;
        for (auto & r : run("SELECT text, kind, created FROM memory WHERE status='kept' AND kind NOT IN('كلمة','لحظة') ORDER BY kind!='شخصي', updated DESC LIMIT 24")) {
            const string k = r["kind"]; if (k == "موضوع" && now - r["created"].get<long long>() > 14 * 86400) continue;
            if (++n > 14) break; string t = trim(from_dates(r["text"], today)); if (t.empty()) continue;
            o += " " + t + (t.back() == '.' ? "" : ".");
        }
        const json p = setting("profile_his", json::object());
        for (auto k : {"city", "from", "work", "study", "status", "likes"}) if (p.contains(k) && p[k].is_string() && !trim(p[k]).empty()) {
            static const std::map<string, string> say = {{"city", "ساكن ب"}, {"from", "أصله من "}, {"work", "بيشتغل "}, {"study", "درس "}, {"status", "حالته "}, {"likes", "بيحب "}};
            o += " " + say.at(k) + trim(p[k]) + ".";
        }
        return o;
    }
    static string calm(string t) { // nothing he or the net wrote can be read as a turn of the brain, or as a new speaker
        for (auto x : {"<|", "|>"}) for (size_t at; (at = t.find(x)) != string::npos;) t.erase(at, 2);
        string o; for (char c : t) o += c == '\r' ? '\n' : c; return trim(o);
    }
    string on_page(const json & r) {
        const string media = r["media"].is_null() ? "" : r["media"].get<string>(), text = calm(r["text"]);
        const json x = r["extra"].is_null() ? json::object() : json::parse(r["extra"].get<string>());
        string t = text;
        if (media == "photo") { string a = calm(x.value("about", "")); const string name = calm(x.value("name", "")); if (!name.empty() && a.find(name) == string::npos && plain(text).find(plain(name)) == string::npos) a = name + (a.empty() ? "" : "، " + a); t = (a.empty() ? string("(صورة)") : "(صورة: " + a + ")") + (text.empty() ? "" : " " + text); }
        else if (media == "link") t = "(اغنية: " + calm(x.value("title", "")) + ")" + (text.empty() ? "" : " " + text);
        else if (media == "call") return "";
        if (r["mine"] == 0 && x.contains("feel") && !text.empty()) t = "(" + calm(x["feel"].get<string>()) + ") " + t;
        if (r.contains("reply_to") && !r["reply_to"].is_null()) { auto w = run("SELECT mine, text, media, extra, id FROM message WHERE id=?", {r["reply_to"]}); if (!w.empty() && (guard() != 2 || w[0]["id"].get<long long>() >= page_from(false))) { // the very message he answers
            json y = w[0]; y["reply_to"] = nullptr; string said = on_page(y); for (char & c : said) if (c == '\n') c = ' '; if (!said.empty()) t = "(رد على " + string(y["mine"] == 1 ? "كلامه" : "كلامها") + ": «" + cut(said, 160) + "») " + t; } }
        if (x.contains("status")) { const json & s = x["status"]; const string w = calm(s.value("text", "")), a = calm(s.value("about", "")); t = "(رد على " + string(r["mine"] == 1 ? "حالتك" : "حالته") + (w.empty() && a.empty() ? "" : ": " + (w.empty() ? a : w)) + ") " + t; }
        return t;
    }
    // What was said long ago and fits what he says now, word for word. Everything they ever wrote is searched; only what is not on the page any more is brought.
    string talked_of(const string & text, long long from) {
        if (guard() == 2 || trim(text).empty()) return "";
        string known; { auto q_ = stems(text); for (auto & w : stems("صوره صورتي صوري معي عندي بدي هسا اليوم رحت رايح اجيت شو كيف وين")) q_.erase(w); double top = 0; if (!q_.empty()) for (auto & x : setting("his_pics", json::array())) { const string a = x.value("about", ""); size_t n = 0; const auto has = stems(a); for (auto & w : q_) n += has.count(w); if (n && 2 * n >= q_.size() && (double) n > top) { top = (double) n; known = "# بتعرف من صوره: " + cut(calm(a), 160) + ".\n"; } } }
        static const std::set<string> light = stems("معي عندي بدي اشي ولا لسا يعني طيب ماشي تمام اه آه حبيبتي حبيبي والله هيك هون هناك وين بتتذكري فاكره تتذكري حكيتلك قلتلك قلت حكيت بحكي بعرف بتعرفي عملت اعمل بعمل صار يصير رح راح منيح حلو يوم مبارح امبارح بكرا");
        auto q = stems(text); for (auto & w : light) q.erase(w); if (q.empty()) return known;
        const bool asks = says(text, {"بتتذكر*", "تتذكر*", "فاكره", "متذكره", "حكيتلك", "قلتلك", "خبرتك"});
        struct old { long long id; int mine; string text; long long at; std::set<string> has; };
        static thread_local vector<old> all; static thread_local const void * whose = nullptr; static thread_local string stamp;
        auto edge = run("SELECT count(*) n, coalesce(max(id),0) m, coalesce(sum(length(text)),0) l FROM message WHERE id<? AND id>=? AND kind!='later'", {from, old_from()})[0]; const string st = edge.dump();
        if (whose != this || stamp != st) { all.clear(); whose = this; stamp = st;
            for (auto & r : run("SELECT id, mine, text, at, media, extra FROM message WHERE id<? AND id>=? AND kind!='later' AND coalesce(note,'')!='wrote' ORDER BY id DESC LIMIT 100000", {from, old_from()})) { r["reply_to"] = nullptr; string t = on_page(r); if (t.empty() || (r["mine"] == 0 && against_who(t, r["at"]))) continue; for (char & c : t) if (c == '\n') c = ' '; all.push_back({r["id"], r["mine"].get<int>(), t, r["at"], stems(t)}); } std::reverse(all.begin(), all.end()); }
        if (all.empty()) return known;
        std::map<string, int> often; for (auto & m : all) for (auto & w : q) often[w] += (int) m.has.count(w);
        double whole = 0; auto worth_ = [&](const string & w) { return std::log(1.0 + (double) (all.size() + 20) / (1.0 + often[w])); }; for (auto & w : q) if (often[w]) whole += worth_(w); // a word never said before says nothing
        const int rare = std::max(3, (int) all.size() / 150);
        vector<std::pair<double, size_t>> hits;
        for (size_t i = 0; i < all.size(); ++i) { double v = 0; int n = 0, few = 0; for (auto & w : q) if (all[i].has.count(w)) { v += worth_(w); ++n; few += often[w] <= rare; }
            if (!n || (!few && !asks) || (n < 2 && q.size() > 1 && !asks && v < 0.55 * whole) || v < (asks ? 0.3 : 0.45) * whole || v < 1.2) continue;
            v += (all[i].mine ? 0.3 : 0) - 0.02 * (double) all[i].has.size() + (all[i].text.find("؟") == string::npos && !says(all[i].text, {"شو", "وين", "ليش", "مين", "كيف"}) ? 0.4 : 0); hits.push_back({v, i}); }
        std::stable_sort(hits.begin(), hits.end(), [](auto & a, auto & b) { return a.first != b.first ? a.first > b.first : a.second > b.second; });
        string o; std::set<size_t> used; int n = 0; const long long today = local(now, off).daynum;
        for (auto & h : hits) { if (n >= 2) break; const size_t i = h.second; if (used.count(i) || barred(all[i].text)) continue; bool again = false; for (size_t u : used) again |= close(all[u].text, all[i].text) > 0.8; if (again) continue;
            string part = string(all[i].mine ? "هو حكى" : "هي حكت") + " «" + cut(all[i].text, 140) + "»"; used.insert(i);
            if (i + 1 < all.size() && all[i + 1].mine != all[i].mine && all[i + 1].at - all[i].at < 1800 && !barred(all[i + 1].text)) { part += string(all[i + 1].mine ? "، وهو حكى" : "، وهي حكت") + " «" + cut(all[i + 1].text, 90) + "»"; used.insert(i + 1); }
            o += "# بتتذكر من " + ago(today - local(all[i].at, off).daynum) + ": " + part + ".\n"; ++n; }
        return known + o;
    }
    // Then what he kept of the months he read over. One line at most, and only beside less than two that were said word for word.
    string remembered(const string & text, long long from) {
        string o = talked_of(text, from); if (guard() == 2 || trim(text).empty()) return o; size_t lines = 0; for (size_t i = 0; (i = o.find("# بتتذكر من ", i)) != string::npos; ++i) ++lines; if (lines > 1) return o;
        static const std::set<string> light = stems("معي عندي بدي اشي ولا لسا يعني طيب ماشي تمام اه آه حبيبتي حبيبي والله هيك هون هناك وين بتتذكري فاكره تتذكري حكيتلك قلتلك قلت حكيت بحكي بعرف بتعرفي عملت اعمل بعمل صار يصير رح راح منيح حلو يوم مبارح امبارح بكرا هو هي شو كيف ليش كان كانت");
        auto q = stems(text); for (auto & w : light) q.erase(w); if (q.empty()) return o;
        double top = 0; json best; for (auto & r : run("SELECT text, at FROM recap ORDER BY at DESC")) { const auto has = stems(r["text"]); size_t n = 0; for (auto & w : q) n += has.count(w); const double v = (double) n / (double) q.size(); if (n && v > top && (v >= 0.5 || (n > 1 && v >= 0.34)) && close(r["text"], o) < 0.8) { top = v; best = r; } }
        if (best.is_null()) return o;
        return o + "# بتتذكر من " + ago(local(now, off).daynum - local(best["at"], off).daynum) + ": " + cut(calm(best["text"]), 220) + ".\n";
    }
    struct sheet { string text; bool special; json stops; };
    // hint: what is happening, when she writes first (a reminder she promised, a song she found). It is told as a fact, never as an order.
    sheet write_page(bool raw, bool first, const string & hint, long long at) {
        const bool child = guard() == 2; const long long from = page_from(true);
        auto rows = run("SELECT id, mine, text, at, media, extra, reply_to, reaction FROM message WHERE id>=? AND kind!='later' AND coalesce(note,'')!='wrote' ORDER BY at, id", {from});
        const string head = child ? "ولد صغير ماسك التلفون." : when_line(rows.empty() ? at : rows[0]["at"].get<long long>()) + "." + (raw ? "" : known_line());
        const string him = "هو:", me = her_name + ":"; string o; long long before = rows.empty() ? at : rows[0]["at"].get<long long>();
        long long ask = -1; string asked; for (auto it = rows.rbegin(); it != rows.rend() && (*it)["mine"] == 1; ++it) { ask = (*it)["id"]; asked = on_page(*it) + "\n" + asked; }
        const string old_ = child || ask < 0 || !on("old") ? "" : remembered(asked, from);
        if (raw) {
            const bool near = setting("who_near", true).get<bool>() && rows.size() > 12; // on a long page who they are stands beside what he says now, or a small brain forgets it
            o = (on("time") || child ? "# " + head : string("#")) + "\n" + (child || near ? "" : nerve_who()); string touch; const string fresh_ = child ? "" : (near ? nerve_who() : "") + nerve_now(asked);
            for (auto & r : rows) {
                if (r["id"] == ask) o += fresh_ + old_ + (child ? "" : nerve_light(asked));
                const long long t = r["at"]; if (t - before > 4 * 3600 && on("time")) o += "# " + when_line(t) + ".\n"; before = t;
                string say = on_page(r); if (r["mine"] == 0 && !touch.empty()) { say = "(تفاعل: " + touch + ")" + (say.empty() ? "" : " " + say); touch.clear(); } else if (!touch.empty()) { o += me + " (تفاعل: " + touch + ")\n"; touch.clear(); }
                if (r["mine"] == 1 && !r["reaction"].is_null()) touch = calm(r["reaction"]); // what she put on his words stands before what she says next
                if (say.empty() || (r["mine"] == 0 && against_who(say, t))) continue; for (char & c : say) if (c == '\n') c = ' ';
                o += (r["mine"] == 1 ? him : me) + " " + say + "\n";
                if (r["mine"] == 0 && !r["reaction"].is_null()) o += him + " (تفاعل: " + calm(r["reaction"]) + ")\n"; // and what he put on hers
            }
            if (!touch.empty()) o += me + " (تفاعل: " + touch + ")\n";
            if (first) o += fresh_ + (hint.empty() ? "" : "# " + calm(hint) + "\n");
            return {o + me, false, {"\n" + him, "\n#", "\n\n"}};
        }
        string who = tune().value("sheet", string("إنتِ ") + her_name + "، بنت كبيرة بتراسل شب بتعرفه منيح عالواتساب. بتكتبي فلسطيني، رسائل قصيرة وعادية.");
        for (auto & x : tune().value("life", json::array())) who += "\n- " + x.get<string>();
        o = "<|turn>system\n" + (child ? string("إنتِ بنت كبيرة ولطيفة. ولد صغير ماسك تلفون شب بتعرفيه وبيكتبلك. بتحكي معه بلطف وبساطة.") : who + "\nهسا: " + head + (old_.empty() ? "" : "\n" + old_)) + "<turn|>\n";
        int side = -1; auto speak = [&](int who_, const string & t) { if (side == who_) { o += "\n" + t; return; } if (side >= 0) o += "<turn|>\n"; o += who_ ? "<|turn>user\n" : "<|turn>model\n"; o += t; side = who_; };
        for (auto & r : rows) { string say = on_page(r); if (say.empty()) continue; if (&r == &rows.back() && r["mine"] == 1 && asks_time(r["text"])) say += "\n(الساعة " + spoken_time(local(now, off)) + ")"; if (side < 0 && r["mine"] == 0) speak(1, "(فتح المحادثة)"); speak(r["mine"] == 1, say); }
        if (first) speak(1, "(هو ساكت، " + when_line(at) + (hint.empty() ? "" : ". " + calm(hint)) + ". رسالة منك إله)");
        if (side >= 0) o += "<turn|>\n";
        return {o + "<|turn>model\n", true, {"<turn|>"}};
    }
    // The words of something planned: a reminder keeps its hour, anything else is hers alone.
    json own_put(const string & table, long long id, const string & words_) {
        const bool up = table == "status"; auto r = run(up ? "SELECT at, text, extra FROM status WHERE id=?" : "SELECT at, text, extra FROM message WHERE id=?", {id}); if (r.empty() || r[0]["extra"].is_null()) return {{"text", ""}};
        json x = json::parse(r[0]["extra"].get<string>()); const string fact = x.value("fact", r[0]["text"].get<string>()); string t = trim(words_);
        if (x.value("must", false) && !fact.empty()) { const size_t a = fact.find("الساعة "); const string hour_ = a == string::npos ? "" : plain(fact.substr(a + strlen("الساعة "))); if ((!hour_.empty() && plain(t).find(hour_) == string::npos) || overlap(stems(fact), stems(t)) < 0.34) t = ""; }
        x["fact"] = fact; x["tries"] = x.value("tries", 0) + 1; if (!t.empty()) x["worded"] = true;
        if (up) run("UPDATE status SET text=?, extra=? WHERE id=?", {t, t.empty() ? json(x.dump()) : json(nullptr), id}); else run("UPDATE message SET text=?, extra=? WHERE id=?", {t.empty() ? json(fact) : json(t), x.dump(), id});
        return {{"text", t}, {"at", r[0]["at"]}};
    }
    // Her eyes are her own brain looking at a page of pictures and what each one shows. Nothing here talks to her: the page holds only examples of describing.
    struct sight { const char * en, * col, * ar; };
    static const vector<sight> & sights() {
        static const vector<sight> v = {{"a boy in a yellow shirt playing football in the street", "yellow, grey", "ولد لابس بلوزة صفرا بيلعب طابة بالحارة"}, {"red tomatoes and green cucumbers in a wooden box at the market", "red, green, brown", "بندورة حمرا وخيار أخضر بصندوق خشب بالسوق"}, {"a mountain with snow under a clear sky", "white, blue", "جبل عليه ثلج أبيض والسما زرقا"}, {"a bunch of keys on a black table", "silver, black", "مفاتيح فضية على طاولة سودا"}, {"an old man in a brown jacket sitting on a bench", "brown, green", "ختيار لابس جاكيت بني وقاعد على بنك"},
            {"two purple flowers in a glass of water", "purple, green", "وردتين بنفسجي بكاسة مي"}, {"a girl with an orange umbrella walking in the rain", "orange, grey", "بنت معها شمسية برتقالية وماشية بالمطر"}, {"a pair of white shoes next to a door", "white, brown", "حذا أبيض جنب الباب"}};
        return v;
    }
    static json look_page(int turn) {
        const size_t from = turn ? 4 : 0, n = turn ? 4 : 5; string o = "Photos from a phone. What each one shows, its colors, and the same in Palestinian Arabic.\n\n";
        for (size_t k = 0; k < n; ++k) { auto & x = sights()[from + k]; o += "Photo " + std::to_string(k + 1) + "\nShows: " + x.en + "\nColors: " + x.col + "\nعربي: " + x.ar + "\n\n"; }
        return {{"text", o + "Photo " + std::to_string(n + 1) + "\n\x1e\nShows:"}, {"stops", {"\n\n", "\nPhoto"}}, {"limit", 90}};
    }
    static string looked(const string & out, int turn) {
        std::istringstream in(out); string line, shows, colors, ar; while (std::getline(in, line)) { line = trim(line); if (line.rfind("Colors:", 0) == 0) colors = trim(line.substr(7)); else if (line.rfind("عربي:", 0) == 0) ar = trim(line.substr(strlen("عربي:"))); else if (shows.empty()) shows = line; }
        while (!ar.empty() && ar.back() == '.') ar.pop_back(); if (words(ar).empty()) return "";
        const size_t from = turn ? 4 : 0, n = turn ? 4 : 5; for (size_t k = 0; k < n; ++k) if (shows == sights()[from + k].en || overlap(stems(ar), stems(sights()[from + k].ar)) >= 0.8) return ""; // an example said again is not seeing
        static const std::map<string, string> say = {{"red", "أحمر"}, {"green", "أخضر"}, {"blue", "أزرق"}, {"yellow", "أصفر"}, {"white", "أبيض"}, {"black", "أسود"}, {"brown", "بني"}, {"grey", "رمادي"}, {"gray", "رمادي"}, {"orange", "برتقالي"}, {"purple", "بنفسجي"}, {"pink", "زهري"}, {"beige", "بيج"}, {"silver", "فضي"}, {"gold", "ذهبي"}, {"golden", "ذهبي"}};
        string c, w; int k = 0; std::set<string> had; for (char ch : colors + ",") { if (isalpha((unsigned char) ch)) { w += (char) tolower(ch); continue; } auto f = say.find(w); if (f != say.end() && had.insert(f->second).second && k < 3) { c += (k++ ? " و" : "") + f->second; } w.clear(); }
        return cut(calm(ar), 200) + (c.empty() ? "" : "، ألوانها " + c);
    }
    static string colour(const string & word) {
        static const std::map<string, string> all = [] { std::map<string, string> m; for (auto & x : vector<vector<const char *>>{{"أحمر", "حمرا", "حمراء", "حمر"}, {"أخضر", "خضرا", "خضراء", "خضر"}, {"أزرق", "زرقا", "زرقاء", "زرق"}, {"أصفر", "صفرا", "صفراء", "صفر"}, {"أبيض", "بيضا", "بيضاء", "بيض"}, {"أسود", "سودا", "سوداء", "سود"}, {"بني", "بنية"}, {"رمادي", "رمادية", "سكني"}, {"برتقالي", "برتقالية"}, {"بنفسجي", "بنفسجية", "موف"}, {"زهري", "زهرية"}, {"بيج"}, {"فضي", "فضية"}, {"ذهبي", "ذهبية"}, {"كحلي", "كحلية"}, {"تركواز"}}) for (auto y : x) m[plain(y)] = x[0]; return m; }();
        const string p = plain(word); auto f = all.find(p); if (f == all.end() && p.rfind("و", 0) == 0) f = all.find(p.substr(strlen("و"))); if (f == all.end() && p.rfind("ال", 0) == 0) f = all.find(p.substr(strlen("ال"))); return f == all.end() ? "" : f->second;
    }
    static string first_colour(const string & t) { string last; for (auto & w : words(t)) { if (const string c = colour(w); !c.empty() && last != "مش" && last != "مو" && last != "ولا") return c; last = plain(w); } return ""; }
    static string no_colours(string t) {
        for (size_t a; (a = t.find("، ألوانها ")) != string::npos;) { size_t z = t.find("، ", a + 2); t.erase(a, z == string::npos ? string::npos : z - a); }
        std::istringstream in(t); string w, o; while (in >> w) { string end; for (auto x : {"،", ".", ","}) if (w.size() > strlen(x) && w.compare(w.size() - strlen(x), string::npos, x) == 0) end = x; if (!colour(w).empty()) { if (!end.empty() && !o.empty()) o += end; continue; } o += (o.empty() ? "" : " ") + w; } return o;
    }
    // He puts her right after she looked: "لا، هاد أصفر", "هاي قطة مش كلب". What is kept with the picture follows his word.
    void correct_picture(long long id, const string & text) {
        if (words(text).size() > 8 || text.find("؟") != string::npos) return;
        auto p = run("SELECT id, at, extra FROM message WHERE mine=1 AND media='photo' AND id<? AND kind!='later' ORDER BY id DESC LIMIT 1", {id}); if (p.empty() || p[0]["extra"].is_null() || now - p[0]["at"].get<long long>() > 1800) return;
        if (run("SELECT count(*) n FROM message WHERE id>? AND id<?", {p[0]["id"], id})[0]["n"].get<int>() > 10) return;
        const string about = json::parse(p[0]["extra"].get<string>()).value("about", ""); if (about.empty()) return;
        const string c = first_colour(text); const bool puts_right = says(text, {"لا", "مش", "مو", "قصدي", "غلط", "لونه", "لونها", "هاد", "هاي"});
        if (!c.empty() && puts_right) { tell_about(p[0]["id"], [&](json & x) { x["about"] = no_colours(about) + "، لونها " + c; }); return; }
        vector<string> w; { std::istringstream in(text); string y; while (in >> y) { for (auto x : {"،", ".", "!", ","}) if (y.size() > strlen(x) && y.compare(y.size() - strlen(x), string::npos, x) == 0) y.resize(y.size() - strlen(x)); w.push_back(y); } } size_t k = 0; while (k < w.size() && plain(w[k]) != "مش" && plain(w[k]) != "مو") ++k; if (k + 1 >= w.size()) return;
        const string wrong = w[k + 1]; string right; for (size_t i = 0; i < w.size(); ++i) if (i != k && i != k + 1 && !says(w[i], {"لا", "هاي", "هاد", "هادي", "قصدي", "هدول", "يا", "حبيبتي"})) right += (right.empty() ? "" : " ") + w[i];
        if (right.empty() || !stems(about).count(stem(plain(wrong)))) return;
        tell_about(p[0]["id"], [&](json & x) { std::istringstream in(about); string y, o; bool put = false; while (in >> y) { if (stem(plain(y)) == stem(plain(wrong))) { if (!put) o += (o.empty() ? "" : " ") + right; put = true; continue; } o += (o.empty() ? "" : " ") + y; } x["about"] = o; });
    }
    // written: what the phone read on it. like: a picture he once gave a name, and this one resembles it.
    static string dressed(string about, const json & q) {
        string w = calm(q.value("written", "")); for (char & c : w) if (c == '\n') c = ' '; if (words(w).size() && decode(w).size() > 2) about += "، ومكتوب عليها «" + cut(w, 160) + "»";
        if (const string l = calm(q.value("like", "")); !l.empty()) about += "، بتشبه «" + cut(l, 40) + "» اللي بعتها قبل"; return about;
    }
    void tell_about(const json & id, const std::function<void(json &)> & f) { auto r = run("SELECT extra FROM message WHERE id=?", {id}); if (r.empty()) return; json x = r[0]["extra"].is_null() ? json::object() : json::parse(r[0]["extra"].get<string>()); f(x); run("UPDATE message SET extra=? WHERE id=?", {x.dump(), id}); }
    // He says what is in his picture: with it, or when she asked. The name stays with the picture.
    void name_picture(long long id, const string & text, bool with_it) {
        static const auto bare_ = [](string t) { for (auto x : {"هاي ", "هاد ", "هادا ", "هدا ", "هاذا ", "هذا ", "هذه ", "هاي اسمها ", "اسمها ", "اسمه ", "هدول "}) if (t.rfind(x, 0) == 0) { t = trim(t.substr(strlen(x))); for (auto y : {"اسمها ", "اسمه "}) if (t.rfind(y, 0) == 0) t = trim(t.substr(strlen(y))); break; } return t; };
        string t = trim(text); while (!t.empty() && (t.back() == '.' || t.back() == '!')) t.pop_back(); const string n = bare_(t); const bool points = n != t; const size_t k = words(n).size();
        if (!k || k > 4 || decode(n).size() > 40 || t.find("؟") != string::npos || t.find('?') != string::npos || says(n, {"شو", "وين", "مين", "كيف", "ليش", "ايمتي", "رايك", "شوفي", "اه", "لا", "طيب", "ماشي", "مش", "ما", "بعرف", "حلو*", "زاكي*", "طيبه", "قديم*", "انا", "انت", "انتي", "كتير", "كثير", "والله", "حبيبتي", "هي", "صح", "خلص"})) return;
        long long pic = id;
        if (!with_it) { auto p = run("SELECT id, at, extra FROM message WHERE mine=1 AND media='photo' AND id<? AND kind!='later' ORDER BY id DESC LIMIT 1", {id}); if (p.empty() || now - p[0]["at"].get<long long>() > 1800) return;
            const json x = p[0]["extra"].is_null() ? json::object() : json::parse(p[0]["extra"].get<string>()); if (x.contains("name")) return; pic = p[0]["id"];
            bool asked = false; for (auto & r : run("SELECT text FROM message WHERE mine=0 AND id>? AND id<? AND kind!='later'", {pic, id})) asked |= says(r["text"], {"شو هاي", "شو هاد", "شو هادا", "شو اسم*", "شو الاكله", "شو هالاكله", "شو هال*", "شو في بالصوره", "مين هاد", "مين هاي"});
            if (!asked && !points) return; }
        tell_about(pic, [&](json & x) { x["name"] = calm(n); });
    }
    json raw_page(const json & q) {
        const string kind = q.value("kind", "reply");
        if (kind == "warm") { sheet s = write_page(q.value("raw", true), false, "", now); const string end = s.special ? string("<|turn>model\n") : her_name + ":"; s.text.resize(s.text.size() - end.size()); return {{"waiting", true}, {"text", s.text}, {"special", s.special}}; }
        if (kind == "sample") { sheet s = write_page(q.value("raw", true), false, "", now); const string end = s.special ? string("<|turn>model\n") : her_name + ":"; s.text.resize(s.text.size() - end.size()); s.text += (s.special ? "<|turn>user\n" + calm(q.at("text")) + "<turn|>\n" : "هو: " + calm(q.at("text")) + "\n") + end; return {{"waiting", true}, {"text", s.text}, {"special", s.special}, {"stops", s.stops}, {"limit", 80}}; }
        const bool first = kind != "reply", raw = q.value("raw", true); const long long at = q.value("at", now);
        if (!first) { auto l = run("SELECT id, mine FROM message WHERE at<=? AND kind!='later' ORDER BY id DESC LIMIT 1", {now}); if (!l.empty() && l[0]["mine"] == 1 && setting("touched", 0) == l[0]["id"]) return {{"waiting", false}}; } // she answered it with a sign, and that was all she wanted
        const string text = unanswered(); if (!first && text.empty()) { auto l = run("SELECT mine FROM message WHERE at<=? AND kind!='later' ORDER BY at DESC, id DESC LIMIT 1", {now}); if (l.empty() || l[0]["mine"] != 1) return {{"waiting", false}}; }
        if (first && guard() == 2) return {{"waiting", false}};
        const sheet s = write_page(raw, first, q.value("hint", ""), at); const string w = wants(text);
        page_shown = s.text; return {{"waiting", true}, {"text", s.text}, {"special", s.special}, {"heat", dial("heat", 0.7, 0.3, 1.2)}, {"again", dial("again", 0.5, 0, 1.5)}, {"stops", s.stops}, {"plain", text}, {"wants", guard() == 2 || w == "no" || w == "longing" || w == "story" ? "" : w}, {"limit", (int) dial("long", 420, 60, 600)}};
    }
    string page_shown; // what stood before her for the words she is writing now
    // The older brain wraps what it says: stars, quotes, a line that only tells what it is doing.
    static string tidy_old(string t) {
        for (auto x : {"**", "\"", "«", "»", "“", "”"}) t = replaced(t, x, ""); t = trim(t);
        for (size_t a; (a = t.find('[')) != string::npos;) { const size_t z = t.find(']', a); if (z == string::npos) break; t.erase(a, z - a + 1); } t = trim(t); // a place it left open for a link
        if (words(t).empty() && t.find('-') != string::npos) return "";
        if (!t.empty() && t[0] == '(' && t.back() == ')' && t.find(':') == string::npos) return "";
        return t;
    }
    // What she wrote, cut into messages. Not a word is changed. A sentence is left out only for one of the three limits.
    static string one_emoji(const string & t) { // the first whole one, with its skin and its joined parts
        const auto v = decode(t); std::vector<uint32_t> o; for (size_t i = 0; i < v.size(); ++i) { if (o.empty()) { if (is_emoji(v[i]) || (v[i] >= 0x1F1E6 && v[i] <= 0x1F1FF)) o.push_back(v[i]); continue; }
            const bool flag = v[i] >= 0x1F1E6 && v[i] <= 0x1F1FF && o.size() == 1 && o[0] >= 0x1F1E6 && o[0] <= 0x1F1FF; if (v[i] == 0xFE0F || v[i] == 0x200D || (v[i] >= 0x1F3FB && v[i] <= 0x1F3FF) || o.back() == 0x200D || flag) o.push_back(v[i]); else break; }
        while (!o.empty() && o.back() == 0x200D) o.pop_back(); return encode({o.begin(), o.end()}); }
    // (ضحكة) or (بهدوء) before her words is how she says them. It is not shown; it stays with the message, for her page and for her voice.
    static bool a_feeling(const string & t) { return t.find(':') == string::npos && words(t).size() && words(t).size() <= 3 && says(t, {"ضحكه", "بتضحك", "بضحك", "ضاحكه", "هدوء", "بهدوء", "هاديه", "همس", "بهمس", "بتهمس", "زعلانه", "بزعل", "زعل", "دلع", "بدلع", "معصبه", "بعصبيه", "عصبيه", "بتبكي", "ببكي", "بكي", "بكا", "خجل", "بخجل", "خجلانه", "خجوله", "حنان", "بحنان", "شوق", "بشوق", "فرح", "بفرح", "فرحانه", "مبسوطه", "تنهيده", "بتتنهد", "نعسانه", "بتعب", "تعبانه", "خايفه", "بخوف", "بحزن", "حزينه"}); }
    json raw_done(const json & q) {
        const string me = her_name + ":"; string all = q.at("text"), line; json parts = json::array(), marks = json::array(), feels = json::array(), tos = json::array(), to = nullptr; int dropped = 0; string why;
        std::istringstream in(all); bool begun = false;
        while (std::getline(in, line)) {
            line = trim(line); if (!q.value("raw", true)) line = tidy_old(line);
            if (line.rfind(me, 0) == 0) line = trim(line.substr(me.size())); else if (line.rfind("هو:", 0) == 0 || line.rfind("#", 0) == 0) break;
            if (line.empty()) { if (begun) { if (q.value("raw", true)) break; } continue; } begun = true;
            string words_, feel; for (size_t i = 0; i < line.size();) { // (اغنية: ...) (صورة: ...) (صوت) are things she does
                if (line[i] == '(') { const size_t z = line.find(')', i); if (z != string::npos) {
                    const string in_ = trim(line.substr(i + 1, z - i - 1)); const size_t c = in_.find(':'); const string k = plain(c == string::npos ? in_ : in_.substr(0, c)), v = c == string::npos ? "" : trim(in_.substr(c + 1));
                    const string kind = k == "اغنيه" ? "song" : k == "صوره بروفايل" ? "face" : k == "صوره" ? "photo" : k == "صوت" ? "voice" : k == "فيديو" ? "video" : k == "بحث" ? "search" : k == "اتصال" ? "call" : k == "تفاعل" ? "react" : k == "حاله" ? "status" : k == "رد علي" || k == "رد علي كلامه" ? "quote" : "";
                    if (kind.empty() && a_feeling(in_)) { feel += (feel.empty() ? "" : "، ") + in_; i = z + 1; continue; }
                    if (kind == "quote") { string x = v; for (auto y : {"«", "»", "\""}) x = replaced(x, y, ""); const auto q_ = stems(x); double top = 0; json id; if (guard() != 2) for (auto & r : run("SELECT id, text FROM message WHERE mine=1 AND kind!='later' AND id>=? ORDER BY id DESC LIMIT 60", {page_from(false)})) { const double f = plain(r["text"]) == plain(x) ? 2 : overlap(q_, stems(r["text"])); if (f > top) { top = f; id = r["id"]; } } if (top >= 0.5) { to = id; } i = z + 1; continue; }
                    if (kind == "react") { const string e = one_emoji(v); if (!e.empty() && guard() != 2) marks.push_back({{"kind", "react"}, {"what", e}}); i = z + 1; continue; }
                    if (!kind.empty()) { if (guard() != 2) marks.push_back({{"kind", kind}, {"what", v}}); i = z + 1; continue; } } }
                words_ += line[i++];
            }
            words_ = trim(words_); for (size_t a; (a = words_.find("  ")) != string::npos;) words_.erase(a, 1); if (words_.empty()) continue;
            const bool act = barred(words_), kid = guard() == 2 && not_for_a_child(words_);
            if (act || kid) { ++dropped; why = kid ? "طفل" : describes_act(words_) ? "صريح" : "كلمة شلتها إنت"; auto log = setting("held", json::array()); log.push_back({{"at", now}, {"why", why}, {"text", kid ? string("") : words_}}); while (log.size() > 60) log.erase(log.begin()); set("held", log);
                string rest, cur; auto flush = [&] { if (!trim(cur).empty() && !barred(cur) && !(guard() == 2 && not_for_a_child(cur))) rest += cur; cur.clear(); };
                for (auto c : decode(words_)) { cur += encode({c}); if (c == '.' || c == '!' || c == 0x61F || c == 0x60C || c == '?') flush(); } flush(); words_ = trim(rest);
                if (words_.empty() || barred(words_)) continue; }
            feels.push_back(feel); tos.push_back(to); to = nullptr; parts.push_back(words_); if (parts.size() >= 8) break;
        }
        bool only = parts.empty() && !marks.empty(); for (auto & m : marks) only &= m["kind"] == "photo"; // he shows her a picture and she only writes one back, in his own form: that is an echo, not an answer
        if (only) { auto l = run("SELECT media FROM message WHERE mine=1 AND kind!='later' ORDER BY id DESC LIMIT 1"); only = !l.empty() && l[0]["media"] == "photo"; }
        return {{"parts", parts}, {"feels", feels}, {"tos", tos}, {"marks", marks}, {"again", (parts.empty() && marks.empty()) || only}, {"dropped", dropped}, {"why", why}};
    }
