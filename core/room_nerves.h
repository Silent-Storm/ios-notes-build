// Members of struct room_mind. Her nerves: short true lines that stand on the page with the talk. They tell, they never order, and nothing here touches what she writes.
// Everything in them comes from him (who she is, who he is, her week, what is between them), from the clock, the sky, or from what was really said.
    static double rad(double d) { return d * M_PI / 180; }
    // Minutes of the local day for a height of the sun; -1 when it never gets there.
    static std::pair<int, int> sun_at(double height, double lat, double lon, long long daynum, long long off) {
        const double n = (double) (daynum - 10957) - lon / 360, m = fmod(357.5291 + 0.98560028 * n, 360), c = 1.9148 * sin(rad(m)) + 0.02 * sin(rad(2 * m)), l = fmod(m + c + 180 + 102.9372, 360);
        const double noon = n + 0.0053 * sin(rad(m)) - 0.0069 * sin(rad(2 * l)), d = asin(sin(rad(l)) * sin(rad(23.44))), h = (sin(rad(height)) - sin(rad(lat)) * sin(d)) / (cos(rad(lat)) * cos(d));
        if (h < -1 || h > 1) return {-1, -1}; const double w = acos(h) / (2 * M_PI), base = (double) (daynum - 10957) - 0.5;
        auto min = [&](double j) { return (int) lround((j - base) * 1440 + (double) off / 60) % 1440; };
        return {(min(noon - w) + 2880) % 1440, (min(noon + w) + 2880) % 1440};
    }
    std::pair<double, double> place(const char * whose) { const json w = setting("world", json::object()); if (w.contains(whose) && w[whose].contains("lat")) return {w[whose]["lat"], w[whose]["lon"]}; return {32.0, 35.0}; }
    string part_at(long long at) { // by the real sun of his city: six is dawn in winter and morning in summer
        const auto c = local(at, off); const int m = c.hour * 60 + c.minute; const auto p = place("his");
        const auto sun = sun_at(-0.83, p.first, p.second, c.daynum, off), light = sun_at(-15, p.first, p.second, c.daynum, off);
        const int rise = sun.first < 0 ? 360 : sun.first, set_ = sun.second < 0 ? 1080 : sun.second, dawn = light.first < 0 || light.first > rise ? rise - 75 : light.first;
        if (m < 120) return "نص الليل"; if (m < dawn) return "آخر الليل"; if (m < rise) return "الفجر"; if (m < 660) return "الصبح"; if (m < 900 && m < set_) return "الظهر"; if (m < set_) return "العصر"; if (m < set_ + 30) return "المغرب"; return m < 1260 ? "المسا" : "الليل";
    }
    static string month_name(int m) { static const char * n[] = {"كانون الثاني", "شباط", "آذار", "نيسان", "أيار", "حزيران", "تموز", "آب", "أيلول", "تشرين الأول", "تشرين الثاني", "كانون الأول"}; return n[(m + 11) % 12]; }
    static int years_since(const string & iso, const clock_t_ & c) { int y = 0, m = 0, d = 0; if (sscanf(iso.c_str(), "%d-%d-%d", &y, &m, &d) != 3 || y < 1900) return -1; return c.year - y - (c.month < m || (c.month == m && c.day < d)); }
    static string sentence(string t) { t = trim(calm(t)); for (char & ch : t) if (ch == '\n') ch = ' '; while (!t.empty() && (t.back() == '.' || t.back() == ' ')) t.pop_back(); return t.empty() ? "" : " " + t + "."; }
    static string line_of(const string & head, const string & body) { return body.empty() ? "" : "# " + head + body + "\n"; }
    json nerve(const char * k) { const json n = setting("nerve", json::object()); return n.contains(k) ? n[k] : json(nullptr); }
    // 1, his half and hers: who they are. Standing at the top, and it wins over anything said before.
    bool on(const char * k, bool otherwise = true) { const json c = nerve("control"); return c.is_object() && c.contains(k) && c[k].is_boolean() ? c[k].get<bool>() : otherwise; }
    double dial(const char * k, double otherwise, double lo, double hi) { const json c = nerve("control"); return c.is_object() && c.contains(k) && c[k].is_number() ? std::min(hi, std::max(lo, c[k].get<double>())) : otherwise; }
    struct half { vector<cards::card> facts; vector<string> rest; };
    // What is known of one of them: what he named by hand, then what stands clearly in his lines. The rest keeps his words.
    half half_of(const json & h) {
        half o; if (!h.is_object()) return o; std::set<string> done, mine;
        for (auto & c : h.value("cards", json::array())) { const string k = c.value("key", ""), v = trim(calm(c.value("value", ""))); if (!c.value("from", "").empty()) done.insert(c["from"]); if (k.empty()) continue; mine.insert(k); if (!v.empty()) o.facts.push_back({k, v}); }
        for (auto & l : h.value("lines", json::array())) { if (!l.is_string() || done.count(l)) continue; const auto c = cards::split(calm(l)); for (auto & x : c.cards) if (!mine.count(x.key)) cards::add(o.facts, x); if (!c.rest.empty()) o.rest.push_back(c.rest); }
        return o;
    }
    // Each thing has an owner. Of herself she reads in her own voice, of him as of him, and what he tells about himself stands in quotes, so it is never taken for hers.
    string nerve_who() {
        const auto c = local(now, off); const json h = nerve("hers"), i = nerve("his"); string a, b, more;
        auto tell = [&](const json & n, bool hers, string & to, const char * tag) {
            const half x = half_of(n); const int y = n.is_object() ? years_since(n.value("birth", ""), c) : -1; const string city = n.is_object() ? trim(n.value("city", "")) : "";
            if (y > 0) to += string(hers ? " عمري " : " عمره ") + std::to_string(y) + " سنة."; if (!city.empty()) to += sentence(string(hers ? "ساكنة ب" : "ساكن ب") + city);
            for (auto & f : x.facts) { if (f.key == "اسم" || (f.key == "عمر" && y > 0) || (f.key == "مدينة" && !city.empty())) continue; to += sentence(cards::said(f, hers)); }
            string q; for (auto & r : x.rest) q += " «" + trim(sentence(r)) + "»"; for (size_t at; (at = q.find(".»")) != string::npos;) q.erase(at, 1); more += line_of(tag, q);
        };
        if (on("hers")) { if (h.is_object()) a = " اسمي " + her_name + "."; tell(h, true, a, "وعنها:"); }
        if (on("his")) { string name = i.is_object() ? i.value("name", "") : ""; if (name.empty()) for (auto & f : half_of(i).facts) if (f.key == "اسم") name = f.value; if (name.empty()) name = setting("profile_his", json::object()).value("name", ""); if (!trim(name).empty()) b = " اسمه " + trim(calm(name)) + "."; tell(i, false, b, "هو بيحكي عن حاله:");
            string known = known_line(); if (!trim(name).empty()) { const string x = " اسمه " + trim(name) + "."; for (size_t at; (at = known.find(x)) != string::npos;) known.erase(at, x.size()); } b += known; }
        const json w = nerve("bond"); string t; if (on("bond") && w.is_object()) for (auto & x : w.value("lines", json::array())) t += sentence(x);
        return line_of("هي:", a) + line_of("هو:", b) + more + line_of("بيناتهم:", t);
    }
    // 2: the day, the hour, the sky over each of them.
    string nerve_when() {
        const auto c = local(now, off); string o = "# هسا " + string(weekday(c.wday)) + " " + part_at(now) + "، " + std::to_string(c.day) + " " + month_name(c.month) + " " + std::to_string(c.year) + "، الساعة " + human_time(c) + ". مبارح " + weekday((c.wday + 6) % 7) + " وبكرا " + weekday((c.wday + 1) % 7) + ".";
        if (const string x = occasion(c); !x.empty()) o += " اليوم " + x + ".";
        const json w = setting("world", json::object()); string sky; auto one = [&](const char * k, const char * who) { if (!w.contains(k) || now - w[k].value("at", 0LL) > 6 * 3600) return string(); const json & x = w[k]; string s = string(who) + " ب" + x.value("city", "") + " " + x.value("sky", "") + (x.contains("temp") ? " " + std::to_string((int) lround(x["temp"].get<double>())) + " درجة" : ""); if (const string n = x.value("next", ""); !n.empty()) s += "، وبكرا " + n; return s; };
        const string a = one("his", "عنده"), b = one("hers", "عندها"); if (on("sky") && (!a.empty() || !b.empty())) o += " الجو " + a + (a.empty() || b.empty() ? "" : "، ") + b + ".";
        return o + "\n";
    }
    // 9 and 8: where her week puts her now, and what she feels.
    string nerve_day() {
        const auto c = local(now, off); const int m = c.hour * 60 + c.minute; string o; const json d = nerve("day");
        if (on("day") && d.is_array()) for (auto & x : d) { bool on = x.value("days", json::array()).empty(); for (auto & k : x.value("days", json::array())) on |= k == c.wday; const int f = x.value("from", 0), t = x.value("to", 1440); if (on && (f <= t ? m >= f && m < t : m >= f || m < t)) { o = sentence(x.value("what", "")); break; } }
        const json mood_ = setting("mood", nullptr); const string f = mood_.is_object() ? mood_.value("feeling", mood_.value("name", "")) : mood_.is_string() ? mood_.get<string>() : ""; if (on("feel", false) && !f.empty() && f != "عادي") o += " حاسة حالها " + f + ".";
        return line_of("هي هسا:", o);
    }
    // 10 and 11: what he said about a day that is today, tomorrow or just gone. She sees it; what she does with it is hers.
    string nerve_waiting() {
        const auto c = local(now, off); string o; int n = 0;
        for (auto & r : run("SELECT what, doing, at, timed FROM plan WHERE at IS NOT NULL AND hers=0 AND state!='gone' AND at BETWEEN ? AND ? ORDER BY at LIMIT 3", {now - 20 * 3600, now + 40 * 3600})) {
            const long long at = r["at"]; const auto x = local(at, off); const long long d = x.daynum - c.daynum; const string day = d < 0 ? "مبارح" : d == 0 ? "اليوم" : d == 1 ? "بكرا" : weekday(x.wday);
            o += string(n++ ? "، و" : " ") + day + " " + (r["timed"] == 1 ? "الساعة " + human_time(x) + " " : "") + (r["doing"] == 1 ? "لازم " : "عنده ") + calm(r["what"]); }
        return line_of("حكالها:", o.empty() ? "" : o + ".");
    }
    // 4: the pictures she really has. None is said as none.
    string nerve_eye(const string & said) {
        if (setting("photos", "on") == "off") return ""; auto all = run("SELECT about FROM album WHERE used=0 ORDER BY id DESC LIMIT 60"); if (all.empty()) return "# ما معها صور جديدة.\n";
        const auto want = stems(said); std::stable_sort(all.begin(), all.end(), [&](const json & a, const json & b) { auto v = [&](const json & r) { return overlap(want, stems(r["about"].is_null() ? string() : r["about"].get<string>())); }; return v(a) > v(b); });
        string o; int n = 0; for (auto & r : all) { const string t = r["about"].is_null() ? "" : cut(calm(r["about"]), 50); if (t.empty() || n >= 3) continue; o += string(n++ ? "، " : " ") + t; } return "# معها " + std::to_string(all.size()) + " صور:" + (o.empty() ? " بدون وصف" : o) + ".\n";
    }
    // 5: one thing that happened today and she has not read twice.
    string nerve_world() { const json x = setting("news", nullptr); if (!x.is_object() || now - x.value("at", 0LL) > 10 * 3600) return ""; return line_of("قرأت بالأخبار:", sentence(cut(x.value("text", ""), 170))); }
    string nerve_now(const string & said) { return (on("time") ? nerve_when() : "") + nerve_day() + (on("plans") ? nerve_waiting() : "") + (on("asked") ? nerve_told(page_from(false)) + nerve_that_day(said, page_from(false)) : "") + (on("pics") ? nerve_eye(said) : "") + (on("news") ? nerve_world() : ""); }

    // 11: what she expects. The page goes on by itself: she writes when, and what she would say then. The hour is hers; this only reads it.
    // "بعد ساعتين" "المسا" "بكرا الصبح" "الجمعة الظهر" "الساعة تسعة ونص" -> a moment after `from`, or -1.
    long long moment_of(const string & head, long long from) {
        const string h = trim(head.substr(0, std::min(head.find('.'), head.find("،")) == string::npos ? head.size() : head.size())); const auto w = pieces(h); if (w.empty()) return -1;
        static const std::map<string, std::pair<int, int>> spans = {{"دقيقه", {1, 0}}, {"دقيقتين", {2, 0}}, {"ساعه", {60, 0}}, {"ساعتين", {120, 0}}, {"يوم", {1440, 0}}, {"يومين", {2880, 0}}, {"اسبوع", {10080, 0}}, {"شوي", {5, 0}}, {"شويه", {5, 0}}};
        for (size_t i = 0; i + 1 < w.size(); ++i) if (w[i].p == "بعد") {
            size_t k = i + 1; double part = 1; if (w[k].p == "نص") { part = .5; ++k; } else if (w[k].p == "ربع") { part = .25; ++k; } else if (w[k].p == "ثلث" || w[k].p == "تلت") { part = 1.0 / 3; ++k; } if (k >= w.size()) break;
            if (auto f = spans.find(w[k].p); f != spans.end()) { double m = f->second.first * part; if (k + 1 < w.size()) { if (w[k + 1].p == "ونص") m += f->second.first == 60 || f->second.first == 120 ? 30 : 0; if (w[k + 1].p == "وربع") m += 15; } return from + (long long) (m * 60); }
            static const std::set<string> nums = {"كم", "كذا"}; bool led = false; int n = 0; for (char ch : w[k].p) { if (!isdigit((unsigned char) ch)) { n = 0; break; } n = n * 10 + ch - '0'; } if (!n) { const int v = nums.count(w[k].p) ? 180 : clock_in(w[k].raw, led); n = v > 0 ? v / 60 : 0; }
            if (n && k + 1 < w.size()) { const string & u = w[k + 1].p; const int each = u.rfind("دقيق", 0) == 0 || u == "دقايق" ? 1 : u.rfind("ساع", 0) == 0 ? 60 : u == "ايام" || u == "يوم" ? 1440 : 0; if (each && n * each <= 20160) return from + n * each * 60LL; }
        }
        const auto c = local(from, off); long long day = -1; int minute = -1; static const vector<std::pair<const char *, const char *>> parts = {{"نص الليل", "نص الليل"}, {"آخر الليل", "آخر الليل"}, {"الفجر", "الفجر"}, {"الصبح", "الصبح"}, {"الظهر", "الظهر"}, {"العصر", "العصر"}, {"المغرب", "المغرب"}, {"العشا", "المسا"}, {"المسا", "المسا"}, {"الليل", "الليل"}, {"بالليل", "الليل"}};
        const string flat_ = " " + plain(h) + " "; string part; for (auto & x : parts) if (flat_.find(" " + plain(x.first) + " ") != string::npos) { part = x.second; break; }
        for (size_t i = 0; i < w.size(); ++i) { if (const int d = weekday_of(w[i].p); d >= 0 && !(i && w[i - 1].p == "مبارح")) { day = c.daynum + (d - c.wday + 7) % 7; break; } if (w[i].p == "بكرا" || w[i].p == "بكره") { day = c.daynum + 1; break; } if (w[i].p == "اليوم") { day = c.daynum; break; } }
        for (size_t i = 0; i + 1 < w.size(); ++i) if (w[i].p == "الساعه" || w[i].p == "عالساعه") { bool led = false; int v = clock_in(w[i + 1].raw, led); if (v < 0) break; if (i + 2 < w.size()) { const string & x = w[i + 2].p; if (x == "ونص") v += 30; else if (x == "وربع") v += 15; else if (x == "وعشره") v += 10; else if (x == "وثلث") v += 20; else if (x == "وخمسه") v += 5; else if (x == "الا" && i + 3 < w.size()) v -= w[i + 3].p == "ربع" ? 15 : w[i + 3].p == "ثلث" ? 20 : w[i + 3].p == "عشره" ? 10 : 5; } minute = (v + 1440) % 1440; break; }
        if (day < 0 && minute < 0 && part.empty()) return -1;
        auto fits = [&](long long t) { return t > from + 20 && (part.empty() || part_at(t) == part); };
        if (minute >= 0) { for (int d = 0; d < 8; ++d) for (int half : {0, 720}) { const int m = minute < 720 || half == 0 ? (minute + half) % 1440 : minute; const long long t = (c.daynum + d) * 86400 - off + m * 60LL; if ((day < 0 || local(t, off).daynum == day) && fits(t) && (!part.empty() || minute > 720 || (m >= 420 && m < 1410))) return t; } if (part.empty()) return -1; }
        const long long start = day >= 0 ? std::max(from, day * 86400 - off) : from; long long a = -1, z = -1; // the part she named, as it really falls that day
        for (long long t = start - start % 600 + 600; t < start + 8 * 86400; t += 600) { if (day >= 0 && local(t, off).daynum > day) break; const bool in = part.empty() ? true : part_at(t) == part; if (in && a < 0 && t > from) a = t; if (in) z = t; if (a >= 0 && !in) break; }
        if (a < 0) return -1; if (part.empty() && day >= 0) return a == start - start % 600 + 600 && day == c.daynum ? a : day * 86400 - off + 11 * 3600; return a + (z - a) * (long long) (std::hash<string>{}(head) % 7 + 1) / 10 / 60 * 60 + (long long) (std::hash<string>{}(head) % 9) * 60; // somewhere inside it, not on its first minute
    }
    json expect_page() {
        if (guard() == 2 || unanswered().size()) return {{"none", true}}; auto l = run("SELECT mine FROM message WHERE at<=? AND kind!='later' ORDER BY at DESC, id DESC LIMIT 1", {now}); if (l.empty()) return {{"none", true}};
        sheet s = write_page(true, true, "", now); s.text.resize(s.text.size() - (her_name + ":").size()); return {{"none", false}, {"text", s.text + "#"}, {"stops", {"\nهو:", "\n\n"}}, {"limit", 420}};
    }
    // What came out, as messages with their moments. What cannot be read as a moment is left out with its words; nothing is put in its place.
    json expect_done(const string & out) {
        json put = json::array(); long long at = now; bool open = false; string words_; int lost = 0; std::istringstream in("#" + out); string line;
        auto flush = [&] { if (open && !words_.empty()) { const json d = raw_done({{"text", words_}, {"raw", true}}); int i = 0; for (auto & x : d["parts"]) { put.push_back({{"text", x}, {"at", at + i * 6}, {"feel", d["feels"][(size_t) i]}}); ++i; } for (auto & m : d["marks"]) if (m["kind"] == "call" || m["kind"] == "photo" || m["kind"] == "song") put.push_back({{"text", ""}, {"at", at + i++ * 6}, {"mark", m}}); } words_.clear(); };
        while (std::getline(in, line)) { line = trim(line); if (line.empty()) continue;
            if (line[0] == '#') { flush(); const long long t = moment_of(line.substr(1), at); open = t > now + 20 && t < now + 21 * 86400; if (open) at = t; else ++lost; continue; }
            if (line.rfind("هو:", 0) == 0) break; if (open) words_ += line + "\n"; }
        const bool more = open && words_.empty() && put.empty(); flush(); while (put.size() > 30) put.erase(put.size() - 1); return {{"parts", put}, {"lost", lost}, {"more", more ? "#" + out.substr(0, out.find_last_not_of(" \n\r") + 1) + "\n" + her_name + ":" : ""}};
    }
    // Everything she had waiting. A new word from him, or a new thought of hers, puts it aside.
    json let_go() { auto old = run("SELECT id FROM message WHERE (at>? OR kind='later') AND mine=0", {now}); run("DELETE FROM message WHERE (at>? OR kind='later') AND mine=0", {now}); return old; }
    // 3: what he already told her when she asked. She sees it, so asking again makes no sense to her.
    string nerve_told(long long from) {
        string o; int n = 0; std::set<string> had; for (auto & r : run("SELECT a.text q, b.text t FROM message a JOIN message b ON b.id=(SELECT min(id) FROM message WHERE id>a.id AND kind!='later') WHERE a.mine=0 AND b.mine=1 AND a.id<? AND a.id>=? AND b.at-a.at<7200 AND b.media IS NULL AND length(b.text)<90 AND length(a.text)<90 ORDER BY a.id DESC LIMIT 4000", {from, old_from()})) {
            const string q = r["q"]; if (!says(q, {"شو اسمك", "قديش عمرك", "كم عمرك", "وين ساكن", "من وين انت", "شو بتشتغل", "وين بتشتغل", "شو بتحب*", "شو بتكره*", "عندك اخوه", "عندك خوات", "ايمتي عيد ميلادك", "شو اكلتك", "شو لونك", "متزوج", "عندك ولاد", "شو برجك"})) continue;
            const string k = plain(q); if (!had.insert(k).second || barred(r["t"])) continue; o += string(n ? "، " : " ") + "«" + cut(calm(q), 50) + "»: " + cut(calm(r["t"]), 60); if (++n == 4) break; }
        return line_of("سألته قبل وجاوب:", o.empty() ? "" : o + ".");
    }
    // Asked about a day, she gets that day: "شو حكينا مبارح", "يوم الخميس شو حكيتلك".
    string nerve_that_day(const string & said, long long from) {
        if (!says(said, {"حكينا", "حكيتلك", "قلتلك", "حكيتيلي", "قلتيلي", "صار", "عملنا", "بتتذكر*", "فاكره"})) return ""; const auto c = local(now, off); long long day = -1; const auto w = pieces(said);
        for (size_t i = 0; i < w.size(); ++i) { const string & p = w[i].p; if (p == "مبارح" || p == "امبارح") { const bool first_ = i && w[i - 1].p == "اول"; day = c.daynum - (first_ ? 2 : 1); } else if (p == "قبل" && i + 1 < w.size()) { const string & u = w[i + 1].p; if (u == "يومين") day = c.daynum - 2; else if (u == "اسبوع") day = c.daynum - 7; else if (u == "اسبوعين") day = c.daynum - 14; else if (i + 2 < w.size() && w[i + 2].p == "ايام") { bool led = false; const int v = isdigit((unsigned char) u[0]) ? atoi(u.c_str()) * 60 : clock_in(w[i + 1].raw, led); if (v > 0) day = c.daynum - v / 60; } } else if (const int d = weekday_of(p); d >= 0 && day < 0) { const long long k = (c.wday - d + 7) % 7; day = c.daynum - (k ? k : 7); } }
        if (day < 0) return ""; const long long a = day * 86400 - off; auto rows = run("SELECT mine, text FROM message WHERE at>=? AND at<? AND id<? AND id>=? AND kind!='later' AND length(text)>12 ORDER BY length(text) DESC LIMIT 24", {a, a + 86400, from, old_from()}); string o; int n = 0;
        for (auto & r : rows) { const string t = calm(r["text"]); if (barred(t) || (r["mine"] == 0 && against_who(t, a))) continue; o += string(n ? "، و" : " ") + (r["mine"] == 1 ? "هو" : "هي") + " «" + cut(t, 110) + "»"; if (++n == 3) break; } return o.empty() ? "" : "# " + ago(c.daynum - day) + " حكوا:" + o + ".\n";
    }
    // 7: something she once said about herself that her nerve says otherwise. It stays on the screen; her page does not show it to her again.
    bool against_who(const string & t, long long at) {
        const json h = nerve("hers"); if (!h.is_object()) return false; const auto w = pieces(t); const int y = years_since(h.value("birth", ""), local(at, off)), y2 = years_since(h.value("birth", ""), local(now, off));
        for (size_t i = 0; i + 1 < w.size(); ++i) { const string & p = w[i].p, & n = w[i + 1].p;
            if (p == "اسمي" && n != plain(her_name) && n != "مش" && n != "حلو" && n != "هو" && n != "من" && n != "علي") return true;
            if (p == "عمري" && y > 0) { int k = 0; for (char ch : n) { if (!isdigit((unsigned char) ch)) { k = 0; break; } k = k * 10 + ch - '0'; } if (k > 9 && k != y && k != y2) return true; }
            if ((p == "ساكنه" || p == "عايشه") && !h.value("city", "").empty() && n.size() > 2 && n.rfind("ب", 0) == 0) { static const std::set<string> towns = [] { std::set<string> s; for (auto x : {"القدس", "رام", "نابلس", "الخليل", "جنين", "طولكرم", "قلقيلية", "أريحا", "بيت", "غزة", "حيفا", "يافا", "عكا", "الناصرة", "اللد", "الرملة", "لبنان", "بيروت", "عمان", "الأردن", "مصر", "القاهرة", "سوريا", "الشام", "دبي", "تركيا", "اسطنبول", "أم", "الطيبة", "الطيرة", "السبع"}) s.insert(plain(x)); return s; }(); const string town = n.substr(strlen("ب")); if (towns.count(town) && plain(h.value("city", "")).find(town) == string::npos) return true; } }
        return false;
    }
    // He says something new about himself that his nerve says otherwise: nothing is changed, he is asked.
    string his_news(const string & t) {
        const json i = nerve("his"); if (!i.is_object() || t.find("؟") != string::npos) return ""; const auto w = pieces(t); const int y = years_since(i.value("birth", ""), local(now, off)); string all = plain(i.value("name", "")); for (auto & x : i.value("lines", json::array())) all += " " + plain(x);
        for (size_t k = 0; k + 1 < w.size(); ++k) { const string & p = w[k].p, & n = w[k + 1].p; auto rest = [&](size_t a) { string o; for (size_t j = a; j < w.size() && j < a + 4; ++j) o += (o.empty() ? "" : " ") + w[j].raw; return o; };
            if (p == "عمري" && y > 0 && atoi(n.c_str()) > 9 && atoi(n.c_str()) != y) return "عمره " + n + " سنة"; if (p == "نقلت" && n.rfind("ع", 0) == 0) return "نقل " + rest(k + 1); if (p == "صرت" && (n == "ساكن" || n == "اشتغل" || n == "بشتغل")) return "صار " + (n == "ساكن" ? "ساكن " : string("يشتغل ")) + rest(k + 2);
            if (p == "ساكن" && n.rfind("ب", 0) == 0 && all.find("ساكن") != string::npos && all.find(n) == string::npos) return "ساكن " + w[k + 1].raw; if (p == "تركت" && (n == "الشغل" || n == "شغلي")) return "ترك شغله"; }
        return "";
    }

    // What he asks about, out of all that stands above, once more and last: a small brain reads best what is nearest.
    static string bone(string p) { // "بتشتغلي" and "بيشتغل" -> "شتغل"
        for (auto x : {"وال", "بال", "ال", "بت", "بي", "بن", "ب", "و"}) if (p.rfind(x, 0) == 0 && decode(p).size() > decode(x).size() + 2) { p = p.substr(strlen(x)); break; }
        auto v = decode(p); if (v.size() > 3 && (v[0] == 0x62A || v[0] == 0x64A) && v[1] != 0x627) v.erase(v.begin()); while (v.size() > 3 && (v.back() == 0x64A || v.back() == 0x643 || v.back() == 0x647 || v.back() == 0x627)) v.pop_back(); return encode(v); }
    string nerve_light(const string & said) {
        if (!on("light", false) || trim(said).empty() || words(said).size() > 14) return ""; const auto c = local(now, off); const json h = nerve("hers"), i = nerve("his"); const json w = setting("world", json::object()); string o; int n = 0;
        auto put = [&](const string & t) { if (!t.empty() && n < 3 && o.find(t) == string::npos) { o += string(n++ ? ". " : "") + t; } };
        const bool her_ = to_her(said), me = says(said, {"انا", "اسمي", "عمري", "شغلي", "بيتي", "عني", "بشتغل", "بحب", "بكره", "عندي", "ساكن"}), ask = said.find("؟") != string::npos || says(said, {"شو", "مين", "وين", "كم", "قديش", "ايمتي", "كيف", "ليش", "بتعرفي", "بتتذكري", "اي", "باي", "احنا", "متذكره", "ناسيه", "عندك", "الجو", "بتحبي", "بتكرهي"}); if (!ask) return "";
        const int hy = h.is_object() ? years_since(h.value("birth", ""), c) : -1, iy = i.is_object() ? years_since(i.value("birth", ""), c) : -1; string name = i.is_object() ? i.value("name", "") : ""; if (name.empty()) name = setting("profile_his", json::object()).value("name", "");
        if (says(said, {"اسمي", "مين انا", "مين معك"}) && !name.empty()) put(calm(name)); if (says(said, {"اسمك", "مين انتي", "مين انت"})) put(her_name);
        if (says(said, {"عمرك"}) && hy > 0) put(std::to_string(hy) + " سنة"); if (says(said, {"عمري"}) && iy > 0) put(std::to_string(iy) + " سنة");
        const bool live = says(said, {"ساكن*", "عايش*", "بيتك", "بلدك", "مدينتك"}); if (live && !me && h.is_object() && !h.value("city", "").empty()) put("ساكنة ب" + h.value("city", ""));
        if (says(said, {"بكرا", "بكره"}) && says(said, {"يوم", "شو بكون"})) put(string() + weekday((c.wday + 1) % 7)); else if (says(said, {"مبارح", "امبارح"}) && says(said, {"يوم", "شو كان", "كان"})) put(string("كان ") + weekday((c.wday + 6) % 7)); else if (says(said, {"شو اليوم", "اي يوم", "باي يوم", "اليوم شو"})) put(string() + weekday(c.wday));
        if (asks_time(said) && !says(said, {"عمر*"})) put((asks_exactly(said) ? spoken_time(c) : human_time(c)) + " " + part_at(now)); if (says(said, {"الصبح ولا", "المسا ولا", "ليل ولا", "نهار ولا"})) put(part_at(now));
        if (says(said, {"التاريخ", "شهر", "باي شهر"})) put(std::to_string(c.day) + " " + month_name(c.month)); if (says(said, {"سنه", "باي سنه"}) && !says(said, {"كم سنه"})) put(std::to_string(c.year));
        if (says(said, {"الجو", "الطقس", "بتشتي", "شتا", "برد", "شوب", "حر"})) { auto sky = [&](const char * k, const char * who) { if (w.contains(k) && now - w[k].value("at", 0LL) < 6 * 3600) put(w[k].value("sky", "") + (w[k].contains("temp") ? " " + std::to_string((int) lround(w[k]["temp"].get<double>())) + " درجة" : "")); }; if (says(said, {"عندك", "عندكم"})) sky("hers", "عندها"); else if (says(said, {"عندي", "عنا"})) sky("his", "عنده"); else { sky("hers", ""); } }
        if (says(said, {"شو عندي", "مواعيد*", "ناسي", "شو وراي"})) { string t = trim(nerve_waiting()); if (!t.empty()) { const size_t a = t.find(": "); t = trim(t.substr(a + 2)); while (!t.empty() && t.back() == '.') t.pop_back(); put(t); } }
        std::set<string> bones; for (auto & x : words(said)) { static const std::set<string> no = {"شو", "انا", "انتي", "انت", "وين", "مين", "كيف", "عندك", "عندي", "اسم", "اسمك", "اسمي", "بتحبي", "بحب", "بتعرفي", "اليوم", "بكرا", "هسا", "كان"}; if (!no.count(x)) { const string b = bone(x); if (decode(b).size() >= 3) bones.insert(b); } }
        auto facts = [&](const json & who, const char * tag) { if (!who.is_object()) return; for (auto & x : who.value("lines", json::array())) { bool hit = false; for (auto & y : words(x)) { const string b = bone(y); for (auto & z : bones) hit |= b == z || (decode(z).size() > 3 && b.find(z) != string::npos) || (decode(b).size() > 3 && z.find(b) != string::npos); } if (hit) { string t = trim(calm(x)); while (!t.empty() && t.back() == '.') t.pop_back(); (void) tag, put(t); } } };
        if (!me || her_) facts(h, "هي"); if (me || !her_) facts(i, "هو"); const json b = nerve("bond"); if (says(said, {"بنعرف", "تعرفنا", "مع بعض", "علاقتنا"}) && b.is_object()) for (auto & x : b.value("lines", json::array())) put(trim(calm(x)));
        if (!n) for (auto & [ask_, in] : vector<std::pair<vector<const char *>, vector<const char *>>>{{{"اخوك*", "اختك", "خوات*", "اخوتك", "اخوي", "اختي"}, {"اخ", "اخت", "خوات", "اخوه", "اخوها", "اختها", "اخوه"}}, {{"امك", "ابوك*", "اهلك", "عيلتك"}, {"ام", "امها", "اب", "ابوها", "اهلها", "عيله"}}, {{"حيوان*", "قطه", "كلب"}, {"قطه", "بسه", "كلب", "عصفور", "ارنب", "سمكه"}}, {{"بتحبي", "تشربي", "تاكلي", "اكلتك", "المفضل*"}, {"بتحب", "بتموت"}}, {{"بتكره*"}, {"بتكره", "ما"}}, {{"بحب", "اكلتي"}, {"بيحب"}}}) {
            bool q_ = false; for (auto x : ask_) q_ |= says(said, {x}); if (!q_) continue; const bool mine_ = me && !her_; const json & who = mine_ ? i : h; if (who.is_object()) for (auto & x : who.value("lines", json::array())) { bool hit = false; for (auto & y : words(x)) for (auto z : in) hit |= y == plain(z); if (hit) { string t = trim(calm(x)); while (!t.empty() && t.back() == '.') t.pop_back(); put(t); } } }
        if (o.empty()) return ""; string q_; { std::istringstream in(said); string l; while (std::getline(in, l)) if (!trim(l).empty()) q_ = trim(l); } // beside his very question, as a page of his books keeps what was said
        return "# بتعرف: «" + cut(calm(q_), 90) + "» " + o + ".\n";
    }
