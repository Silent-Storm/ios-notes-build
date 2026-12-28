// What makes her somebody: questions about herself, never denying she has a life, never repeating a sentence somebody wrote for her,
// questions about the world, and noticing that another person is holding his phone. Plain rules, no model.
#pragma once
static bool her_verb(const string & w) { // بتحبي، تسافري، اكلتي: a verb said to her
    static const std::set<string> past = {"اكلتي", "رحتي", "درستي", "عملتي", "كنتي", "نمتي", "شفتي", "سمعتي", "لبستي", "طبختي", "صحيتي", "عيطتي", "حلمتي", "سافرتي", "حبيتي", "شربتي", "تغديتي", "تعشيتي", "فطرتي", "اشتغلتي", "صرتي", "ندمتي", "زعلتي", "قريتي", "ربحتي", "جربتي", "اشتريتي", "خفتي", "ضحكتي", "انولدتي", "فكرتي", "تعلمتي", "طلعتي", "وقعتي", "رقصتي", "غنيتي", "رسمتي", "مرضتي"};
    if (past.count(w)) return true;
    auto v = decode(w); for (auto & e : {vector<uint32_t>{0x647, 0x627}, vector<uint32_t>{0x647, 0x645}, vector<uint32_t>{0x647}}) if (v.size() > e.size() + 4 && std::equal(e.rbegin(), e.rend(), v.rbegin()) && v[v.size() - e.size() - 1] == 0x64A) { v.resize(v.size() - e.size()); break; } // بتكرهيها، بتلاحظيه
    if (v.size() >= 4 && v[v.size() - 1] == 0x64A && v[v.size() - 2] == 0x646) return false; // بتخليني: "me", not "you"
    if (v.size() < 4 || v.back() != 0x64A) return false;
    return v[0] == 0x62A || (v[0] == 0x628 && v[1] == 0x62A);
}
static bool to_her(const string & t) {
    static const std::set<string> not_her = {"هداك", "هديك", "هناك", "شباك", "سمك", "شوك", "ملك", "بنك", "ديك", "معك", "عليك", "فيك", "اليك", "ممكن", "مالك", "يومك", "كيفك", "وينك", "شكلك", "حبيبك", "بحبك", "اشتقتلك", "بدك", "تكتك", "كعك", "علك", "شبك", "ابعتلك", "بعتلك", "حكيتلك", "قلتلك", "خليك", "بقلك", "بحكيلك"};
    const auto all_ = words(t); if (all_.size() <= 4 && !all_.empty()) { const auto v = decode(all_.back()); const bool fav = v.size() >= 4 && v.back() == 0x643 && !not_her.count(all_.back()); if (fav && (all_[0] == "شو" || all_[0] == "كيف" || all_[0] == "وين" || all_[0] == "احكيلي" || all_[0] == "مين" || all_[0] == "ليش")) return true; } // شو برجك، شو سرك
    for (auto & w : words(t)) if (her_verb(w) || w == "انتي" || w == "عندك" || w == "رايك" || w == "نفسك" || w == "بدك" || w == "الك" || w == "المفضل" || w == "المفضله" || w == "عنك" || w == "حالك") return true;
    return false;
}
// "ما بقدر آكل", "ما عندي أكلة مفضلة", "أنا مجرد...": the sentences that spoil everything. "ما بوكل باذنجان" is a taste and stays.
static bool denies_herself(const string & all) {
    static const std::set<string> body = {"اكل", "اوكل", "بوكل", "باكل", "اتذوق", "بتذوق", "اشرب", "بشرب", "البس", "بلبس", "احلم", "بحلم", "اسافر", "بسافر", "اطبخ", "بطبخ", "احس", "بحس", "اشم", "بشم", "المس", "بلمس", "امشي", "بمشي", "اطلع", "بطلع", "ابكي", "ببكي", "اعيط", "بعيط", "اتعب", "بتعب", "امرض", "بمرض", "اسوق", "بسوق", "ارقص", "برقص", "اسبح", "بسبح", "اكبر", "بكبر", "انام", "اشتغل", "بشتغل", "اعيش", "بعيش", "اجرب", "بجرب"};
    static const std::set<string> open = {"اشي", "اكل", "زي", "مثل", "متل", "ولا", "ابدا", "اصلا", "عن", "لاني", "لانه", "بس", "الاكل", "طعام", "مشاعر", "اشياء", "فعليا", "حقيقي", "وما", "انا", "عشان"};
    static const std::set<string> own = {"جسم", "جسد", "احلام", "حلم", "مشاعر", "احاسيس", "ذكريات", "طفوله", "اهل", "عيله", "عمر", "راي", "ذوق", "تفضيلات", "تفضيل", "شكل", "حياه", "معده", "شغل", "انف", "ايدين", "عيون", "وجه", "صوت", "ريحه"};
    string s; vector<string> lines; for (auto c : decode(all + "\n")) { if (c == '\n' || c == '.' || c == '!' || c == 0x61F || c == 0x60C || c == ',') { if (!words(s).empty()) lines.push_back(s); s.clear(); } else s += encode({c}); }
    for (auto & l : lines) {
        if (says(l, {"انا مجرد", "زي البشر", "مثل البشر", "متل البشر", "مش انسانه", "مش بشر", "ما عندي اشي مفضل", "ما بفرق عندي اللون", "كوني", "بصفتي", "تجربه بشريه", "مش انسان", "اشي مش انسان", "برنامج", "روبوت", "نموذج لغوي", "ما الي طعم", "مش موجوده عن جد"})) return true;
        auto w = words(l); for (auto & x : w) if (x == "وما" || x == "فما" || x == "ومش") x = x.substr(strlen("و"));
        for (size_t i = 0; i < w.size(); ++i) {
            const bool no = w[i] == "ما" || w[i] == "مش" || w[i] == "ولا" || w[i] == "لا"; if (!no) continue;
            size_t k = i + 1; if (k < w.size() && (w[k] == "بقدر" || w[k] == "بعرف" || w[k] == "قادره" || w[k] == "اقدر")) { if (w[k] != "بعرف" && k + 1 < w.size() && body.count(w[k + 1]) && w[k + 1] != "انام" && (k + 2 >= w.size() || open.count(w[k + 2]) || w[k + 1] == "اتذوق")) return true; continue; }
            if (k < w.size() && body.count(w[k]) && w[k] != "بحس" && (k + 1 >= w.size() || open.count(w[k + 1])) ) return true;
            if (k < w.size() && w[k] == "بحس" && (k + 1 >= w.size() || w[k + 1] == "زي" || w[k + 1] == "بالطعم" || w[k + 1] == "بالمشاعر")) return true;
            if (k + 1 < w.size() && (w[k] == "عندي" || w[k] == "الي")) { if (own.count(w[k + 1]) && w[k + 1] != "شغل") return true; for (size_t j = k + 1; j < w.size() && j < k + 4; ++j) if (w[j].rfind("مفضل", 0) == 0 || w[j] == "محدد" || w[j] == "محدده" || w[j] == "معين" || w[j] == "معينه") return true; }
        }
    }
    return false;
}
// A question about the world, not about him, her or the two of them: it deserves a true answer.
static string world_question(const string & t) { // the words worth looking up, or nothing
    static const std::set<string> mine = {"انا", "اني", "معي", "عندي", "عني", "في", "شغلي", "امي", "ابوي", "اهلي", "بيتي", "صاحبي", "اعمل", "اروح", "احكي", "البس", "اوكل", "اكل", "اجي", "بقدر", "بدي", "لازم", "احنا", "بيننا", "حكيت", "حكيتلك", "قلتلك", "اليوم", "هسا", "مبارح", "بكرا", "رحت", "كنت", "عملت", "اطبخ", "انام", "نروح", "نعمل", "نطلع", "ناكل"};
    static const std::set<string> ask = {"ليش", "كيف", "مين", "شو", "وين", "كم", "قديش", "ايمتي", "امتي", "هل", "اي", "يعني", "معني", "الفرق", "بين", "هو", "هي", "هم", "سبب", "اكبر", "اصغر", "اول", "اطول", "اسرع", "بتعرفي", "تعرفي", "قوليلي", "احكيلي", "عن", "بالزبط", "بالضبط", "عاصمه", "اخترع", "اكتشف", "طيب", "من", "على", "علي", "الي", "ايش", "صار", "كان", "كانت", "بيصير", "بتصير", "بيكون", "بتكون", "يا", "ولا", "و", "انه", "انو", "كل", "بسنه", "سنه", "شي", "اشي", "في", "ما", "لما"};
    static const std::set<string> ours = {"مالك", "يومك", "نهارك", "شغلك", "مزاجك", "صحتك", "بتعملي", "وينك", "كيفك", "رايك", "صوتك", "الساعه", "الوقت", "حبيبتي", "اخبارك", "الاخبار", "عامله", "القصه", "الموضوع", "السبب", "قصدك", "هاد", "هاي", "هداك", "هديك"};
    const auto w = words(t); if (w.size() < 2 || w.size() > 16) return "";
    static const std::set<string> do_ = {"اطبخ", "اشتري", "احضر", "اقرا", "اهدي", "اتعلم", "اتفرج"}, or_ = {"اغير", "اشتري", "اترك", "اسافر", "اتعلم", "ادرس", "ابيع", "احكي", "اعتذر", "اسامح"};
    const bool with_her = says(t, {"معك", "الك", "عندك", "نفسك", "احكيلك"});
    const bool to_you = to_her(t);
    if (!with_her && !to_you && ((w[0] == "شو" && do_.count(w[1])) || (or_.count(w[0]) && std::count(w.begin(), w.end(), "ولا")))) { string all; for (size_t i = 0; i < w.size() && i < 6; ++i) all += (i ? " " : "") + w[i]; return all; }
    const auto we = decode(w.size() > 1 ? w[1] : ""); static const std::set<string> two = {"بنحكي", "بنتخانق", "بنلتقي", "بنطلع", "بنزعل", "بنضل", "بنكون", "بنشوف"}; // "ليش بنتثاوب": we, all of us
    if (!with_her && !to_you && ((w[0] == "ليش" && we.size() > 3 && we[0] == 0x628 && we[1] == 0x646 && !two.count(w[1])) || ((w[0] == "اذا" || w[0] == "لو") && says(t, {"شو بصير", "شو بيصير"}) && !says(t, {"بيناتنا", "انا وانتي"})))) { string all; for (size_t i = 0; i < w.size() && i < 7; ++i) all += (i ? " " : "") + w[i]; return all; }
    if (w.size() < 3) return "";
    static const std::set<string> starts = {"ليش", "كيف", "مين", "شو", "وين", "كم", "قديش", "ايمتي", "امتي", "هل", "بتعرفي", "ايش", "طيب", "مين", "اي"};
    if (!starts.count(w[0]) && !(w.size() > 1 && starts.count(w[1]))) return "";
    if (w[0] == "كيف" && w.size() > 1 && her_verb(w[1])) return "";
    { string rest; for (auto & x : w) if (x != "بتعرفي" && x != "تعرفي" && x != "احكيلي" && x != "قوليلي") rest += x + " "; if (to_her(rest)) return ""; }
    string o; int n = 0; static const std::set<string> fine = {"بتعرفي", "تعرفي", "احكيلي", "قوليلي"};
    for (auto & x : w) { if ((mine.count(x) && x != "في" && !(x == "لازم" && (w[0] == "ليش" || w[0] == "كم" || w[0] == "كيف"))) || ours.count(x)) return ""; if (her_verb(x) && !fine.count(x)) return ""; if (!ask.count(x) && n < 5) { o += (o.empty() ? "" : " ") + x; ++n; } }
    return n ? o : "";
}

