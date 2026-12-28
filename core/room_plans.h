#pragma once
// What he says in passing about later: "بكرا عندي دكتور عالعشرة", "لازم أدفع الكهربا هالأسبوع", "نسيت أتصل بأخوي".
// Read by rules, so a date is never guessed by the model. Included by room_mind.cpp inside its namespace, after the text and time helpers.
struct found_plan {
    string what;          // in his words, turned to him: "تدفع الكهربا", "دكتور"
    bool   doing = false; // something he has to do, not somewhere he has to be
    bool   wake = false;  // he wants to be up at that hour
    bool   dated = false, timed = false, soft = false; // soft: some time this week, no fixed day
    long long day = 0;    // day number, when dated
    int    minute = -1;   // minute of that day, when timed
};
struct piece { string raw, p; };
vector<piece> pieces(const string & s) {
    vector<piece> o; string cur;
    auto put = [&] { if (!cur.empty()) { const string q = read_once(cur); if (!q.empty()) o.push_back({cur, q}); } cur.clear(); };
    for (uint32_t c : decode(s)) {
        const bool cut_ = c == ' ' || c == '\n' || c == '\t' || c == 0x60C || c == ',' || c == '.' || c == '!' || c == 0x61F || c == '?' || c == ')' || c == '(' || c == 0xAB || c == 0xBB || c == '"' || c == 0x2026 || is_emoji(c);
        if (cut_) put(); else cur += encode({c});
    }
    put(); return o;
}
int hour_word(const string & p) {
    static const std::map<string, int> h = {{"وحده", 1}, {"واحده", 1}, {"ثنتين", 2}, {"تنتين", 2}, {"ثلاثه", 3}, {"تلاته", 3}, {"ثلاث", 3}, {"تلات", 3}, {"اربعه", 4}, {"اربع", 4}, {"خمسه", 5}, {"خمس", 5}, {"سته", 6}, {"ست", 6}, {"سبعه", 7}, {"سبع", 7}, {"ثمانيه", 8}, {"تمانيه", 8}, {"تمنيه", 8}, {"ثماني", 8}, {"تسعه", 9}, {"تسع", 9}, {"عشره", 10}, {"عشر", 10}, {"احدعش", 11}, {"حداعش", 11}, {"احدعشر", 11}, {"اثنعش", 12}, {"اتنعش", 12}, {"طنعش", 12}, {"تنعش", 12}, {"اثناعشر", 12}};
    const auto f = h.find(p); return f == h.end() ? 0 : f->second;
}
// "10", "10:30", "ال10", "عال10", "عالعشره", "بعشره" -> hour*60+minute, or -1. `led` says the word itself already announces a time.
int clock_in(const string & raw, bool & led) {
    string t; for (uint32_t c : decode(raw)) t += c >= 0x660 && c <= 0x669 ? string(1, (char) ('0' + (c - 0x660))) : encode({c});
    size_t d = 0; while (d < t.size() && !isdigit((unsigned char) t[d])) ++d;
    if (d < t.size()) {
        const string pre = plain(t.substr(0, d));
        if (!pre.empty() && pre != "ال" && pre != "عال" && pre != "ع" && pre != "علي" && pre != "ب" && pre != "ل" && pre != "لل" && pre != "بال") return -1;
        int h = 0, m = 0; size_t i = d; while (i < t.size() && isdigit((unsigned char) t[i])) h = h * 10 + (t[i++] - '0');
        if (i < t.size() && t[i] == ':') { ++i; size_t k = i; while (i < t.size() && isdigit((unsigned char) t[i])) m = m * 10 + (t[i++] - '0'); if (i - k != 2) return -1; led = true; }
        if (i != t.size() || h > 23 || m > 59) return -1;
        led |= pre == "عال" || pre == "ع" || pre == "ال" || pre == "لل"; return h * 60 + m;
    }
    const string p = plain(raw);
    for (const char * pre : {"عال", "ال", "ع", "لل", "بال", "ب", ""}) if (p.rfind(pre, 0) == 0) if (const int h = hour_word(p.substr(strlen(pre)))) { led |= *pre && strcmp(pre, "ب") != 0 && strcmp(pre, "ال") != 0; return h * 60; }
    return -1;
}
// "أدفع" -> "تدفع", "أخوي" -> "أخوك": his words about himself, said back to him.
string turned_verb(const string & raw) {
    auto v = decode(raw); if (v.empty()) return raw;
    if (v[0] == 0x622) { v[0] = 0x627; v.insert(v.begin(), 0x62A); return encode(v); }
    if (v[0] == 0x623 || v[0] == 0x627 || v[0] == 0x646) { v[0] = 0x62A; return encode(v); }
    return raw;
}
string turned(const string & raw) {
    static const std::map<string, string> own = {{"امي", "إمك"}, {"ابوي", "أبوك"}, {"اخوي", "أخوك"}, {"اختي", "أختك"}, {"مرتي", "مرتك"}, {"بنتي", "بنتك"}, {"ابني", "ابنك"}, {"معي", "معك"}, {"لي", "لك"}, {"عندي", "عندك"}, {"حالي", "حالك"}, {"اهلي", "أهلك"}, {"ولادي", "ولادك"}, {"صاحبي", "صاحبك"}, {"صحابي", "صحابك"}, {"خالي", "خالك"}, {"عمي", "عمك"}, {"ستي", "ستك"}, {"سيدي", "سيدك"}, {"جاري", "جارك"}, {"مديري", "مديرك"}, {"بيتي", "بيتك"}, {"شغلي", "شغلك"}, {"تلفوني", "تلفونك"}, {"ضهري", "ضهرك"}, {"ظهري", "ظهرك"}, {"اسناني", "أسنانك"}, {"شعري", "شعرك"}};
    const string p = plain(raw); if (p == "علي" || p == "الي" ) return p == "علي" && decode(raw).back() == 0x64A ? "عليك" : raw;
    if (const auto l = loans().find(p); l != loans().end()) return l->second.mine;
    for (const char * pre : {"", "ب", "ل", "ع", "و", "مع"}) if (p.rfind(pre, 0) == 0) { const auto f = own.find(p.substr(strlen(pre))); if (f != own.end()) return string(pre) + f->second; }
    auto v = decode(raw); // سيارتي -> سيارتك
    if (v.size() >= 5 && v.back() == 0x64A && v[v.size() - 2] == 0x62A) { v.back() = 0x643; return encode(v); }
    return raw;
}
int weekday_of(const string & p) {
    static const std::map<string, int> d = {{"الاحد", 0}, {"الاثنين", 1}, {"الاتنين", 1}, {"الثلاثا", 2}, {"الثلاثاء", 2}, {"التلاتا", 2}, {"الاربعا", 3}, {"الاربعاء", 3}, {"الخميس", 4}, {"الجمعه", 5}, {"السبت", 6}};
    const auto f = d.find(p); return f == d.end() ? -1 : f->second;
}
// The hour he gives when it is all he gives: the answer to "أي ساعة؟".
bool just_an_hour(const string & text, int & minute, int & part);

