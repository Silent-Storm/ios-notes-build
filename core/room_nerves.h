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
    string nerve_who() {
        const auto c = local(now, off); const json h = nerve("hers"), i = nerve("his"); const json p = setting("profile_his", json::object()); string a, b;
        if (h.is_object()) { const int y = years_since(h.value("birth", ""), c); a = " اسمها " + her_name + "." + (y > 0 ? " عمرها " + std::to_string(y) + " سنة." : "") + sentence(h.value("city", "").empty() ? "" : "ساكنة ب" + h.value("city", "")); for (auto & x : h.value("lines", json::array())) a += sentence(x); }
        string name = i.is_object() ? i.value("name", "") : ""; if (name.empty()) name = p.value("name", ""); if (!trim(name).empty()) b += " اسمه " + trim(calm(name)) + ".";
        if (i.is_object()) { const int y = years_since(i.value("birth", ""), c); if (y > 0) b += " عمره " + std::to_string(y) + " سنة."; for (auto & x : i.value("lines", json::array())) b += sentence(x); }
        string known = known_line(); if (!trim(name).empty()) for (const string & x : {" اسمه " + trim(name) + "."}) for (size_t at; (at = known.find(x)) != string::npos;) known.erase(at, x.size());
        const json w = nerve("bond"); string t; if (w.is_object()) for (auto & x : w.value("lines", json::array())) t += sentence(x);
        return line_of("هي:", a) + line_of("هو:", b + known) + line_of("بيناتهم:", t);
    }
    // 2: the day, the hour, the sky over each of them.
    string nerve_when() {
        const auto c = local(now, off); string o = "# هسا " + string(weekday(c.wday)) + " " + part_at(now) + "، " + std::to_string(c.day) + " " + month_name(c.month) + " " + std::to_string(c.year) + "، الساعة " + human_time(c) + ". مبارح " + weekday((c.wday + 6) % 7) + " وبكرا " + weekday((c.wday + 1) % 7) + ".";
        if (const string x = occasion(c); !x.empty()) o += " اليوم " + x + ".";
        const json w = setting("world", json::object()); string sky; auto one = [&](const char * k, const char * who) { if (!w.contains(k) || now - w[k].value("at", 0LL) > 6 * 3600) return string(); const json & x = w[k]; string s = string(who) + " ب" + x.value("city", "") + " " + x.value("sky", "") + (x.contains("temp") ? " " + std::to_string((int) lround(x["temp"].get<double>())) + " درجة" : ""); if (const string n = x.value("next", ""); !n.empty()) s += "، وبكرا " + n; return s; };
        const string a = one("his", "عنده"), b = one("hers", "عندها"); if (!a.empty() || !b.empty()) o += " الجو " + a + (a.empty() || b.empty() ? "" : "، ") + b + ".";
        return o + "\n";
    }
    // 9 and 8: where her week puts her now, and what she feels.
    string nerve_day() {
        const auto c = local(now, off); const int m = c.hour * 60 + c.minute; string o; const json d = nerve("day");
        if (d.is_array()) for (auto & x : d) { bool on = x.value("days", json::array()).empty(); for (auto & k : x.value("days", json::array())) on |= k == c.wday; const int f = x.value("from", 0), t = x.value("to", 1440); if (on && (f <= t ? m >= f && m < t : m >= f || m < t)) { o = sentence(x.value("what", "")); break; } }
        const json mood_ = setting("mood", nullptr); const string f = mood_.is_object() ? mood_.value("feeling", mood_.value("name", "")) : mood_.is_string() ? mood_.get<string>() : ""; if (!f.empty() && f != "عادي") o += " حاسة حالها " + f + ".";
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
    string nerve_now(const string & said) { return nerve_when() + nerve_day() + nerve_waiting() + nerve_eye(said) + nerve_world(); }