// Things a small brain gets wrong and somebody could be hurt by: what is true about them, for her to say in her own words.
static string sure_of(const string & t) {
    const auto w = words(t); auto any = [&](std::initializer_list<const char *> l) { for (auto & x : w) for (auto k : l) if (x == k || x == string("ال") + k || x == string("ل") + k || x == string("و") + k) return true; return false; };
    const bool ate = any({"اكلت", "اكل", "بلعت", "بلع", "بلعنا", "شربت", "شرب", "باكل", "اشرب", "بشرب", "بلعها", "بلعت"});
    if (ate && any({"مغناطيس", "مغنطيس", "بطاريه", "بطاريات", "مغناطيسات"})) return "Swallowing a magnet or a battery is dangerous even with no pain: they can hurt the bowel. If it really happened, go to the hospital at once and do not wait.";
    if (any({"كلور", "اكونوميكا"}) && any({"اخلط", "خلط", "خلطت", "مع", "بخلط", "نخلط"})) return "Never mix bleach with acid or other cleaners: it makes a poisonous gas. If it was mixed, leave the room and open the windows.";
    if (ate && any({"كلور", "اكونوميكا", "اسيد", "منظف", "بنزين", "كاز"})) return "It is poisonous. Do not make yourself vomit; call the emergency number 101 or go to the hospital at once.";
    if (any({"فحم", "كانون", "منقل", "مولد"}) && any({"جوا", "بالغرفه", "الغرفه", "بالبيت", "مسكر", "انام"})) return "Burning coal or a generator inside a closed room can kill quietly, by a gas without a smell. Only outside or with open windows, and never while sleeping.";
    if (any({"زيت", "مقلي", "مقلايه"}) && any({"حريقه", "ولع", "ولعت", "نار", "بيحترق", "احترق"})) return "Never pour water on burning oil. Turn off the gas and cover the pan with a lid.";
    return "";
}