struct when_said { bool dated = false, timed = false, soft = false, named = false; int part = 0; long long day = 0; int minute = -1; std::set<size_t> used; };
// Reads day and hour out of one sentence. part: 0 none, 1 morning, 2 noon and afternoon, 3 evening and night.
when_said read_when(const vector<piece> & w, long long now, long long off, bool loose = false) {
    when_said r; const auto c = local(now, off); const int now_min = c.hour * 60 + c.minute; int part = 0, clock = -1; bool in_a_while = false;
    auto is = [&](size_t i, std::initializer_list<const char *> x) { if (i >= w.size()) return false; for (auto k : x) if (w[i].p == plain(k)) return true; return false; };
    for (size_t i = 0; i < w.size(); ++i) {
        if (r.used.count(i)) continue;
        const string & p = w[i].p;
        if (is(i, {"بعد"})) {
            if (is(i + 1, {"بكرا", "بكره"})) { r.dated = r.named = true; r.day = c.daynum + 2; r.used.insert({i, i + 1}); continue; }
            if (is(i + 1, {"الظهر"})) { part = 2; r.used.insert({i, i + 1}); continue; }
            if (is(i + 1, {"اسبوع"})) { r.dated = r.named = true; r.day = c.daynum + 7; r.used.insert({i, i + 1}); continue; }
            if (is(i + 1, {"يومين"})) { r.dated = r.named = true; r.day = c.daynum + 2; r.used.insert({i, i + 1}); continue; }
            int add = 0; size_t n = 0;
            if (is(i + 1, {"ساعه"})) { add = 60; n = 2; if (is(i + 2, {"ونص"})) { add = 90; n = 3; } }
            else if (is(i + 1, {"ساعتين"})) { add = 120; n = 2; }
            else if (is(i + 1, {"نص"}) && is(i + 2, {"ساعه"})) { add = 30; n = 3; }
            else if (is(i + 1, {"ربع"}) && is(i + 2, {"ساعه"})) { add = 15; n = 3; }
            else if (i + 2 < w.size()) {
                bool led = false; int k = 0; for (char ch : w[i + 1].p) if (isdigit((unsigned char) ch)) k = k * 10 + (ch - '0'); else { k = 0; break; }
                if (!k) { const int v = clock_in(w[i + 1].raw, led); k = v > 0 ? v / 60 : 0; }
                if (k && k < 200 && is(i + 2, {"ساعات", "ساعه"})) { add = k * 60; n = 3; } else if (k && k < 200 && is(i + 2, {"دقايق", "دقيقه", "دقائق"})) { add = k; n = 3; } else if (k && k < 30 && is(i + 2, {"ايام", "يوم"})) { r.dated = r.named = true; r.day = c.daynum + k; r.used.insert({i, i + 1, i + 2}); continue; }
            }
            if (add) { const long long at = now + add * 60LL; const auto x = local(at, off); r.dated = r.timed = r.named = in_a_while = true; r.day = x.daynum; r.minute = x.hour * 60 + x.minute; for (size_t k = 0; k < n; ++k) r.used.insert(i + k); continue; }
        }
        // "بكره" is also "I hate": it is a day only where a day can stand.
        if (p == "بكرا" || (p == "بكره" && (decode(w[i].raw).back() == 0x629 || loose || i + 1 == w.size() || is(i + 1, {"عندي", "لازم", "بدي", "رح", "الصبح", "المسا", "العصر", "الظهر", "الساعه", "عالساعه", "رايح", "ناوي", "موعد", "بالليل"}) || (i && is(i - 1, {"عندي", "لازم", "رح", "موعدي", "ل", "من"}))))) { r.dated = r.named = true; r.day = c.daynum + 1; r.used.insert(i); continue; }
        if (is(i, {"اليوم", "الليله", "هالليله", "المسا", "هالمسا"})) { if (!r.dated) { r.dated = r.named = true; r.day = c.daynum; } if (p != "اليوم") part = 3; r.used.insert(i); continue; }
        if (is(i, {"هالاسبوع", "هاليومين", "قريبا", "قريب"}) || (is(i, {"هاد", "هاي"}) && is(i + 1, {"الاسبوع"})) || (is(i, {"اخر"}) && is(i + 1, {"الاسبوع"}))) { r.soft = true; r.used.insert(i); if (is(i + 1, {"الاسبوع"})) r.used.insert(i + 1); continue; }
        if (is(i, {"الاسبوع", "الاسبوعين"}) && is(i + 1, {"الجاي", "القادم"})) { r.soft = r.dated = r.named = true; r.day = c.daynum + 7; r.used.insert({i, i + 1}); continue; }
        if (const int d = weekday_of(p); d >= 0) { long long k = (d - c.wday + 7) % 7; if (!k) k = 7; if (is(i + 1, {"الجاي", "القادم"})) r.used.insert(i + 1); if (i && is(i - 1, {"يوم", "ليوم", "بيوم"})) r.used.insert(i - 1); if (is(i + 1, {"الماضي", "اللي"})) continue; r.dated = r.named = true; r.day = c.daynum + k; r.used.insert(i);
            for (size_t b = 1; b <= 2 && b <= i; ++b) if (is(i - b, {"قبل"})) { r.used.insert(i - b); if (r.day > c.daynum + 1) --r.day; } continue; }
        if (is(i, {"الصبح", "الصبحيه", "بكير", "الفجر"})) { part = 1; r.used.insert(i); continue; }
        if (is(i, {"الظهر", "العصر", "عالظهر", "عالعصر"})) { part = 2; r.used.insert(i); continue; }
        if (is(i, {"المغرب", "العشا", "بالليل", "الليل", "عالمغرب"})) { part = 3; r.used.insert(i); continue; }
        if (is(i, {"الساعه", "عالساعه", "ساعه", "علساعه"})) { if (i + 1 < w.size()) { bool led = false; const int v = clock_in(w[i + 1].raw, led); if (v >= 0) { clock = v; r.used.insert({i, i + 1}); ++i; goto tail; } } continue; }
        { bool led = is(i, {"علي", "ع"}) || (i && is(i - 1, {"علي", "ع"})); size_t k = i; if (is(i, {"علي", "ع"}) && i + 1 < w.size()) k = i + 1; else if (is(i, {"علي", "ع"})) continue;
          const int v = clock_in(w[k].raw, led); if (v < 0 || clock >= 0 || (!led && !loose) || is(k + 1, {"دقايق", "دقيقه", "ساعات", "ايام", "مرات", "شيكل", "ناس", "اشيا", "كيلو", "سنين", "اشهر", "شهور"})) continue;
          clock = v; if (k != i) r.used.insert(i); r.used.insert(k); i = k; }
    tail:
        if (is(i + 1, {"ونص"})) { clock += 30; r.used.insert(++i); } else if (is(i + 1, {"وربع"})) { clock += 15; r.used.insert(++i); } else if (is(i + 1, {"وثلث", "وتلت"})) { clock += 20; r.used.insert(++i); }
        else if (is(i + 1, {"وعشره"})) { clock += 10; r.used.insert(++i); } else if (is(i + 1, {"وخمسه"})) { clock += 5; r.used.insert(++i); }
        else if (is(i + 1, {"الا"}) && is(i + 2, {"ربع", "ثلث", "تلت", "عشره", "خمسه"})) { clock -= w[i + 2].p == "ربع" ? 15 : w[i + 2].p == "عشره" ? 10 : w[i + 2].p == "خمسه" ? 5 : 20; r.used.insert({i + 1, i + 2}); i += 2; }
    }
    if (clock >= 0 && !in_a_while) {
        const int h = clock / 60;
        if (h >= 1 && h <= 12) { // which half of the day
            const int base = clock % 720; const bool today = !r.dated || r.day == c.daynum;
            if (part == 1) clock = base; else if (part >= 2) clock = base + 720 - (part == 3 && base < 60 ? 720 : 0);
            else if (today && !r.dated) { clock = base > now_min ? base : base + 720; if (h >= 1 && h <= 5 && clock == base) clock = base + 720; }
            else if (today) clock = base + 720 > now_min && (base <= now_min || h < 7) ? base + 720 : base;
            else clock = h >= 7 && h != 12 ? base : base + 720; // "tomorrow at ten" is the morning, "tomorrow at three" is not the night
        }
        r.timed = true; r.minute = clock;
        if (!r.dated) { r.dated = true; r.day = c.daynum + (clock <= now_min ? 1 : 0); }
    } else if (part && !in_a_while) { r.minute = -1; if (!r.dated && loose) { r.dated = true; r.day = c.daynum; } }
    r.part = part; return r;
}
vector<found_plan> plans_in(const string & text, long long now, long long off) {
    vector<found_plan> o; string cur; vector<string> parts; const auto c = local(now, off);
    for (uint32_t x : decode(text + "\n")) { if (x == '\n' || x == '.' || x == '!' || x == 0x60C || x == ',' || x == 0x61F || x == '?') { if (!trim(cur).empty()) parts.push_back(x == 0x61F || x == '?' ? cur + "؟" : cur); cur.clear(); } else cur += encode({x}); }
    long long carried = 0; bool carry = false; // "بكرا يوم طويل، عندي دكتور عالعشرة"
    for (auto & s : parts) {
        const auto w = pieces(s); if (w.size() < 2 && !carry) continue;
        when_said t = read_when(w, now, off);
        if (t.dated && !t.timed && w.size() == t.used.size()) { carry = true; carried = t.day; continue; }
        const bool question = s.find("؟") != string::npos;
        if (says(s, {"مبارح", "كان عندي", "كان لازم", "كنت بدي", "كنت رح", "هسا", "عندك", "لازمك", "عنده", "عندها", "عندهم", "لو", "ياريت", "ريت", "يمكن"}) || question) { if (t.dated) { carry = true; carried = t.day; } continue; }
        for (size_t i = 0; i < w.size(); ++i) {
            const string & p = w[i].p; const bool no = i && (w[i - 1].p == "ما" || w[i - 1].p == "مش" || w[i - 1].p == "ولا" || w[i - 1].p == "بدون");
            const bool have = p == "عندي" || p == "وعندي" || p == "عنا" || p == "موعدي", must = p == "لازم" || p == "ولازم" || p == "نسيت" || p == "ونسيت" || p == "ذكريني" || p == "انسي" || p == "علي", will = p == "بدي" || p == "وبدي" || p == "رح" || p == "ورح" || p == "ناوي" || p == "رايح" || p == "مسافر";
            if (!have && !must && !will) continue;
            if (no && p != "انسي") break;
            found_plan f; f.dated = t.dated || carry; f.day = t.named || !carry ? t.day : carried; f.timed = t.timed; f.minute = t.minute; f.soft = t.soft;
            if (carry && !t.named && t.timed && f.day != c.daynum) { const int b = t.minute % 720; f.minute = t.part ? t.minute : b >= 420 ? b : b + 720; }
            size_t k = i + 1; if (p == "علي") { if (k >= w.size() || w[k].p != "ادفع") continue; }
            while (k < w.size() && (t.used.count(k) || w[k].p == "رح" || w[k].p == "انا" || w[k].p == "كمان" || w[k].p == "اني" || w[k].p == "موعد" || w[k].p == "لازم")) ++k;
            if (p == "رايح" || p == "مسافر") k = i;
            if (k >= w.size()) continue;
            string what; int n = 0; bool verb = false;
            for (size_t j = k; j < w.size() && n < 6; ++j) {
                static const std::set<string> stop = {"وبعدين", "وبعدها", "عشان", "لانه", "لاني", "بس", "لانو", "وما", "ومش", "قبل", "بعدين", "اذا", "لما", "وانا", "يا", "حبيبتي", "وبدي", "ولازم", "وعندي", "ورح", "مشان", "ضروري", "كثير", "انشالله", "ان"};
                if (t.used.count(j)) { if (n && j + 1 < w.size() && !t.used.count(j + 1) && n >= 2) break; continue; }
                if (j > k && stop.count(w[j].p)) break;
                string r = w[j].raw;
                if (n == 0 && !have) { const auto v = decode(r); verb = v.size() >= 3 && w[j].p.rfind("ال", 0) != 0 && (v[0] == 0x623 || v[0] == 0x622 || v[0] == 0x627 || (v[0] == 0x646 && v.size() >= 4)); if (verb) r = turned_verb(r); else if (p == "رايح" || p == "مسافر" || w[j].p == "رايح" || w[j].p == "مسافر") verb = false; else { n = 0; break; } }
                else r = turned(r);
                what += (n ? " " : "") + r; ++n;
            }
            if (!n || words(what).empty() || forbidden(what)) break;
            const string first = w[k].p;
            if (have) { // an appointment, not a possession
                if (!f.dated) break;
                if (says(what, {"شغل", "دوام", "عطله", "وقت", "يوم", "اخبار", "خبر", "ورديه", "ولا", "فراغ", "مفاجاه", "سوال", "استراحه"})) break;
            } else {
                static const std::set<string> talk = {"انام", "احكي", "احكيلك", "اسالك", "اقولك", "اقلك", "احكيلكم", "اعرف", "افهم", "ارتاح", "اكون", "اصير", "اشوفك", "اسكر", "اقفل", "اكمل", "اضل", "اترك", "اتركك", "اسمع", "اسمعك", "اضحك", "اسكت", "اموت", "ابكي", "اتغير", "اغير", "احبك", "احضنك", "ابوسك", "اصدق", "انسي", "اعترف", "ارد", "ارجعلك", "اتحمل", "اقتل", "انتحر", "اهرب", "ابطل", "اوقف", "اضعف", "انحف", "استني", "اصبر", "افكر", "اعيش", "احس", "اعطيك", "ابعتلك", "اتصل فيكي", "اتزوج", "اتجوز"};
                if (talk.count(first)) break;
                if ((first == "اروح" || first == "ارجع" || first == "اطلع" || first == "اكل") && n < 2) break;
                if (says(what, {"فيكي", "معك", "عليكي", "الك"}) && !says(what, {"اتصل"})) break;
                f.wake = first == "اصحي" || first == "اقوم" || first == "افيق"; f.doing = verb;
                if (will && !f.dated) break;
                if ((first == "ابلش" || first == "ابدا" || first == "اخلص" || first == "ارجع") && n < 2) break;
                if (will && !f.timed && f.dated && f.day <= c.daynum) break;
                if (f.wake && !f.timed) break;
                if (first == "اصل" && !f.timed) break;
            }
            if (f.wake) { f.minute %= 720; if (!t.named || f.day == c.daynum) f.day = c.daynum + (f.minute <= c.hour * 60 + c.minute ? 1 : 0); }
            else if (f.timed && !t.part && f.minute < 720 && says(what, {"عرس", "حفله", "سهره", "عزومه", "معزوم*", "مباراه", "عشا", "خطبه", "سينما"})) f.minute += 720;
            f.what = what; if (f.dated && !f.timed && !f.soft && f.day < c.daynum) break;
            if (f.timed && f.day * 86400LL + f.minute * 60LL <= now + off + 120) break;
            o.push_back(f); break;
        }
        if (t.dated) { carry = true; carried = t.day; }
    }
    return o;
}
bool just_an_hour(const string & text, int & minute, int & part) {
    const auto w = pieces(text); if (w.empty() || w.size() > 6) return false;
    static const std::set<string> filler = {"الساعه", "عالساعه", "ساعه", "علي", "ع", "الصبح", "المسا", "العصر", "الظهر", "بالليل", "ونص", "وربع", "وثلث", "الا", "ربع", "ثلث", "بعد", "حوالي", "تقريبا", "يمكن", "المغرب", "والله", "اظن", "بكرا"};
    int hours = 0; for (auto & x : w) { bool led = false; if (filler.count(x.p)) continue; if (clock_in(x.raw, led) >= 0) ++hours; else return false; }
    if (hours != 1) return false;
    part = 0; for (auto & x : w) if (x.p == "الصبح") part = 1; else if (x.p == "الظهر" || x.p == "العصر") part = 2; else if (x.p == "المسا" || x.p == "بالليل" || x.p == "المغرب") part = 3;
    const auto t = read_when(w, 0, 0, true); if (!t.timed) return false;
    minute = t.minute % 720; return true;
}
