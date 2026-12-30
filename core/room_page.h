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
        if (n > 90) { from = run("SELECT id FROM message WHERE kind!='later' ORDER BY id DESC LIMIT 1 OFFSET 53")[0]["id"]; if (move) set("page_from", from); } // forward in one step, so what was read stays read
        return from;
    }
    string when_line(long long at) { const auto c = local(at, off); return string(weekday(c.wday)) + " " + part_of_day(c.hour); }
    string known_line() {
        string o; const long long today = local(now, off).daynum; int n = 0;
        for (auto & r : run("SELECT text, kind, created FROM memory WHERE status='kept' AND kind!='كلمة' ORDER BY kind!='شخصي', updated DESC LIMIT 24")) {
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
        if (media == "photo") { const string a = calm(x.value("about", "")); t = (a.empty() ? string("(صورة)") : "(صورة: " + a + ")") + (text.empty() ? "" : " " + text); }
        else if (media == "link") t = "(اغنية: " + calm(x.value("title", "")) + ")" + (text.empty() ? "" : " " + text);
        else if (media == "call") return "";
        if (x.contains("status")) { const json & s = x["status"]; const string w = calm(s.value("text", "")), a = calm(s.value("about", "")); t = "(رد على " + string(r["mine"] == 1 ? "حالتك" : "حالته") + (w.empty() && a.empty() ? "" : ": " + (w.empty() ? a : w)) + ") " + t; }
        return t;
    }
    struct sheet { string text; bool special; json stops; };
    // hint: what is happening, when she writes first (a reminder she promised, a song she found). It is told as a fact, never as an order.
    sheet write_page(bool raw, bool first, const string & hint, long long at) {
        const bool child = guard() == 2; const long long from = page_from(true);
        auto rows = run("SELECT id, mine, text, at, media, extra FROM message WHERE id>=? AND kind!='later' AND coalesce(note,'')!='wrote' ORDER BY at, id", {from});
        const string head = child ? "ولد صغير ماسك التلفون." : when_line(rows.empty() ? at : rows[0]["at"].get<long long>()) + "." + known_line();
        const string him = "هو:", me = her_name + ":"; string o; long long before = rows.empty() ? at : rows[0]["at"].get<long long>();
        if (raw) {
            o = "# " + head + "\n";
            for (auto & r : rows) {
                const long long t = r["at"]; if (t - before > 4 * 3600) o += "# " + when_line(t) + ".\n"; before = t;
                string say = on_page(r); if (say.empty()) continue; for (char & c : say) if (c == '\n') c = ' ';
                o += (r["mine"] == 1 ? him : me) + " " + say + "\n";
            }
            if (first && (!hint.empty() || at - before > 4 * 3600)) o += "# " + when_line(at) + "." + (hint.empty() ? "" : " " + calm(hint)) + "\n";
            return {o + me, false, {"\n" + him, "\n#", "\n\n"}};
        }
        string who = tune().value("sheet", string("إنتِ ") + her_name + "، بنت كبيرة بتراسل شب بتعرفه منيح عالواتساب. بتكتبي فلسطيني، رسائل قصيرة وعادية.");
        for (auto & x : tune().value("life", json::array())) who += "\n- " + x.get<string>();
        o = "<|turn>system\n" + (child ? string("إنتِ بنت كبيرة ولطيفة. ولد صغير ماسك تلفون شب بتعرفيه وبيكتبلك. بتحكي معه بلطف وبساطة.") : who + "\nهسا: " + head) + "<turn|>\n";
        int side = -1; auto speak = [&](int who_, const string & t) { if (side == who_) { o += "\n" + t; return; } if (side >= 0) o += "<turn|>\n"; o += who_ ? "<|turn>user\n" : "<|turn>model\n"; o += t; side = who_; };
        for (auto & r : rows) { const string say = on_page(r); if (say.empty()) continue; if (side < 0 && r["mine"] == 0) speak(1, "(فتح المحادثة)"); speak(r["mine"] == 1, say); }
        if (first) speak(1, "(هو ساكت، " + when_line(at) + (hint.empty() ? "" : ". " + calm(hint)) + ". رسالة منك إله)");
        if (side >= 0) o += "<turn|>\n";
        return {o + "<|turn>model\n", true, {"<turn|>"}};
    }
    json raw_page(const json & q) {
        const bool first = q.value("kind", "reply") != "reply", raw = q.value("raw", true); const long long at = q.value("at", now);
        const string text = unanswered(); if (!first && text.empty()) { auto l = run("SELECT mine FROM message WHERE at<=? AND kind!='later' ORDER BY at DESC, id DESC LIMIT 1", {now}); if (l.empty() || l[0]["mine"] != 1) return {{"waiting", false}}; }
        if (first && guard() == 2) return {{"waiting", false}};
        const sheet s = write_page(raw, first, q.value("hint", ""), at); const string w = wants(text);
        return {{"waiting", true}, {"text", s.text}, {"special", s.special}, {"stops", s.stops}, {"plain", text}, {"wants", guard() == 2 || w == "no" || w == "longing" || w == "story" ? "" : w}, {"limit", 260}};
    }
    // What she wrote, cut into messages. Not a word is changed. A sentence is left out only for one of the three limits.
    json raw_done(const json & q) {
        const string me = her_name + ":"; string all = q.at("text"), line; json parts = json::array(), marks = json::array(); int dropped = 0; string why;
        std::istringstream in(all); bool begun = false;
        while (std::getline(in, line)) {
            line = trim(line);
            if (line.rfind(me, 0) == 0) line = trim(line.substr(me.size())); else if (line.rfind("هو:", 0) == 0 || line.rfind("#", 0) == 0) break;
            if (line.empty()) { if (begun) { if (q.value("raw", true)) break; } continue; } begun = true;
            string words_; for (size_t i = 0; i < line.size();) { // (اغنية: ...) (صورة: ...) (صوت) are things she does
                if (line[i] == '(') { const size_t z = line.find(')', i); if (z != string::npos) {
                    const string in_ = trim(line.substr(i + 1, z - i - 1)); const size_t c = in_.find(':'); const string k = plain(c == string::npos ? in_ : in_.substr(0, c)), v = c == string::npos ? "" : trim(in_.substr(c + 1));
                    const string kind = k == "اغنيه" ? "song" : k == "صوره" ? "photo" : k == "صوت" ? "voice" : k == "فيديو" ? "video" : k == "بحث" ? "search" : k == "اتصال" ? "call" : "";
                    if (!kind.empty()) { if (guard() != 2) marks.push_back({{"kind", kind}, {"what", v}}); i = z + 1; continue; } } }
                words_ += line[i++];
            }
            words_ = trim(words_); if (words_.empty()) continue;
            const bool act = barred(words_), kid = guard() == 2 && not_for_a_child(words_);
            if (act || kid) { ++dropped; why = kid ? "طفل" : describes_act(words_) ? "صريح" : "كلمة شلتها إنت"; auto log = setting("held", json::array()); log.push_back({{"at", now}, {"why", why}, {"text", kid ? string("") : words_}}); while (log.size() > 60) log.erase(log.begin()); set("held", log);
                string rest, cur; auto flush = [&] { if (!trim(cur).empty() && !barred(cur) && !(guard() == 2 && not_for_a_child(cur))) rest += cur; cur.clear(); };
                for (auto c : decode(words_)) { cur += encode({c}); if (c == '.' || c == '!' || c == 0x61F || c == 0x60C || c == '?') flush(); } flush(); words_ = trim(rest);
                if (words_.empty() || barred(words_)) continue; }
            parts.push_back(words_); if (parts.size() >= 6) break;
        }
        return {{"parts", parts}, {"marks", marks}, {"again", parts.empty() && marks.empty()}, {"dropped", dropped}, {"why", why}};
    }