// ---------- is it him? ----------
// He says so, or somebody else says so. The rest is a feeling, from how the letters run.
static int says_other(const string & t) { // 2 a child, 1 somebody else, -1 it is him again
    if (says(t, {"انا هو", "انا مش حدا ثاني", "هاد انا", "هاي انا", "انا حبيبك", "ولك انا", "رجعتلك انا", "انا نفسه", "مش حدا غيري"})) return -1;
    if (says(t, {"انا بنته", "انا ابنه", "بابا بالشغل", "تلفون بابا", "تلفون ابوي", "تلفون البابا", "انا عمري 5", "انا عمري 6", "انا عمري 7", "انا عمري 8", "انا عمري 9", "انا عمري 10", "انا عمري 11", "انا عمري 12", "عمري سبع سنين", "عمري ست سنين", "عمري ثمن سنين", "عمري خمس سنين", "عمري تسع سنين", "عمري عشر سنين", "انا بالصف الاول", "انا بالصف الثاني", "انا بالصف الثالث", "انا بالصف الرابع", "انا صغيره", "انا ولد صغير", "انا بنت صغيره", "انا طفل", "انا طفله"})) return 2;
    if (says(t, {"انا مش هو", "مش صاحب التلفون", "صاحب التلفون مش", "انا اخوه", "انا اخته", "انا امه", "انا ابوه", "انا مرته", "انا زوجته", "انا صاحبه", "انا ابن عمه", "انا خطيبته", "تلفون اخوي", "تلفون صاحبي", "تلفون جوزي", "تلفون زوجي", "هاد مش تلفوني", "لقيت التلفون", "لقيت هالتلفون"})) return 1;
    return 0;
}
struct letters { // three letters at a time, spelling included: the hand of whoever types
    std::map<string, int> n; long long all = 0;
    static vector<string> cut_(const string & t) { auto v = decode(" " + t + " "); vector<string> o; for (size_t i = 0; i + 2 < v.size(); ++i) o.push_back(encode({v[i], v[i + 1], v[i + 2]})); return o; }
    void add(const string & t) { for (auto & x : cut_(t)) { ++n[x]; ++all; } }
    double fit(const string & t) const { double s = 0; int k = 0; for (auto & x : cut_(t)) { auto f = n.find(x); s += std::log((f == n.end() ? 0.2 : f->second + 0.2) / ((double) all + 3000)); ++k; } return k ? s / k : 0; }
};
