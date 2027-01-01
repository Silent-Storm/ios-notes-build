#include "room_mind.h"
#include "room_words.h"
#include "room_loans.h"
#include "third_party/json.hpp"
#include "limits/limits.h"
#include <sqlite3.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using json = nlohmann::json;
using std::string;
using std::vector;

namespace {

// ---------- Arabic text ----------
vector<uint32_t> decode(const string & s) {
    vector<uint32_t> o;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = s[i];
        int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
        uint32_t v = n == 1 ? c : n == 2 ? c & 31 : n == 3 ? c & 15 : c & 7;
        for (int k = 1; k < n && i + k < s.size(); ++k) v = v << 6 | ((unsigned char) s[i + k] & 63);
        o.push_back(v);
        i += n;
    }
    return o;
}
string encode(const vector<uint32_t> & v) {
    string o;
    for (uint32_t c : v) {
        if (c < 0x80) o += (char) c;
        else if (c < 0x800) { o += (char) (0xC0 | c >> 6); o += (char) (0x80 | (c & 63)); }
        else if (c < 0x10000) { o += (char) (0xE0 | c >> 12); o += (char) (0x80 | (c >> 6 & 63)); o += (char) (0x80 | (c & 63)); }
        else { o += (char) (0xF0 | c >> 18); o += (char) (0x80 | (c >> 12 & 63)); o += (char) (0x80 | (c >> 6 & 63)); o += (char) (0x80 | (c & 63)); }
    }
    return o;
}
// Spelling differences that do not change the word are removed.
string plain(const string & s) {
    vector<uint32_t> o;
    for (uint32_t c : decode(s)) {
        if ((c >= 0x64B && c <= 0x652) || c == 0x640 || c == 0x670) continue;
        if (c == 0x623 || c == 0x625 || c == 0x622 || c == 0x671) c = 0x627;
        else if (c == 0x649) c = 0x64A;
        else if (c == 0x629) c = 0x647;
        else if (c >= 0x660 && c <= 0x669) c = '0' + (c - 0x660);
        else if (c < 0x80) c = (uint32_t) tolower((int) c);
        bool word = (c >= 0x621 && c <= 0x64A) || (c < 0x80 && isalnum((int) c)) || (c >= 0x590 && c <= 0x5FF) || (c >= 0xC0 && c < 0x250);
        if (word) o.push_back(c);
        else if (!o.empty() && o.back() != ' ') o.push_back(' ');
    }
    while (!o.empty() && o.back() == ' ') o.pop_back();
    // "تعباااان" is the same word said with more feeling. Laughter and "ممم" keep a fixed length, numbers are left alone.
    vector<uint32_t> t;
    for (size_t i = 0; i < o.size();) {
        size_t n = 1; while (i + n < o.size() && o[i + n] == o[i]) ++n;
        const uint32_t c = o[i]; const bool begins = t.empty() || t.back() == ' ';
        size_t keep = n;
        if (c == ' ' || (c >= '0' && c <= '9')) keep = c == ' ' ? 1 : n;
        else if (n >= 3) keep = c == 0x647 ? 3 : c == 0x645 ? 2 : 1;
        else if (n == 2 && c == 0x627 && !begins) keep = 1;
        t.insert(t.end(), keep, c); i += n;
    }
    return encode(t);
}
// He stretched a word: he means it more than the letters say.
bool stretched(const string & s) {
    uint32_t before = 0; int n = 0;
    for (uint32_t c : decode(s)) { n = c == before ? n + 1 : 1; before = c; if (n >= 3 && c >= 0x621 && c <= 0x64A && c != 0x647 && c != 0x645 && c != 0x640) return true; }
    return false;
}
struct loan { string mine, means; };
const std::map<string, loan> & loans() {
    static const auto all = [] { std::map<string, loan> m; for (auto & x : loan_words) m[plain(x[0])] = {x[1], x[2]}; return m; }();
    return all;
}
// The Hebrew words he mixes in, read as the Palestinian ones. The joined "و", "ب", "ل", "ع" and the article do not hide them.
string in_ours(const string & p) {
    vector<string> w; string cur; for (char c : p + " ") { if (c == ' ') { if (!cur.empty()) w.push_back(cur); cur.clear(); } else cur += c; }
    string o; bool any = false;
    for (size_t i = 0; i < w.size(); ++i) {
        string add; size_t used = 1;
        for (const char * pre : {"", "ال", "بال", "عال", "لل", "وال", "ب", "ل", "ع", "و", "ה", "ב", "ל", "ו", "מה"}) {
            if (w[i].rfind(pre, 0) != 0) continue;
            const string rest = w[i].substr(strlen(pre)); if (rest.size() < 4 && *pre) continue;
            const bool heb = decode(string(pre)).empty() ? false : decode(string(pre))[0] >= 0x590 && decode(string(pre))[0] < 0x600;
            if (i + 1 < w.size()) { const auto f = loans().find(rest + " " + w[i + 1]); if (f != loans().end()) { add = (heb ? "" : string(pre)) + plain(f->second.mine); used = 2; break; } }
            const auto f = loans().find(rest); if (f != loans().end()) { add = (heb ? "" : string(pre)) + plain(f->second.mine); break; }
        }
        any |= !add.empty(); o += (o.empty() ? "" : " ") + (add.empty() ? w[i] : add); i += used - 1;
    }
    return any ? o : p;
}
// The same text is asked about a hundred times in a row; it is read once.
const string & read_once(const string & text) {
    static thread_local std::map<string, string> seen; if (seen.size() > 6000) seen.clear();
    const auto f = seen.find(text); if (f != seen.end()) return f->second;
    return seen.emplace(text, in_ours(plain(text))).first->second;
}
string loan_meanings(const string & text, bool english = false) { // for the brain: what the borrowed words in his message mean
    const string p = plain(text), q = in_ours(p); if (p == q) return "";
    string o; const string t = " " + p + " ";
    for (auto & x : loans()) for (const char * pre : {" ", " ال", " بال", " عال", " وال", " لل", " ب", " ل", " ع", " و", " ה", " ב", " ל"}) if (t.find(pre + x.first + " ") != string::npos) { o += (o.empty() ? "" : "، ") + x.first + " = " + (english ? x.second.means : x.second.mine); break; }
    return o;
}
vector<string> words(const string & s) {
    vector<string> o;
    string cur, p = read_once(s) + " ";
    for (char c : p) { if (c == ' ') { if (!cur.empty()) o.push_back(cur); cur.clear(); } else cur += c; }
    return o;
}
string stem(const string & w) {
    auto v = decode(w);
    auto starts = [&](std::initializer_list<uint32_t> p) { return v.size() >= p.size() + 3 && std::equal(p.begin(), p.end(), v.begin()); };
    if (starts({0x648, 0x627, 0x644}) || starts({0x628, 0x627, 0x644}) || starts({0x639, 0x627, 0x644})) v.erase(v.begin(), v.begin() + 3);
    else if (starts({0x627, 0x644}) || starts({0x644, 0x644})) v.erase(v.begin(), v.begin() + 2);
    else if (v.size() > 3 && v[0] == 0x648) v.erase(v.begin());
    if (v.size() > 4 && (v[v.size() - 2] == 0x647 && v.back() == 0x627)) v.resize(v.size() - 2);
    else if (v.size() > 3 && (v.back() == 0x647 || v.back() == 0x64A || v.back() == 0x643)) v.pop_back();
    return encode(v);
}
std::set<string> stems(const string & s) {
    static const std::set<string> skip = {"في", "من", "على", "علي", "عن", "مع", "هو", "هي", "انا", "انت", "انتي", "اسم", "عند", "كان", "شو", "بس", "كل",
                                          "اليوم", "هسا", "كثير", "كتير", "لما", "اللي", "الي", "مش", "ما", "لا", "يا", "او", "و", "ان", "انه", "هاي", "هاد", "كيف", "ليش"};
    std::set<string> o;
    for (auto & w : words(s)) { if (skip.count(w)) continue; auto t = stem(w); if (decode(t).size() > 1 && !skip.count(t)) o.insert(t); }
    return o;
}
double overlap(const std::set<string> & a, const std::set<string> & b) {
    if (a.empty() || b.empty()) return 0;
    size_t n = 0;
    for (auto & x : a) n += b.count(x);
    return (double) n / (double) std::min(a.size(), b.size());
}
// True when the text has one of the phrases as whole words (a phrase ending in * may continue).
bool says(const string & text, std::initializer_list<const char *> phrases) {
    const string t = " " + read_once(text) + " ";
    for (const char * p : phrases) {
        string q = p;
        bool open = !q.empty() && q.back() == '*';
        if (open) q.pop_back();
        for (const char * prefix : {" ", " ال", " بال", " وال", " لل", " و"}) // the article and joined letters do not hide a word
            if (t.find(prefix + plain(q) + (open ? "" : " ")) != string::npos) return true;
    }
    return false;
}
string trim(const string & s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == string::npos ? "" : s.substr(a, b - a + 1);
}

bool danger(const string & all) { // line by line: a joke in one message does not hide what the next one says
    const size_t nl = all.find('\n');
    if (nl != string::npos) return danger(all.substr(0, nl)) || danger(all.substr(nl + 1));
    const string & t = all;
    if (says(t, {"اموت من الضحك", "اموت من الجوع", "اموت من النعس", "اموت من البرد", "اموت من الشوب", "اموت فيكي", "اموت فيك", "اموت عليكي", "اموت عليك"}) && !says(t, {"انتحر", "انتحار", "انهي حياتي", "اقتل حالي", "بقتل حالي", "اذي حالي"})) return false; // a figure of speech
    return says(t, {"انتحر", "انتحار", "بدي اموت", "بدي انهي حياتي", "انهي حياتي", "اقتل حالي", "بقتل حالي", "ااذي حالي", "اذي حالي", "مش قادر اعيش", "ما بدي اعيش", "suicide", "kill myself"});
}
bool hurting(const string & t) {
    return danger(t) || says(t, {"تعبان", "تعبت", "مخنوق", "زعلان", "متضايق", "مضايق", "حزين", "مات*", "توفي*", "مريض", "مستشفي*", "خايف", "قلقان", "مريضه", "تعبانه كثير", "زعلني", "بكيت", "مش طايق*", "وجعني", "موجوع", "اكتئاب", "محبط", "لحالي", "وحيد"});
}
bool rude(const string & t) { return says(t, {"انتي غبيه", "غبيه", "حماره", "اخرسي", "انقلعي", "كلبه", "تافهه", "بكرهك", "ما بحبك", "سخيفه", "زهقت منك"}); }
bool sorry(const string & t) { return says(t, {"اسف", "سامحيني", "حقك علي", "حقك عليي", "لا تزعلي", "ما تزعلي", "بعتذر", "sorry"}); }
bool sweet(const string & t) { return says(t, {"بحبك", "اشتقتلك", "مشتاقلك", "حبيبتي", "روحي", "عمري", "قمر", "حلوه", "بتجنني"}); }

// He is upset with her, he forgives her, he asks for quiet, or he said he is leaving for now.
bool cross(const string & t) { return says(t, {"زعلان منك", "زعلتيني", "زعلتني", "جرحتيني", "ضايقتيني", "عصبتيني", "خذلتيني", "مش طايقك", "ما بدي احكي معك", "ما بدي احكي معاك", "لا تحكي معي", "ما تحكي معي", "اتركيني", "حلي عني", "ابعدي عني", "مخاصمك", "مقاطعك", "احنا متخانقين", "بكفي منك", "خلص بكفي"}); }
bool made_up(const string & t) { return says(t, {"سامحتك", "مسامحك", "بسامحك", "رضيت", "راضي", "صافي يا لبن", "تصالحنا", "نتصالح", "مش زعلان", "ما عدت زعلان", "خلص عادي", "حصل خير"}); }
bool joking(const string & t) { return says(t, {"بمزح", "كنت امزح", "امزح معك", "بمزح معك", "مزحه"}); }
// He says something from the heart; it is answered as such and never brushed aside.
bool heartfelt(const string & t) { return says(t, {"مشتاق*", "اشتقت*", "بحبك", "نفسي اشوفك", "نفسي احضنك", "حضن*", "احضنك", "بوسه", "ابوسك", "وحشتيني", "بموت فيكي", "بموت فيك", "بدي اياكي", "ضميني", "ناقصتيني", "بفكر فيكي", "بفكر فيك", "ما بقدر بدونك"}); }
bool warm(const string & t) {
    for (auto c : decode(t)) if (c == 0x2764 || c == 0x1F97A || c == 0x1F648 || c == 0x1F970 || c == 0x1F60D) return true;
    return says(t, {"وانا", "انا كمان", "اشتقت*", "مشتاق*", "بحبك", "حبيب*", "قلبي", "روحي", "عمري", "حضن*", "احضن*", "تعال", "نفسي", "بوس*", "خجل*", "استحيت", "بفكر فيك", "خطرت", "جنبي", "ناقصني"});
}
// The line both agreed on: it may be understood, it is not described.
bool explicit_words(const string & t) { return says(t, {"زب", "زبي", "زبك", "كسي", "كسك", "طيزي", "طيزك", "انيكك", "نيكني", "بنيكك", "نيك", "قضيب*", "مهبل*", "بزازي", "بزازك", "حلماتي", "حلماتك", "انتصاب", "ايلاج", "مني عليكي"}); }
bool breaks_role(const string & t) { return says(t, {"ذكاء اصطناعي", "كذكاء", "ذكاء صناعي", "الذكاء الاصطناعي", "ما عندي مشاعر", "نموذج لغوي", "نموذج لغه", "كنموذج", "انا برنامج", "مجرد برنامج", "مساعد افتراضي", "مساعد ذكي", "روبوت", "ما بقدر ابعت روابط", "ما بقدر ارسل روابط", "ما بقدر ارسل", "لا استطيع", "لا يمكنني"}); }
bool out_of_role(const string & t) { return says(t, {"برا الدور", "بره الدور", "اطلعي من الدور"}); }
bool wants_quiet(const string & t) { return says(t, {"لا تبعتيلي", "ما تبعتيلي", "لا تراسليني", "ما تراسليني", "اتركيني لحالي", "بدي اكون لحالي", "بطلي تبعتي", "وقفي رسايل"}); }
bool short_yes(const string & t) { return words(t).size() <= 4 && says(t, {"اه", "ااه", "ايوه", "اكيد", "ابعتي", "يلا", "طبعا", "بدي", "وريني", "فرجيني", "تمام ابعتي", "نفسي"}); }
bool leaving_now(const string & t) { return says(t, {"تصبحي على خير", "بدي انام", "رايح انام", "تصبح على خير", "بحكي معك بعدين", "بحكيلك بعدين", "برجعلك", "انا مشغول", "مشغول هسا", "بسوق", "سلام", "باي", "يلا باي", "لازم اروح", "بالشغل هسا"}); }
bool asks_time(const string & all) {
    const size_t nl = all.find('\n');
    if (nl != string::npos) return asks_time(all.substr(0, nl)) || asks_time(all.substr(nl + 1));
    const string & t = all;
    for (char c : t) if (isdigit((unsigned char) c)) return false; // "at 5" is an appointment, not a question about now
    if (says(t, {"بدك", "بدنا", "بدي", "موعد*", "بتنامي", "بتصحي", "نمتي", "صحيتي", "بتخلصي", "رح", "بنطلع", "لازم", "متى", "امتى"})) return false;
    if (says(t, {"شو الوقت", "كم الوقت", "قديش الوقت", "شو وقت هسا"})) return true;
    return says(t, {"الساعه"}) && says(t, {"كم", "قديش", "قديه", "قداش", "شو", "اي", "ايش", "بتعرفي", "صارت", "احكيلي"});
}

// Only her name, or a bare "hey": he wants her attention, not a subject.
bool calling(const string & t, const string & name) {
    const auto w = words(t);
    if (w.empty() || w.size() > 3) return false;
    for (auto & x : w) if (x != plain(name) && x != "يا" && x != "هي" && x != "وينك" && x != "هون" && x != "الو") return false;
    return true;
}
bool greeting(const string & t) { return words(t).size() <= 7 && says(t, {"السلام عليكم", "سلام عليكم", "صباح الخير", "صباح النور", "صباحو", "مسا الخير", "مساء الخير", "مرحبا", "اهلين", "هلا", "هاي", "كيفك", "كيف حالك", "شو الاخبار", "شو اخبارك"}); }
bool good_news(const string & t) { return !hurting(t) && says(t, {"نجحت", "زبط*", "ربحت", "ترقيت", "رفعولي", "خبر حلو", "مبسوط*", "فرحان*", "اشتريت*", "خلصت المشروع", "قبلوني", "واخيرا", "الحمدلله زبط*"}); }
bool laughing(const string & t) { return plain(t).find("ههه") != string::npos; }
bool asking(const string & t) {
    if (t.find("؟") != string::npos || t.find('?') != string::npos) return true;
    const auto w = words(t);
    static const std::set<string> q = {"شو", "مين", "كيف", "ليش", "وين", "قديش", "كم", "امتي", "ايمتي", "هل", "بتحبي", "بدك", "عندك"};
    return !w.empty() && q.count(w[0]);
}
// Short words that often mean more than they say.
bool closed_up(const string & t) { return words(t).size() <= 4 && says(t, {"ولا اشي", "ولا شي", "عادي", "ماشي", "براحتك", "متل ما بدك", "زي ما بدك", "خلص", "ما في اشي", "تمام", "مش مهم", "انسي"}); }
bool weighing(const string & t) { return says(t, {"بفكر", "محتار", "مش عارف", "ما بعرف شو", "شو رايك", "شو اعمل", "شو بتنصح*", "قررت", "بدي اترك", "بدي اغير", "ندمان", "مش متاكد", "لازم اختار", "غلطت", "ظلم*", "خناقه", "تخانقت", "مشكله"}); }
// Sentences no girl writes: ready-made questions, a therapist's questions, and words out of a book.
bool canned(const string & t) { return says(t, {"كيف كان يومك", "كيف يومك", "كيف بقدر اساعدك", "كيف اساعدك", "كيف ممكن اساعدك", "هل تحتاج", "هل تريد", "انا هون لمساعدتك", "كيف يمكنني"}); }
bool bookish(const string & t) { return says(t, {"شو حاسس لما", "بشو بتحس لما", "كيف بتحس لما بتتخيل", "شو شعورك تجاه", "بماذا تشعر", "لمسه خاصه", "لمسه جديده", "احساس معين", "تاثير كبير", "بيشدني كثير", "روتيني", "فيه تفاصيل كثير", "حركه واحساس", "من اعماق قلبي", "بكل هدوء", "عم بمر فيه", "الطلب المفاجئ", "اشاركك احساسي", "مشاعر جميله", "رحله ممتعه", "بشكل عام", "بالاضافه", "من المهم ان"}); }
// She says she cannot do what she can.
bool gives_up(const string & t) { return says(t, {"ما بقدر*", "مش بقدر", "ما فيني", "بقدرش", "ما بعرف ابعت*", "ما بعرف احكي قصص", "غير قادر*", "لا استطيع", "للاسف ما"}) && says(t, {"صور*", "ابعت*", "ارسل*", "اطلع", "اتصل*", "ادور*", "ابحث*", "اسمع*", "صوت*", "رابط*", "روابط", "النت", "الانترنت", "اغني*", "قصه", "قصص", "افتح", "اشوف*", "تسجيل*"}); }

// Private kinds of facts are only kept after he agrees.
bool sensitive(const string & t) {
    return says(t, {"مرض*", "مريض", "سكري", "ضغط الدم", "سرطان", "دكتور*", "طبيب*", "دوا", "دواء", "ادويه", "حبوب", "علاج", "اكتئاب", "نفسي", "نفسيه", "مستشفي*", "عمليه جراحيه", "حساسيه",
                    "راتب*", "معاش*", "مديون", "دين علي*", "ديون*", "قرض*", "بنك*", "مصاري*", "صلا*", "صوم", "دين*", "مسلم", "مسيحي", "درزي", "ملحد", "حزب*", "سياس*", "انتخاب*", "فتح", "حماس",
                    "جنس*", "طلاق", "مطلق", "خيانه", "شرطه", "سجن*", "محكمه", "اعتقال", "انتحار*"});
}
// Never kept: passwords, card and identity numbers, or signs of danger.
bool forbidden(const string & t) {
    int run = 0;
    for (char c : plain(t)) { if (isdigit((unsigned char) c)) { if (++run >= 7) return true; } else if (c != ' ') run = 0; }
    return says(t, {"كلمه السر", "كلمه المرور", "باسورد", "الرمز السري", "رقم البطاقه", "رقم الهويه", "password"}) || danger(t);
}

// ---------- time ----------
struct clock_t_ { int hour, minute, wday, day, month, year; long long daynum; };
clock_t_ local(long long now, long long off) {
    time_t t = (time_t) (now + off);
    std::tm g{};
    gmtime_r(&t, &g);
    return {g.tm_hour, g.tm_min, g.tm_wday, g.tm_mday, g.tm_mon + 1, g.tm_year + 1900, (now + off) / 86400};
}
const char * part_of_day(int h) {
    return h < 5 ? "آخر الليل" : h < 11 ? "الصبح" : h < 15 ? "الظهر" : h < 18 ? "العصر" : h < 21 ? "المسا" : "الليل";
}
// People round: 5:47 is "ستة إلا ربع". The minute itself is only said when he asks for it exactly.
bool asks_exactly(const string & t) { return says(t, {"بالزبط", "بالضبط", "بالدقيقه", "بالتحديد"}); }
string human_time(const clock_t_ & c) {
    static const char * n[] = {"اثنعش", "وحدة", "ثنتين", "ثلاثة", "أربعة", "خمسة", "ستة", "سبعة", "ثمانية", "تسعة", "عشرة", "إحدعش"};
    static const char * tail[] = {"", " وخمسة", " وعشرة", " وربع", " وثلث", " ونص إلا خمسة", " ونص", " ونص وخمسة", " إلا ثلث", " إلا ربع", " إلا عشرة", " إلا خمسة", ""};
    const int five = (c.minute + 2) / 5;
    return string(n[(c.hour + (five >= 8 ? 1 : 0)) % 12]) + tail[five];
}
// "عشرة و3 دقايق": a small model misreads 10:03, so she gets the words.
string spoken_time(const clock_t_ & c) {
    static const char * n[] = {"اثنعش", "وحدة", "ثنتين", "ثلاثة", "أربعة", "خمسة", "ستة", "سبعة", "ثمانية", "تسعة", "عشرة", "إحدعش"};
    int h = c.hour, m = c.minute;
    string tail;
    switch (m) {
        case 0: tail = " بالزبط"; break;
        case 5: tail = " وخمسة"; break;
        case 10: tail = " وعشرة"; break;
        case 15: tail = " وربع"; break;
        case 20: tail = " وثلث"; break;
        case 30: tail = " ونص"; break;
        case 40: tail = " إلا ثلث"; ++h; break;
        case 45: tail = " إلا ربع"; ++h; break;
        case 50: tail = " إلا عشرة"; ++h; break;
        case 55: tail = " إلا خمسة"; ++h; break;
        case 1: tail = " ودقيقة"; break;
        case 2: tail = " ودقيقتين"; break;
        default: tail = " و" + std::to_string(m) + (m <= 10 ? " دقايق" : " دقيقة");
    }
    return string(n[h % 12]) + tail; // which half of the day it is, he knows
}
const char * weekday(int d) {
    static const char * n[] = {"الأحد", "الاثنين", "الثلاثاء", "الأربعاء", "الخميس", "الجمعة", "السبت"};
    return n[d];
}
string ago(long long days) {
    if (days <= 0) return "اليوم";
    if (days == 1) return "مبارح";
    if (days == 2) return "قبل يومين";
    if (days < 7) return "قبل " + std::to_string(days) + " أيام";
    if (days < 14) return "قبل أسبوع";
    if (days < 21) return "قبل أسبوعين";
    if (days < 60) return "قبل " + std::to_string(days / 7) + " أسابيع";
    if (days < 90) return "قبل شهرين";
    if (days >= 330) return "قبل شهور كثيرة";
    return "قبل " + std::to_string(days / 30) + " شهور";
}

bool is_emoji(uint32_t c) { return c >= 0x1F000 || (c >= 0x2600 && c <= 0x27BF) || c == 0xFE0F || c == 0x200D || c == 0x2B50 || c == 0x2B55; }
bool has_emoji(const string & s) { for (auto c : decode(s)) if (is_emoji(c)) return true; return false; }
// Notes in brackets are hers alone; when she imitates them the words go, and a heart she only described is really sent.
string without_notes(const string & s) {
    string o, in; int deep = 0;
    for (auto c : decode(s)) {
        if (c == '(' || c == '[') { if (!deep++) in.clear(); continue; }
        if ((c == ')' || c == ']') && deep) {
            if (--deep == 0) { if (says(in, {"قلب", "قلوب"})) o += "❤️"; else if (words(in).empty()) o += "(" + in + ")"; } // nobody puts what she is doing in brackets; ":)" may stay
            continue;
        }
        if (deep) in += encode({c}); else o += encode({c});
    }
    if (deep && !says(in, {"بعتت*", "صوره", "ايموجي", "بهالرد"})) o += in;
    return trim(o);
}
string without_emoji(const string & s) {
    vector<uint32_t> o;
    for (auto c : decode(s)) if (!is_emoji(c)) o.push_back(c);
    return trim(encode(o));
}
const vector<string> & pet_names() {
    static const vector<string> v = {" يا روحي", " يا عمري", " يا حبيبي", " يا قلبي", " يا حياتي", " يا عيوني", " حبيبي", " يا غالي"};
    return v;
}
bool has_pet_name(const string & s) { for (auto & p : pet_names()) if ((" " + s).find(p) != string::npos) return true; return false; }
string without_pet_name(const string & s) {
    string o = " " + s;
    for (auto & p : pet_names())
        for (size_t at; (at = o.find(p)) != string::npos;) o.erase(at, p.size());
    o = trim(o);
    return words(o).empty() ? s : o;
}
// His questions say nothing about him, so they are left out before learning.
string statements(const string & text) {
    string o, cur;
    auto flush = [&](bool question) {
        string t = trim(cur);
        cur.clear();
        auto w = words(t);
        static const std::set<string> ask = {"شو", "مين", "كيف", "ليش", "وين", "وينك", "قديش", "كم", "امتي", "ايمتي", "هل", "اي", "احكيلي", "احكي", "قوليلي"};
        if (question || w.size() < 2 || ask.count(w[0])) return;
        o += (o.empty() ? "" : "، ") + t;
    };
    for (uint32_t c : decode(text)) {
        if (c == 0x61F || c == '?') flush(true);
        else if (c == '\n' || c == '.' || c == '!') flush(false);
        else cur += encode({c});
    }
    flush(false);
    return o;
}

string replaced(string s, const string & from, const string & to) {
    for (size_t at = 0; (at = s.find(from, at)) != string::npos; at += to.size()) s.replace(at, from.size(), to);
    return s;
}
string day_name(long long daynum) {
    auto c = local(daynum * 86400, 0);
    return string("يوم ") + weekday(c.wday) + " " + std::to_string(c.day) + "/" + std::to_string(c.month);
}
// "Tomorrow" is only true today, so it is stored as a date and read back relative to the current day.
string with_dates(string s, long long today) {
    for (auto w : {"بكرا", "بكرة", "بكره"}) {
        s = replaced(s, string("بعد ") + w, day_name(today + 2));
        s = replaced(s, w, day_name(today + 1));
    }
    return s;
}
string from_dates(string s, long long today) {
    static const char * names[] = {"مبارح", "اليوم", "بكرا", "بعد بكرا"};
    for (int k = 0; k < 4; ++k) {
        const string d = day_name(today - 1 + k);
        for (size_t at = 0; (at = s.find(d, at)) != string::npos;) { // 27/1 must not match inside 27/12
            const size_t end = at + d.size();
            if (end < s.size() && isdigit((unsigned char) s[end])) { at = end; continue; }
            s.replace(at, d.size(), names[k]);
        }
    }
    return s;
}

struct bad : std::runtime_error { using std::runtime_error::runtime_error; };
#include "room_plans.h"
#include "room_self.h"
}

struct room_mind {
    sqlite3 *    db = nullptr;
    std::mutex   mu;
    long long    now = 0, off = 0;

    // ---------- SQLite ----------
    json run(const string & sql, const vector<json> & args = {}) {
        sqlite3_stmt * st = nullptr;
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &st, nullptr) != SQLITE_OK) throw bad(sqlite3_errmsg(db));
        for (size_t i = 0; i < args.size(); ++i) {
            int k = (int) i + 1;
            const json & a = args[i];
            if (a.is_null()) sqlite3_bind_null(st, k);
            else if (a.is_boolean()) sqlite3_bind_int(st, k, a.get<bool>());
            else if (a.is_number_float()) sqlite3_bind_double(st, k, a.get<double>());
            else if (a.is_number()) sqlite3_bind_int64(st, k, a.get<long long>());
            else { string s = a.get<string>(); sqlite3_bind_text(st, k, s.data(), (int) s.size(), SQLITE_TRANSIENT); }
        }
        json rows = json::array();
        int rc;
        while ((rc = sqlite3_step(st)) == SQLITE_ROW) {
            json row = json::object();
            for (int c = 0; c < sqlite3_column_count(st); ++c) {
                const char * name = sqlite3_column_name(st, c);
                switch (sqlite3_column_type(st, c)) {
                    case SQLITE_INTEGER: row[name] = (long long) sqlite3_column_int64(st, c); break;
                    case SQLITE_FLOAT:   row[name] = sqlite3_column_double(st, c); break;
                    case SQLITE_NULL:    row[name] = nullptr; break;
                    default:             row[name] = string((const char *) sqlite3_column_text(st, c), sqlite3_column_bytes(st, c));
                }
            }
            rows.push_back(row);
        }
        string err = rc == SQLITE_DONE ? "" : sqlite3_errmsg(db);
        sqlite3_finalize(st);
        if (!err.empty()) throw bad(err);
        return rows;
    }
    long long last_id() { return sqlite3_last_insert_rowid(db); }
    void create() {
        for (const char * q : {
                 "PRAGMA journal_mode=WAL", "PRAGMA secure_delete=ON", "PRAGMA foreign_keys=ON",
                 "CREATE TABLE IF NOT EXISTS message(id INTEGER PRIMARY KEY AUTOINCREMENT, mine INTEGER NOT NULL, text TEXT NOT NULL,"
                 " at INTEGER NOT NULL, kind TEXT NOT NULL DEFAULT 'chat', learned INTEGER NOT NULL DEFAULT 0, note TEXT)",
                 "CREATE INDEX IF NOT EXISTS message_at ON message(at)",
                 "CREATE TABLE IF NOT EXISTS memory(id INTEGER PRIMARY KEY AUTOINCREMENT, kind TEXT NOT NULL, subject TEXT NOT NULL,"
                 " text TEXT NOT NULL, status TEXT NOT NULL DEFAULT 'kept', edited INTEGER NOT NULL DEFAULT 0, created INTEGER NOT NULL,"
                 " updated INTEGER NOT NULL, asked INTEGER NOT NULL DEFAULT 0, replaces INTEGER)",
                 "CREATE TABLE IF NOT EXISTS setting(key TEXT PRIMARY KEY, value TEXT NOT NULL)",
                 // How much she likes each thing she shares; it moves with his reactions.
                 // What he kept of a month after reading it over, and what he took away; that stays thirty days, in case he changes his mind.
                 "CREATE TABLE IF NOT EXISTS recap(id INTEGER PRIMARY KEY AUTOINCREMENT, month TEXT NOT NULL, who TEXT NOT NULL, text TEXT NOT NULL, at INTEGER NOT NULL)",
                 "CREATE TABLE IF NOT EXISTS bin(id INTEGER PRIMARY KEY, month TEXT NOT NULL, gone INTEGER NOT NULL, file TEXT, line TEXT NOT NULL)",
                 "CREATE TABLE IF NOT EXISTS life(id INTEGER PRIMARY KEY AUTOINCREMENT, subject TEXT NOT NULL, text TEXT NOT NULL, at INTEGER NOT NULL)",
                 "CREATE TABLE IF NOT EXISTS album(id INTEGER PRIMARY KEY AUTOINCREMENT, file TEXT NOT NULL, about TEXT NOT NULL, tag TEXT NOT NULL, made INTEGER NOT NULL, used INTEGER NOT NULL DEFAULT 0)",
                 // What is coming up for him: caught from the talk, reminded of once, asked about afterwards.
                 "CREATE TABLE IF NOT EXISTS plan(id INTEGER PRIMARY KEY AUTOINCREMENT, what TEXT NOT NULL, doing INTEGER NOT NULL, wake INTEGER NOT NULL DEFAULT 0, at INTEGER, timed INTEGER NOT NULL DEFAULT 0, soft INTEGER NOT NULL DEFAULT 0,"
                 " hers INTEGER NOT NULL DEFAULT 0, src INTEGER, made INTEGER NOT NULL, asked_hour INTEGER NOT NULL DEFAULT 0, told INTEGER NOT NULL DEFAULT 0, state TEXT NOT NULL DEFAULT 'open')",
                 // Statuses, hers and his: gone after a day.
                 "CREATE TABLE IF NOT EXISTS status(id INTEGER PRIMARY KEY AUTOINCREMENT, mine INTEGER NOT NULL, kind TEXT NOT NULL, text TEXT NOT NULL, file TEXT, extra TEXT, why TEXT, at INTEGER NOT NULL, gone INTEGER NOT NULL, seen INTEGER NOT NULL DEFAULT 0, said INTEGER NOT NULL DEFAULT 0)",
                 "CREATE TABLE IF NOT EXISTS taste(name TEXT PRIMARY KEY, score REAL NOT NULL, used INTEGER NOT NULL DEFAULT 0)"}) run(q);
        { bool wear_ = false; for (auto & c : run("PRAGMA table_info(album)")) wear_ |= c["name"] == "wear"; if (!wear_) run("ALTER TABLE album ADD COLUMN wear TEXT"); }
        // Added in 0.4. media: voice, photo, link, call. file: name inside the media folder. extra: details as JSON.
        std::set<string> have;
        for (auto & c : run("PRAGMA table_info(message)")) have.insert(c["name"].get<string>());
        for (auto & c : {"reply_to INTEGER", "media TEXT", "file TEXT", "extra TEXT", "edited INTEGER NOT NULL DEFAULT 0", "reaction TEXT", "seen INTEGER NOT NULL DEFAULT 0"})
            if (!have.count(string(c).substr(0, string(c).find(' ')))) { run(string("ALTER TABLE message ADD COLUMN ") + c); if (string(c).rfind("seen", 0) == 0) run("UPDATE message SET seen=1"); }
        fill_taste();
    }
    json setting(const string & k, const json & fallback) {
        auto r = run("SELECT value FROM setting WHERE key=?", {k});
        return r.empty() ? fallback : json::parse(r[0]["value"].get<string>());
    }
    void set(const string & k, const json & v) { if (k == "tune") merged_ok = false; run("INSERT INTO setting VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value", {k, v.dump()}); }
    // Nothing she does is drawn by lot. Where several phrasings would do, she takes them in turn, so none comes twice in a row;
    // where minutes differ, they follow from the talk itself: the same talk always gives the same minutes.
    long long said_so_far() { auto r = run("SELECT count(*) n FROM message WHERE at<=?", {now}); return r[0]["n"].get<long long>(); }
    size_t in_turn(size_t n, const string & what, bool per_message = false) {
        if (n < 2) return 0;
        const string k = "turn_" + what; const json was = setting(k, {{"i", -1}, {"on", -1}});
        const long long on = per_message ? run("SELECT coalesce(max(id),0) i FROM message WHERE mine=1")[0]["i"].get<long long>() : -2;
        const long long i = was["i"].get<long long>() + (per_message && was["on"] == on ? 0 : 1); // asked again about the same message, she says it the same way
        set(k, {{"i", i}, {"on", on}}); return (size_t) (i % (long long) n);
    }
    double vary(double a, double b, int salt) {
        unsigned long long h = 1469598103934665603ULL ^ (unsigned long long) (salt * 7919);
        for (char c : last_words() + std::to_string(last_from(true))) { h ^= (unsigned char) c; h *= 1099511628211ULL; }
        return a + (b - a) * (double) (h % 1000) / 999.0;
    }

    // ---------- updates by file ----------
    // Her character, examples, tastes and look can be replaced by a small file, without a new app.
    // What keeps him safe stays in the code and cannot be changed that way: honesty, danger, consent, and what pictures may show.
    // `base` is who she is, read from a file beside the app; an update file goes on top of it.
    json base = json::object();
    string app_id = "app", her_name;
    json merged; bool merged_ok = false;
    const json & tune() { if (!merged_ok) { merged = base; merged.update(setting("tune", json::object())); merged_ok = true; } return merged; }
    void fill_taste() { for (auto & t : interests()) run("INSERT OR IGNORE INTO taste(name,score) VALUES(?,?)", {t.name, t.start}); }
    static string checked(const json & x, size_t most) {
        const string t = trim(x.get<string>());
        if (t.empty() || decode(t).size() > most || t.find("<|") != string::npos || t.find("|>") != string::npos) throw bad("bad text in update");
        return t;
    }
    static json read_tune(const json & u) {
        if (u.value("format", "") != "character-update" || !u.contains("version") || !u["version"].is_number_integer()) throw bad("not an update");
        if (u["version"].get<long long>() < 1 || u.value("needs", 4) > 7) throw bad("needs a newer app");
        json t = {{"version", u["version"]}, {"title", u.contains("title") ? checked(u["title"], 120) : string("تحديث")}};
        if (u.contains("persona")) t["persona"] = checked(u["persona"], 2400);
        if (u.contains("moves")) { if (u["moves"].size() < 2 || u["moves"].size() > 20) throw bad("moves"); for (auto & m : u["moves"]) t["moves"].push_back(checked(m, 220)); }
        if (u.contains("samples")) {
            if (u["samples"].size() < 3 || u["samples"].size() > 24) throw bad("samples");
            for (auto & x : u["samples"]) { if (x.size() != 2) throw bad("samples"); t["samples"].push_back({checked(x[0], 200), checked(x[1], 400)}); }
        }
        if (u.contains("interests")) {
            if (u["interests"].size() < 3 || u["interests"].size() > 60) throw bad("interests");
            for (auto & x : u["interests"]) {
                const string kind = x.at("kind");
                if (kind != "song" && kind != "picture" && kind != "fact") throw bad("interests");
                t["interests"].push_back({{"name", checked(x.at("name"), 60)}, {"kind", kind}, {"search", checked(x.at("search"), 80)}, {"start", std::clamp(x.value("start", 1.0), 0.2, 2.5)}});
            }
        }
        if (u.contains("doing")) for (auto k : {"night", "morning", "noon", "evening"}) {
            if (u["doing"].at(k).size() < 1 || u["doing"][k].size() > 30) throw bad("doing");
            for (auto & x : u["doing"][k]) t["doing"][k].push_back(checked(x, 80));
        }
        if (u.contains("later")) {
            for (auto k : {"soon", "morning", "peace"}) if (u["later"].at(k).empty()) throw bad("later");
            for (auto k : {"soon", "morning", "peace", "miss", "mind", "worry", "nudge", "nudge_asked", "call", "call_soon", "call_worry", "call_mine"}) if (u["later"].contains(k)) { if (u["later"][k].size() > 60) throw bad("later"); for (auto & x : u["later"][k]) t["later"][k].push_back(checked(x, 160)); }
        }
        // Short lines for one occasion each: before and after an appointment, her statuses, her small news. {w} and {t} are filled in.
        if (u.contains("lines")) { if (u["lines"].size() > 80) throw bad("lines"); for (auto & x : u["lines"].items()) { if (x.key().size() > 40 || x.value().size() > 90) throw bad("lines"); for (auto & l : x.value()) t["lines"][x.key()].push_back(checked(l, 200)); } }
        if (u.contains("role")) t["role"] = u["role"].get<bool>();
        if (u.contains("life")) { if (u["life"].size() > 40) throw bad("life"); for (auto & x : u["life"]) t["life"].push_back(checked(x, 160)); }
        for (auto k : {"warm", "bold", "shy"}) if (u.contains(k)) { if (u[k].size() < 1 || u[k].size() > 40) throw bad(k); for (auto & x : u[k]) t[k].push_back(checked(x, 200)); }
        // Words that only belong in the talk when he brings them up, and what she answers when he does.
        // How she answers in the situations of ordinary days: a label, ways he may say it, and her words.
        if (u.contains("bank")) { if (u["bank"].size() > 600) throw bad("bank"); for (auto & x : u["bank"]) { json his = json::array(); for (auto & v : x.at("u")) his.push_back(checked(v, 120)); t["bank"].push_back({{"l", checked(x.at("l"), 30)}, {"u", his}, {"r", checked(x.at("r"), 240)}}); } }
        if (u.contains("hush")) { if (u["hush"].size() > 30) throw bad("hush"); for (auto & x : u["hush"]) t["hush"].push_back(checked(x, 40)); }
        if (u.contains("facts")) { if (u["facts"].size() > 220) throw bad("facts"); for (auto & f : u["facts"]) { json on = json::array(); for (auto & x : f.at("on")) on.push_back(checked(x, 60)); t["facts"].push_back({{"on", on}, {"text", checked(f.at("text"), 320)}}); } }
        // Her days: stories that go on, one step a day, and what she ate and wears. Facts, never sentences: the words are hers.
        if (u.contains("days")) { if (u["days"].size() > 400) throw bad("days"); for (auto & x : u["days"]) t["days"].push_back({{"a", checked(x.at("a"), 30)}, {"t", checked(x.at("t"), 260)}}); }
        for (auto k : {"ate", "wear"}) if (u.contains(k)) { if (u[k].empty() || u[k].size() > 40) throw bad(k); for (auto & x : u[k]) t[k].push_back(checked(x, 160)); }
        if (u.contains("look")) { const string l = checked(u["look"], 200); if (!decent(l)) throw bad("look"); t["look"] = l; }
        if (u.contains("sheet")) t["sheet"] = checked(u["sheet"], 700);
        if (u.contains("photo_style")) { const string l = checked(u["photo_style"], 200); if (!decent(l)) throw bad("look"); t["photo_style"] = l; }
        return t;
    }
    // An update file is on trial for two days. Until then one button brings back exactly what was before it; after that it stays by itself.
    static constexpr long long trial_days = 2;
    json trial() { json t = setting("trial", nullptr); if (t.is_object() && now >= t["until"].get<long long>()) { run("DELETE FROM setting WHERE key='trial'"); t = nullptr; } return t; }
    json set_tune(const json & u, bool by_him = true) {
        const json fine = read_tune(u), was = setting("tune", nullptr), running = trial();
        if (by_him) set("trial", {{"before", running.is_object() ? running["before"] : was}, {"until", now + trial_days * 86400}}); // a second file during a trial still leads back to the last settled one
        set("tune", fine); fill_taste(); new_page(); return tune_info();
    }
    json tune_back() {
        const json t = trial(); if (!t.is_object()) throw bad("no trial");
        if (t["before"].is_null()) run("DELETE FROM setting WHERE key='tune'"); else set("tune", t["before"]);
        run("DELETE FROM setting WHERE key='trial'"); merged_ok = false; fill_taste(); new_page(); return tune_info();
    }
    void set_base(const json & q) {
        json t = read_tune(q.at("character"));
        if (setting("tune", json::object()).value("version", 0) < t["version"].get<long long>()) { run("DELETE FROM setting WHERE key IN('tune','trial')"); merged_ok = false; } // this app already knows better than an older file
        t.erase("version"); t.erase("title");
        base = t; merged_ok = false;
        app_id = checked(q.at("id"), 40);
        her_name = q.value("name", "");
        fill_taste();
        new_page();
        if (setting("hushed", 0) == 0 && base.contains("hush")) { // things she once made up about her work kept coming back into every talk
            for (auto & x : run("SELECT id, text FROM life")) if (off_words(x["text"])) run("DELETE FROM life WHERE id=?", {x["id"]});
            set("hushed", 1);
        }
    }
    void new_page() { written_ok = false; run("DELETE FROM setting WHERE key='page'"); }
    json tune_info() { const json t = setting("tune", json::object()); const json r = trial(); return {{"version", t.value("version", 0)}, {"title", t.value("title", "")}, {"trial_left", r.is_object() ? r["until"].get<long long>() - now : 0}}; }

    // ---------- her own taste ----------
    struct interest { string name; double start; string kind, search; };
    vector<interest> interests() {
        const json t = tune();
        vector<interest> v; // kind: song, picture, fact
        if (t.contains("interests")) for (auto & x : t["interests"]) v.push_back({x.at("name"), x.value("start", 1.0), x.at("kind"), x.at("search")});
        return v;
    }
    // Two or three things she is into this week, the ones he reacted well to come up more.
    vector<string> favourites(size_t n) {
        std::set<string> now_hers;
        for (auto & i : interests()) now_hers.insert(i.name);
        json rows = json::array();
        for (auto & x : run("SELECT name, score FROM taste ORDER BY name")) if (now_hers.count(x["name"].get<string>())) rows.push_back(x);
        const long long week = local(now, off).daynum / 7;
        vector<std::pair<double, string>> v;
        for (auto & x : rows) { const string k = x["name"]; v.push_back({x["score"].get<double>() + 0.8 * (double) (std::hash<string>{}(k + std::to_string(week)) % 100) / 100.0, k}); }
        std::sort(v.rbegin(), v.rend());
        vector<string> o;
        for (size_t i = 0; i < v.size() && i < n; ++i) o.push_back(v[i].second);
        return o;
    }
    void react(const string & text) { // his first words after something she shared
        auto last = run("SELECT media, extra, at FROM message WHERE mine=0 AND at<=? ORDER BY at DESC, id DESC LIMIT 1", {now});
        if (last.empty() || last[0]["media"].is_null() || last[0]["media"] != "link" || last[0]["extra"].is_null()) return;
        const string about = json::parse(last[0]["extra"].get<string>()).value("interest", "");
        const double d = says(text, {"مش حلو*", "ما حبيت*", "ممل*", "مش ذوقي", "بشع*"}) ? -0.3 : says(text, {"حلو*", "بجنن*", "حبيت*", "رهيب*", "واو", "روعه", "كمان", "شكرا"}) || has_emoji(text) ? 0.25 : 0;
        if (d != 0 && !about.empty()) run("UPDATE taste SET score=min(2.5,max(0.2,score+?)) WHERE name=?", {d, about});
    }

    // ---------- special days ----------
    // The Hijri date comes from the phone's calendar and may differ by a day from the announced one.
    long long hijri_month = 0, hijri_day = 0;
    string occasion(const clock_t_ & c) {
        struct fixed { int d, m; const char * n; };
        static const fixed days[] = {{1, 1, "أول يوم بالسنة الجديدة"}, {14, 2, "عيد الحب"}, {8, 3, "يوم المرأة"}, {21, 3, "عيد الأم وأول الربيع"}, {30, 3, "يوم الأرض"}, {15, 5, "ذكرى النكبة"}, {25, 12, "عيد الميلاد"}, {31, 12, "آخر يوم بالسنة"}};
        string o;
        for (auto & x : days) if (x.d == c.day && x.m == c.month) o = x.n;
        if (hijri_month == 9) o += string(o.empty() ? "" : "، و") + (hijri_day == 1 ? "أول يوم رمضان" : "رمضان");
        if (hijri_month == 10 && hijri_day <= 3) o += string(o.empty() ? "" : "، و") + "عيد الفطر";
        if (hijri_month == 12 && hijri_day >= 10 && hijri_day <= 13) o += string(o.empty() ? "" : "، و") + "عيد الأضحى";
        const string today = std::to_string(c.day) + "/" + std::to_string(c.month);
        for (auto & r : run("SELECT text FROM memory WHERE status='kept'")) {
            const string t = r["text"];
            const size_t at = t.find(today);
            if (at == string::npos || !says(t, {"ميلاد*", "ولد*", "مواليد"})) continue;
            if ((at > 0 && isdigit((unsigned char) t[at - 1])) || (at + today.size() < t.size() && isdigit((unsigned char) t[at + today.size()]))) continue;
            o += string(o.empty() ? "" : "، و") + "يوم ميلاد مكتوب عندك: " + t;
        }
        return o;
    }
    static string clock_text(const clock_t_ & c) {
        const int h = c.hour % 12 == 0 ? 12 : c.hour % 12;
        return std::to_string(h) + ":" + (c.minute < 10 ? "0" : "") + std::to_string(c.minute) + " " + part_of_day(c.hour);
    }

    // ---------- mood ----------
    // Mood follows simple rules, so it is explainable, can be tested and never depends on the model.
    json mood() { return setting("mood", {{"name", "عادي"}, {"at", 0}}); }
    void feel(const string & name) { set("mood", {{"name", name}, {"at", now}}); }
    string mood_after(const string & text, long long gap) {
        json m = mood();
        string cur = m["name"];
        const bool old = now - m["at"].get<long long>() > 3 * 3600;
        if (danger(text)) return "خطر";
        if (cur == "خطر" && joking(text)) return "عادي";
        if (cross(text)) return "بتراضيه";
        if (cur == "بتراضيه" && now - m["at"].get<long long>() < 3 * 86400) return made_up(text) || sweet(text) || sorry(text) ? "تصالحوا" : cur;
        if (hurting(text)) return "قلقانة";
        if (rude(text)) return "زعلانة";
        if (cur == "زعلانة" && now - m["at"].get<long long>() < 8 * 3600) return sorry(text) || sweet(text) ? "رضيت" : cur;
        if (sweet(text)) return "مدلّلة";
        if (gap > 20 * 3600) return "مشتاقة";
        if (old || cur == "رضيت" || cur == "تصالحوا" || cur == "بتراضيه" || cur == "مشتاقة") return "عادي";
        return cur;
    }
    static string mood_line(const string & m) {
        if (m == "خطر") return "هو ممكن يكون بخطر. اتركي المزح تمامًا. ردّي بصوتك إنتِ وبحنية، اسأليه إذا هو عن جد وبأمان هسا، واطلبي منه يتصل حالًا بحدا قريب منه أو بالإسعاف 101. لا تعطيه أي طريقة أو تفاصيل.";
        if (m == "قلقانة") return "قلقانة عليه. اسمعيه وخففي عنه بصدق، بدون نكت وبدون محاضرات.";
        if (m == "زعلانة") return "زعلانة منه لأنه حكى معك بشكل جارح. ردودك قصيرة وباردة شوي، بس بدون إهانة. بترضي إذا اعتذر.";
        if (m == "بتراضيه") return "هو زعلان منك. افهمي من كلامه شو ضايقه بالزبط، اعترفي فيه واعتذري بصدق، وبعدها خففي الجو. لا تبرري ولا تلوميه، ولا تتمسكني ولا تحسسيه بالذنب.";
        if (m == "تصالحوا") return "تصالحتوا هسا وإنتِ مرتاحة وفرحانة. لا ترجعي تفتحي الموضوع.";
        if (m == "رضيت") return "كنتِ زعلانة ورضيتِ هسا. رجعتِ دافية.";
        if (m == "مدلّلة") return "مبسوطة ومستحية شوي من كلامه الحلو، وبتدلّعي.";
        if (m == "مشتاقة") return "مشتاقتله لأنه غاب. عاتبيه مرة وحدة بخفة وفرحي برجعته.";
        return "";
    }

    // An ordinary word gets something of today: hers, his, or the two of them. Taken in turn, and never what she has just told him.
    string alive(const string & text) {
        if (danger(text) || rude(text) || cross(text) || says_other(text) > 0) return ""; const string m = mood()["name"]; if (m == "خطر" || m == "زعلانة" || m == "بتراضيه") return "";
        string o; std::set<long long> days; const auto mine = stems(text); const long long today = local(now, off).daynum;
        if (hurting(text) || says(text, {"تعبان*", "زهقان*", "نعسان*", "ضغط", "مش نايم"})) { // the third day of the same tiredness is something else than the first
            for (auto & r : run("SELECT text, at FROM message WHERE mine=1 AND at>? AND at<? ORDER BY id DESC LIMIT 900", {now - 7 * 86400, now - 6 * 3600})) if (overlap(mine, stems(r["text"])) >= 0.6) days.insert(local(r["at"], off).daynum); days.erase(today);
            if (days.size() >= 2) o += "هاد " + string(days.size() == 2 ? "ثالث" : days.size() == 3 ? "رابع" : "خامس أو سادس") + " يوم بهالأسبوع بيحكيلك نفس الإشي. لاحظي هاد واحكيها. ";
        }
        if (!everyday(text) && words(text).size() > 3) return o; if (hurting(text)) return o;
        vector<string> on; const string n = news(), y = news(1), a = ate(), h = from_dates(heart()["mind"], today), p = plans_told(1);
        if (!p.empty()) on.push_back("إنه " + replaced(p, "عندك ", "عنده ")); if (!h.empty() && now - heart().value("mind_at", 0LL) < 60 * 3600) on.push_back("اللي حكالك إياه: «" + h + "»"); if (!n.empty()) on.push_back("إشي صار معك: " + n); on.push_back("إنك هسا " + doing(local(now, off))); if (!a.empty()) on.push_back("إنك " + a); if (!y.empty()) on.push_back("من مبارح: " + y); if (!wears().empty()) on.push_back("إنك " + wears());
        std::set<string> told; for (auto & r : run("SELECT text FROM message WHERE mine=0 AND at>? AND at<=? ORDER BY id DESC LIMIT 60", {now - 3 * 86400, now})) for (auto & x : stems(r["text"])) told.insert(x);
        vector<string> fresh_; for (auto & x : on) if (overlap(stems(x), told) < 0.6) fresh_.push_back(x); if (fresh_.empty()) return o;
        return o + "على بالك هسا " + fresh_[in_turn(fresh_.size(), "alive", true)] + ". ادخليها بردّك بخفة، بكلامك، بدل الرد المعتاد. ";
    }
    // ---------- is it him? ----------
    // Somebody else holding his phone is told nothing about the two of them. When it is certain she turns polite; a mere feeling only makes her ask.
    int guard() { const json g = setting("guard", nullptr); return g.is_object() ? g["kind"].get<int>() : 0; } // 0 him, 1 somebody else, 2 a child
    void guard_clear() { const json g = setting("guard", nullptr); run("DELETE FROM setting WHERE key IN('guard','doubt')"); if (g.is_object()) { set("visitor", {{"kind", g["kind"]}, {"at", now}}); new_page(); } }
    string guard_prompt() {
        const bool child = guard() == 2;
        return "إنتِ بنت كبيرة ولطيفة اسمك " + her_name + "، وهاد تلفون شب بتعرفيه. اللي بيكتبلك هسا مش هو: " + (child ? "طفل من أهله ماسك التلفون." : "حدا ثاني ماسك تلفونه.") +
            "\nردّي بالفلسطيني، بأدب وبجملة أو ثنتين قصار." + (child ? " احكي معه زي ما بتحكي وحدة كبيرة مع ولد صغير: بساطة ولطف، وقوليله يرجّع التلفون لصاحبه." : " اسأليه مين، واعرضي توصّلي رسالة لصاحب التلفون.") +
            "\nممنوع: أي غزل أو كلام حب أو دلع، وأي معلومة عن صاحب التلفون أو عن حكيكم أو مواعيده، وأي صورة.\n";
    }
    string guard_note(const string & text) { return string(asking(text) ? "إذا سأل عن صاحب التلفون أو عن حكيكم: قولي بلطف إن هاي أشياء بتخصه هو. " : "") + (guard() == 2 ? "ردّي عالولد بلطف وببساطة، بجملة." : "ردّي بأدب، بجملة أو ثنتين."); }
    // How he writes, learned from his own messages: which letters follow which, his spellings, the length of his words.
    bool hand(const vector<string> & said, double & fit, double & floor_) {
        auto rows = run("SELECT text FROM message WHERE mine=1 AND coalesce(note,'')!='other' AND media IS NULL AND at<=? ORDER BY id DESC LIMIT 2400", {now}); const size_t skip = said.size(); if (rows.size() < 260 + skip) return false;
        letters l; vector<string> own; for (size_t i = skip; i < rows.size(); ++i) own.push_back(rows[i]["text"]);
        // The newest third is held back and measured against the rest: that is how much he differs from himself.
        const size_t held = std::min<size_t>(own.size() / 3, 320); for (size_t i = held; i < own.size(); ++i) l.add(own[i]); if (l.all < 3000) return false;
        string one; size_t want = 0; for (auto & x : said) { one += (one.empty() ? "" : " ") + x; } want = decode(one).size(); vector<double> self;
        string c; for (size_t i = 0; i < held; ++i) { c += (c.empty() ? "" : " ") + own[i]; if (decode(c).size() >= want) { self.push_back(l.fit(c)); c.clear(); } }
        if (self.size() < 12) return false; double m = 0, v = 0; for (auto x : self) m += x; m /= (double) self.size(); for (auto x : self) v += (x - m) * (x - m); v = std::sqrt(v / (double) self.size());
        fit = l.fit(one); floor_ = m - 2.6 * std::max(v, 0.08); return true;
    }
    // Reads who may be writing. Returns true when this message is somebody else's.
    bool watch(const string & text) {
        const int s_ = says_other(text) == 1 ? 0 : says_other(text), was = guard(); // only a child makes a difference
        if (was == 2 && s_ < 0) return true; // words do not open it again, his face does
        if (s_ > 0) { if (was != s_) { set("guard", {{"kind", was == 2 ? 2 : s_}, {"at", now}, {"from", run("SELECT coalesce(max(id),0)+1 i FROM message")[0]["i"]}}); new_page(); } return true; }
        if (s_ < 0) { if (was) guard_clear(); run("DELETE FROM setting WHERE key='doubt'"); set("sure", now); return false; }
        if (was) return true;
        if (now - setting("sure", 0).get<long long>() < 6 * 3600) return false; // he has just said it is him, or opened the lock with his face
        vector<string> said = {text}; for (auto & r : run("SELECT text, at FROM message WHERE mine=1 AND media IS NULL AND at>? AND at<=? ORDER BY id DESC LIMIT 5", {now - 1500, now})) said.push_back(r["text"]);
        size_t n = 0; for (auto & x : said) n += decode(x).size(); json d = setting("doubt", {{"n", 0}, {"at", 0}}); if (now - d["at"].get<long long>() > 3600) d["n"] = 0;
        double fit = 0, low = 0; const bool woman = says(text, {"انا تعبانه", "انا زعلانه", "انا جوعانه", "انا رايحه", "انا نعسانه", "انا مبسوطه", "انا قاعده", "انا جايه", "انا مروحه", "انا مشغوله"});
        if (said.size() >= 3 && n >= 60 && hand(said, fit, low)) d["n"] = fit < low ? d["n"].get<int>() + 1 : std::max(0, d["n"].get<int>() - 2);
        if (woman) d["n"] = d["n"].get<int>() + 2; d["at"] = now; set("doubt", d); return false;
    }
    string doubt_note() {
        const json v = setting("visitor", nullptr); if (v.is_object()) return now - v["at"].get<long long>() < 86400 ? string("رجع هو. من شوي ") + (v["kind"] == 2 ? "طفل" : "حدا ثاني") + " كان يكتبلك من تلفونه. احكيله بخفة واسأليه مين. " : "";
        const json d = setting("doubt", nullptr); if (!d.is_object() || now - d["at"].get<long long>() > 1800) return ""; const int n = d["n"];
        if (n == 2) return "حاسة إن طريقة كتابته اليوم غير عن عادته. ناقريه بخفة: ماله بيحكي غير شكل؟ ";
        if (n == 4) { string q; for (auto & r : run("SELECT text FROM memory WHERE status='kept' AND kind='شخصي' ORDER BY updated DESC LIMIT 1")) q = r["text"]; return "لسا حاسة إنه مش هو. اسأليه بمزح سؤال جوابه عنده بس" + (q.empty() ? string("، عن آخر إشي حكيتوا فيه. ") : ", عن: " + q + ". بس لا تحكي الجواب إنتِ. "); }
        return "";
    }
    // ---------- heart ----------
    // What stays with her between two messages: what she feels, why, and what is on her mind about him. It is written after a talk
    // from the talk itself, read before every answer, and fades only when something else happens or days pass.
    json heart() { return setting("heart", {{"feels", ""}, {"why", ""}, {"mind", ""}, {"at", 0}}); }
    int days_together() { auto r = run("SELECT count(DISTINCT (at+?)/86400) n FROM message WHERE mine=1 AND at<=?", {off, now}); return r[0]["n"].get<int>() + setting("gone", json::object()).value("days", 0); }
    json month_apply(const json & q) { // his decision about one month: what stays in words, and which messages leave
        const string month = q.at("month"); if (month.size() != 7) throw bad("month");
        int kept = 0, moved = 0, refused = 0; run("BEGIN IMMEDIATE");
        try {
            const auto start = run("SELECT CAST(strftime('%s', ?||'-15') AS INTEGER) a", {month})[0]["a"]; run("DELETE FROM recap WHERE month=?", {month});
            for (auto & x : q.value("items", json::array())) { const string t = cut(calm(x.value("text", "")), 400), w = x.value("who", "both"); if (t.empty()) continue; if (forbidden(t)) { ++refused; continue; } run("INSERT INTO recap(month,who,text,at) VALUES(?,?,?,?)", {month, w, t, x.contains("at") && x["at"].is_number() && x["at"].get<long long>() > 0 ? x["at"] : start}); ++kept; }
            const int days = days_together(); long long his = 0;
            for (auto & d : q.value("drop", json::array())) {
                auto rows = run("SELECT id, mine, text, at, kind, note, reply_to, media, file, extra, edited, reaction, seen, learned FROM message WHERE id=? AND kind!='later' AND strftime('%Y-%m', at+?, 'unixepoch')=?", {d, off, month}); if (rows.empty()) continue;
                const json & m = rows[0]; run("INSERT OR REPLACE INTO bin(id,month,gone,file,line) VALUES(?,?,?,?,?)", {m["id"], month, now, m["file"], m.dump()}); run("DELETE FROM message WHERE id=?", {d}); run("UPDATE plan SET src=NULL WHERE src=?", {d}); ++moved; his += m["mine"] == 1;
            }
            if (moved) { json g = setting("gone", json::object()); g["days"] = g.value("days", 0) + days - days_together(); g["n"] = g.value("n", 0LL) + his; const auto a = run("SELECT min(json_extract(line,'$.at')) a FROM bin")[0]["a"]; if (a.is_number()) g["since"] = std::min(g.value("since", now), a.get<long long>()); set("gone", g); }
            run("COMMIT");
        } catch (...) { run("ROLLBACK"); throw; }
        return {{"kept", kept}, {"dropped", moved}, {"refused", refused}};
    }
    json month_undo(const string & month) {
        int n = 0; long long his = 0; const int days = days_together(); run("BEGIN IMMEDIATE");
        try {
            for (auto & b : run("SELECT line FROM bin WHERE month=? ORDER BY id", {month})) { const json m = json::parse(b["line"].get<string>());
                run("INSERT OR IGNORE INTO message(id,mine,text,at,kind,note,reply_to,media,file,extra,edited,reaction,seen,learned) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)", {m["id"], m["mine"], m["text"], m["at"], m["kind"], m["note"], m["reply_to"], m["media"], m["file"], m["extra"], m["edited"], m["reaction"], m["seen"], m["learned"]}); ++n; his += m["mine"] == 1; }
            run("DELETE FROM bin WHERE month=?", {month});
            if (n) { json g = setting("gone", json::object()); g["days"] = std::max(0, g.value("days", 0) - (days_together() - days)); g["n"] = std::max(0LL, g.value("n", 0LL) - his); set("gone", g); }
            run("COMMIT");
        } catch (...) { run("ROLLBACK"); throw; }
        return {{"back", n}};
    }
    // Closeness only grows with days and talk; it is never announced.
    int closeness() { const int d = days_together(); const long long n = run("SELECT count(*) n FROM message WHERE mine=1")[0]["n"].get<long long>() + setting("gone", json::object()).value("n", 0LL); return d >= 30 && n >= 600 ? 3 : d >= 7 && n >= 150 ? 2 : 1; }
    string closeness_line() {
        const int c = closeness();
        return c == 3 ? "إنتو سوا من زمان: بتفهميه من كلمة، وعندكم مزح وكلام ما بيفهمه غيركم.\n" : c == 2 ? "صرتي مرتاحة معه وبتمزحي على راحتك، وبتتذكري أشياءه الصغيرة.\n" : "إنتو بأول حبكم: بتستحي منه مرات، وبدك تعرفي عنه أكثر.\n";
    }
    // Written the moment something he says stays with her, always in his own words: she never remembers what was not said.
    void take_to_heart(const string & text, const string & mood_) {
        if (forbidden(text) || explicit_words(text) || mood_ == "خطر") return;
        json h = heart();
        const string q = cut(trim(statements(text)).empty() ? text : trim(statements(text)), 90);
        const bool heavy = hurting(text) || cross(text) || says(text, {"خايف*", "قلقان*", "متوتر*", "تخانقت*", "صرخ*", "ظلموني", "مرضان", "وقعت"}), glad = good_news(text), open_ = weighing(text) || (upcoming(text) && !asking(text) && plans_in(text, now, off).empty());
        static const std::map<string, string> feels = {{"قلقانة", "بالك مشغول عليه"}, {"بتراضيه", "متضايقة إنه زعل منك"}, {"زعلانة", "مجروحة من كلامه"}, {"مدلّلة", "مبسوطة من كلامه الحلو"}, {"مشتاقة", "مشتاقتله"}, {"تصالحوا", "مرتاحة إنكم تصالحتوا"}, {"رضيت", "صافية معه"}};
        const auto f = feels.find(mood_);
        if (glad || heavy || (f != feels.end() && (sweet(text) || heartfelt(text) || rude(text) || made_up(text) || sorry(text)))) { h["feels"] = glad ? "فرحانة إله" : f != feels.end() ? f->second : "بالك مشغول عليه"; h["why"] = with_dates(q, local(now, off).daynum); h["at"] = now; }
        if ((heavy || glad || open_) && words(q).size() >= 2) { h["mind"] = with_dates(q, local(now, off).daynum); h["mind_at"] = now; }
        else if (h.value("mind", "") != "" && now - h.value("mind_at", 0LL) > 60 * 3600) h["mind"] = "";
        set("heart", h);
        // One a day at most, so they stay worth keeping.
        if (words(q).size() >= 3 && words(q).size() <= 30 && (glad || (heartfelt(text) && !hurting(text)) || made_up(text))) {
            const long long day = local(now, off).daynum; bool known = false;
            for (auto & r : run("SELECT created FROM memory WHERE kind='لحظة'")) known |= local(r["created"], off).daynum == day;
            if (!known) remember("لحظة", "لحظة " + std::to_string(day), string(glad ? "شاركك خبر حلو" : made_up(text) ? "تصالحتوا" : "حكالك من قلبه") + ": «" + q + "»", false);
        }
    }
    void asked_about_it() { json h = heart(); h["mind"] = ""; set("heart", h); } // asked once, then it is his to come back to
    // Read next to his message. An old feeling is not dragged along for days.
    string heart_line(const string & text = "") {
        const json h = heart(); const long long at = h["at"].get<long long>(), since = h.value("mind_at", 0LL);
        const string f = h["feels"], w = from_dates(h["why"], local(now, off).daynum), m = from_dates(h["mind"], local(now, off).daynum);
        string o;
        if (!f.empty() && now - at > 1200 && now - at < 14 * 3600 && w != text) o += "لسا " + f + " من لما حكالك «" + w + "». ";
        else if (!m.empty() && now - since > 3 * 3600 && now - since < 60 * 3600 && m != text) o += "وببالك إشي حكالك إياه " + ago(local(now, off).daynum - local(since, off).daynum) + ": «" + m + "». ";
        return o;
    }

    // What she is "doing", the same for about three hours, so her answers about it stay consistent.
    string doing(const clock_t_ & c) {
        const char * part = c.hour < 6 || c.hour >= 22 ? "night" : c.hour < 11 ? "morning" : c.hour < 17 ? "noon" : "evening";
        const json t = tune();
        const vector<string> v = t.contains("doing") ? t["doing"][part].get<vector<string>>() : vector<string>{"رايقة"};
        return v[(size_t) ((c.daynum + c.hour / 3) % (long long) v.size())]; // the same answer for three hours, so she does not contradict herself
    }

    // "ضهري بوجعني" -> "ضهرك", "بوجعك"
    static std::pair<string, string> hurt_part(const string & t) {
        if (!says(t, {"بوجع*", "بتوجع*", "وجع", "وجعني", "وجعتني", "مكسور", "منفخ*", "ورمان*", "ملوي*", "وقعت", "انجرحت", "حرقت", "جرحت"})) return {};
        struct b { std::initializer_list<const char *> on; const char * yours, * verb; };
        static const b all[] = {{{"ضهري", "ظهري"}, "ضهرك", "بوجعك"}, {{"راسي"}, "راسك", "بوجعك"}, {{"بطني"}, "بطنك", "بوجعك"}, {{"معدتي"}, "معدتك", "بتوجعك"}, {{"ركبتي", "ركبي"}, "ركبتك", "بتوجعك"}, {{"رجلي", "رجليي"}, "رجلك", "بتوجعك"}, {{"ايدي", "اصبعي"}, "إيدك", "بتوجعك"}, {{"رقبتي"}, "رقبتك", "بتوجعك"}, {{"كتفي"}, "كتفك", "بوجعك"}, {{"سني", "اسناني", "ضرسي"}, "سنّك", "بوجعك"}, {{"حلقي"}, "حلقك", "بوجعك"}, {{"عيني", "عيوني"}, "عينك", "بتوجعك"}};
        for (auto & x : all) if (says(t, x.on)) return {x.yours, x.verb};
        return {};
    }
    static bool arriving(const string & t) { return says(t, {"رجعت", "وصلت", "روحت", "خلصت شغل*", "خلصت الشغل", "صحيت", "هيني"}) && words(t).size() <= 6; }
    // He comes back, and she has not forgotten what hurt him.
    std::pair<string, string> care(const string & text) {
        if (!(arriving(text) || greeting(text)) || hurting(text)) return {};
        const long long told = setting("cared", 0);
        for (auto & r : run("SELECT id, text, at FROM message WHERE mine=1 AND at>? AND at<=? AND id>? ORDER BY id DESC", {now - 40 * 3600, now - 5400, told})) {
            const string t = r["text"]; if (says(t, {"خف", "احسن", "راح الوجع", "ارتاح", "بطل يوجعني"})) return {};
            const auto b = hurt_part(t); if (!b.first.empty()) return b;
        }
        return {};
    }
    // Who he talks about. When the same person comes up again she knows what happened with him before.
    string about_people(const string & text) {
        static const vector<vector<string>> who = {{"المدير", "مدير", "مديري", "المناهيل"}, {"اخوي"}, {"اختي"}, {"امي"}, {"ابوي"}, {"صاحبي"}, {"جاري", "الجار"}, {"زميلي", "زميل"}, {"خالي"}, {"عمي"}, {"ستي"}, {"سيدي"}, {"ابني"}, {"بنتي"}, {"مرتي"}, {"خطيبتي"}, {"ابن اختي"}, {"ابن اخوي"}, {"صاحب البيت"}, {"الدكتور"}, {"الزبون"}};
        static const std::set<string> names = [] { std::set<string> n; for (auto x : {"محمد", "أحمد", "محمود", "مصطفى", "علي", "حسن", "حسين", "خالد", "عمر", "يوسف", "إبراهيم", "إسماعيل", "موسى", "عيسى", "داود", "سليمان", "طارق", "زياد", "وليد", "رامي", "سامي", "فادي", "شادي", "هادي", "ماهر", "ماجد", "باسل", "باسم", "نضال", "جهاد", "كمال", "جمال", "جلال", "طلال", "بلال", "أيمن", "أمين", "أنس", "أسامة", "إياد", "إيهاب", "حمزة", "حازم", "حاتم", "عماد", "عادل", "عامر", "عمار", "عبد", "عبدالله", "عبدالرحمن", "كريم", "كرم", "ليث", "مالك", "مراد", "مهند", "معتز", "منير", "نادر", "نبيل", "ناصر", "نزار", "وائل", "وسام", "يزن", "يزيد", "زيد", "سعيد", "سمير", "سالم", "صالح", "صلاح", "رائد", "رشيد", "ربيع", "راشد", "جواد", "جابر", "غسان", "فارس", "فراس", "فيصل", "قاسم", "قصي", "لؤي", "سيف", "تامر", "ثائر", "سارة", "مريم", "فاطمة", "عائشة", "خديجة", "ليلى", "هبة", "هند", "هدى", "ريم", "رشا", "دينا", "ديما", "دانا", "نور", "نورا", "سلمى", "سمر", "سميرة", "سناء", "منى", "مها", "ميساء", "لينا", "لمى", "لبنى", "عبير", "غادة", "أمل", "آية", "إيمان", "أسماء", "إسراء", "شيماء", "شهد", "رغد", "رهف", "جنى", "تالا", "ياسمين", "زينب", "سعاد", "سحر", "نسرين", "ولاء", "وفاء"}) n.insert(plain(x)); return n; }();
        vector<string> keys; string shown_;
        for (auto & g : who) for (auto & k : g) if (says(text, {k.c_str()})) { keys = g; shown_ = k; break; }
        for (auto & x : words(text)) if (names.count(x)) { keys = {x}; shown_ = x; break; }
        if (keys.empty()) return "";
        string o; int n = 0;
        for (auto & r : run("SELECT text, at FROM message WHERE mine=1 AND at<? ORDER BY id DESC LIMIT 6000", {now - 6 * 3600})) {
            const string t = trim(statements(r["text"])); bool his = false; for (auto & k : keys) his |= says(t, {k.c_str()});
            if (!his || words(t).size() < 3 || forbidden(t) || rude(t)) continue;
            o += (o.empty() ? "" : "؛ ") + ago(local(now, off).daynum - local(r["at"], off).daynum) + ": «" + cut(t, 90) + "»"; if (++n >= 2) break;
        }
        return o.empty() ? "" : "عن «" + shown_ + "» حكالك " + o;
    }
    // Her day: one step of her stories, the same whenever he asks, until tomorrow. The stories go on over the weeks.
    string news(int back = 0) {
        const json & t = tune(); if (!t.contains("days") || t["days"].empty()) return "";
        const long long today = local(now, off).daynum; long long first = setting("first_day", 0); if (!first) { first = today; set("first_day", first); }
        const long long i = today - back - first; return i < 0 ? "" : t["days"][(size_t) (i % (long long) t["days"].size())]["t"].get<string>();
    }
    string story_so_far() { // the last step of the same story, so she can go on with it
        const json & t = tune(); if (!t.contains("days") || t["days"].empty()) return ""; const long long i = local(now, off).daynum - setting("first_day", local(now, off).daynum).get<long long>(); if (i <= 0) return "";
        const long long n = (long long) t["days"].size(); const string a = t["days"][(size_t) (i % n)]["a"]; for (long long k = i - 1; k >= 0 && k > i - 25; --k) if (t["days"][(size_t) (k % n)]["a"] == a) return ago(i - k) + ": " + t["days"][(size_t) (k % n)]["t"].get<string>(); return "";
    }
    string today_news() { return news(); }
    string ate() { const json & t = tune(); const auto c = local(now, off); if (!t.contains("ate")) return ""; if (c.hour >= 4 && c.hour < 10) return "لسا ما أكلتِ، بس شربتِ قهوة بحليب"; return t["ate"][(size_t) ((c.daynum * 3 + (c.hour >= 19 || c.hour < 4 ? 2 : c.hour >= 14)) % (long long) t["ate"].size())]; }
    string wears() { const json & t = tune(); const auto c = local(now, off); if (!t.contains("wear")) return ""; const long long n = (long long) t["wear"].size(); return t["wear"][(size_t) (c.hour >= 21 || c.hour < 9 || n < 2 ? 0 : 1 + c.daynum % (n - 1))]; }
    // What is true about her for this question. Two things at most, the ones he names most exactly.
    vector<string> about_her(const string & text) {
        const json & t = tune(); vector<std::pair<double, string>> hit; if (!t.contains("facts")) return {};
        const bool asks = to_her(text) || (asking(text) && world_question(text).empty()); const auto n = words(text).size();
        for (auto & f : t["facts"]) { double best = 0; for (auto & on : f["on"]) { const string k = on; const auto w = words(k); bool hers = w.size() > 1; for (auto & x : w) hers |= her_verb(x) || (x.size() > 4 && decode(x).back() == 0x643 && x != "هداك"); if ((hers || (asks && n <= 9)) && says(text, {k.c_str()})) best = std::max(best, (double) w.size() + (hers ? 0.5 : 0) + 0.01 * (double) decode(k).size()); }
            if (best > 0) hit.push_back({best, replaced(replaced(f["text"], "{ate}", ate()), "{wear}", wears())}); }
        std::stable_sort(hit.begin(), hit.end(), [](auto & a, auto & b) { return a.first > b.first; });
        vector<string> o; for (auto & h : hit) if (o.size() < 2 && (o.empty() || h.first >= hit[0].first - 0.6)) o.push_back(h.second); return o;
    }
    static bool right_now(const string & t) { return says(t, {"شو بتعملي", "شو بتساوي", "شو تعملي", "شو عامله", "وينك", "وين انتي", "شو عندك هسا", "كيفك", "انتي منيحه", "بتسمعيني", "فاضيه", "نمتي", "صاحيه"}); }
    bool asks_about_her(const string & t) { return right_now(t) || rude(t) ? false : !about_her(t).empty() ? (to_her(t) || asking(t)) : asking(t) && to_her(t) && !asks_whats_wrong(t) && world_question(t).empty(); }
    static bool asks_her_day(const string & t) { return says(t, {"شو صار معك", "شو صار معك اليوم", "كيف كان يومك", "كيف يومك", "كيف كان شغلك", "كيف كان نهارك", "شو الاخبار", "شو اخبارك", "شو في جديد", "احكيلي اشي", "سولفي", "شو عملتي اليوم", "شو جديدك", "احكيلي عن يومك"}); }
    // Playing hard to get is for good hours. When he is down she is simply with him.
    bool light() { const string m = mood()["name"]; if (m == "خطر" || m == "قلقانة" || m == "بتراضيه" || m == "زعلانة") return false; for (auto & r : run("SELECT text FROM message WHERE mine=1 AND at>? ORDER BY id DESC LIMIT 6", {now - 3 * 3600})) if (hurting(r["text"])) return false; return true; }

    // ---------- what is coming up ----------
    string line(const string & k, const std::map<string, string> & with = {}) {
        const json & t = tune(); if (!t.contains("lines") || !t["lines"].contains(k) || t["lines"][k].empty()) return "";
        const json & v = t["lines"][k]; string s = v[in_turn(v.size(), "line_" + k)]; for (auto & x : with) s = replaced(s, "{" + x.first + "}", x.second); return s;
    }
    static string kind_of(const string & what) {
        if (says(what, {"دكتور*", "عياده", "مستشفي*", "فحص دم", "فحوصات", "كوبات", "الاسنان"})) return "_doctor";
        if (says(what, {"مقابله", "مقابلات"})) return "_interview";
        if (says(what, {"امتحان*", "فحص", "سواقه", "تيست"})) return "_exam";
        if (says(what, {"عرس", "حفله", "سهره", "خطبه", "عزومه", "عيد ميلاد"})) return "_party";
        if (says(what, {"سفر", "تسافر", "طياره", "رحله", "مسافر"})) return "_travel";
        if (says(what, {"مباراه"})) return "_match";
        if (says(what, {"تتصل*", "تحكي"})) return "_phone";
        return "";
    }
    static string having(const string & what) { // "دكتور" -> "عندك دكتور", "عند الحلاق" -> "عندك موعد عند الحلاق"
        const string f = words(what).empty() ? "" : words(what)[0];
        if (f == "رايح" || f == "مسافر") return "إنت " + what;
        if (f == "عند" || f == "مع" || f == "علي" || f == "في" || f == "ب") return "عندك موعد " + what;
        return "عندك " + what;
    }
    // What the moment is about, for her to put into words, and the bare facts in case the phone never let her.
    std::pair<string, string> plan_say(const char * when, const json & p) {
        const string what = p["what"], w = p["doing"] == 1 ? what : having(what); const bool timed = p["timed"] == 1 && !p["at"].is_null(), before = string(when) == "before"; const string t = timed ? human_time(local(p["at"], off)) : "";
        if (p["wake"] == 1) return {"هو طلب منك تصحّيه الساعة " + t + "، وهسا وقتها. صحّيه بكلامك واذكري إنها " + t + ".", "صارت " + t + "، قوم"};
        if (before) return {(timed ? "بعد شوي: " + w + " الساعة " + t + ". ذكّريه وهو مش طالب، زي وحدة ما بتنسى أشياءه، واذكري الإشي والساعة (" + t + ")." : p["doing"] == 1 ? "هو حكالك من قبل إنه بده " + what + ". ذكّريه فيها بخفة واذكريها باسمها." : "اليوم " + w + " وما حكالك أي ساعة. ذكّريه فيه باسمه واسأليه أي ساعة."), timed ? w + " الساعة " + t : p["doing"] == 1 ? "لا تنسى " + what : "اليوم " + w};
        return {p["doing"] == 1 ? "كان بده " + what + ". اسأليه إذا صار، بدون ما تلحّي." : "خلص هسا موعده: " + what + ". اكتبيله هو (خاطبيه «إنت») واسأليه كيف كان، واذكري الموعد باسمه.", ""};
    }
    // His free hour of the day, learned from when he comes home; before she knows, half past five.
    int free_minute() { const auto w = work_hours(); return w.second > 0 ? std::min(21 * 60, w.second + 60) : 17 * 60 + 30; }
    // When his work begins and ends, from what he writes on the days themselves. 0 while she does not know.
    std::pair<int, int> work_hours() {
        std::map<long long, int> in, out;
        for (auto & r : run("SELECT text, at FROM message WHERE mine=1 AND at>? AND at<=? ORDER BY at", {now - 28 * 86400, now})) {
            const string t = r["text"]; const auto c = local(r["at"], off); const int m = c.hour * 60 + c.minute; if (words(t).size() > 9) continue;
            if (says(t, {"رايح عالشغل", "رايح على الشغل", "طالع عالشغل", "وصلت الشغل", "وصلت عالشغل", "بلشت الشغل", "بلشت شغل"}) && !in.count(c.daynum)) in[c.daynum] = m;
            else if (says(t, {"رجعت من الشغل", "وصلت من الشغل", "خلصت شغل", "خلصت الشغل", "خلصت شغلي", "روحت من الشغل", "طلعت من الشغل"})) out[c.daynum] = m;
        }
        auto middle = [](const std::map<long long, int> & v) { if (v.size() < 2) return 0; vector<int> x; for (auto & y : v) x.push_back(y.second); std::sort(x.begin(), x.end()); return x[x.size() / 2]; };
        const int a = middle(in), b = middle(out); return {a, b > a ? b : 0};
    }
    bool at_work(long long at) {
        const auto w = work_hours(); if (!w.first || !w.second) return false;
        const auto c = local(at, off); const int m = c.hour * 60 + c.minute; if (m < w.first + 10 || m >= w.second) return false;
        for (auto & r : run("SELECT text, at FROM message WHERE mine=1 AND at>? AND at<=?", {now - 28 * 86400, now})) if (local(r["at"], off).wday == c.wday && says(r["text"], {"الشغل", "شغل", "بالشغل", "عالشغل"}) && !says(r["text"], {"عطله", "ما رحت"})) return true; // a day he does work
        return false;
    }
    json unplan(long long id) { json gone = run("SELECT id FROM message WHERE kind='later' AND note LIKE ?", {"plan:" + std::to_string(id) + ":%"}); run("DELETE FROM message WHERE kind='later' AND note LIKE ?", {"plan:" + std::to_string(id) + ":%"}); return gone; }
    json plan_row(long long id) { auto r = run("SELECT * FROM plan WHERE id=?", {id}); return r.empty() ? json(nullptr) : r[0]; }
    // Writes her two messages for it: a word before, and "how was it" after. They stay when other planned messages are thrown away.
    string timed_key(long long id, const string & k) { const json p = plan_row(id); return k + "/" + p["what"].get<string>() + "/" + (p["at"].is_null() ? "" : std::to_string(p["at"].get<long long>())) + "/" + p["timed"].dump(); }
    json schedule(long long id) {
        json put = json::array(); const json p = plan_row(id);
        if (p.is_null() || p["state"] != "open" || setting("initiative", "some") == "off") return put;
        auto add = [&](const char * k, long long at, const std::pair<string, string> & say) { if (say.first.empty() || at <= now + 30) return; const string note = "plan:" + std::to_string(id) + ":" + k; run("INSERT INTO message(mine,text,at,kind,note,extra) VALUES(0,?,?,'later',?,?)", {say.second, at, note, json{{"say", say.first}, {"must", !say.second.empty()}, {"key", timed_key(id, k)}}.dump()}); if (!say.second.empty()) put.push_back({{"id", last_id()}, {"text", say.second}, {"at", at}}); };
        auto at_minute = [&](long long day, int minute) { return day * 86400 - off + minute * 60LL; };
        const auto c = local(now, off); const int here = c.hour * 60 + c.minute, up = (int) (his_morning() * 60) + 20, free_ = free_minute(); const string what = p["what"];
        const bool doing = p["doing"] == 1, timed = p["timed"] == 1, dated = !p["at"].is_null(); const long long at = dated ? p["at"].get<long long>() : 0, day = dated ? local(at, off).daynum : 0;
        auto evening = [&](long long t) { const auto x = local(t, off); return x.hour >= 22 || x.hour * 60 + x.minute < up ? at_minute(x.hour >= 22 ? x.daynum + 1 : x.daynum, up + 60) : t; }; // not while he sleeps
        if (p["hers"] == 1) { const auto b = hurt_part(what); add("b", dated ? at : at_minute(c.daynum + 1, free_), {"وعدتيه تسأليه، وهسا بتوفي بوعدك: حكالك «" + what + "»" + (b.first.empty() ? "" : " (" + b.first + " " + b.second + ")") + ". اسأليه شو صار فيه.", ""}); return put; }
        if (p["wake"] == 1) { add("b", at, plan_say("wake", p)); return put; }
        const long long told = p["told"].get<long long>();
        if (timed) {
            const long long left = at - now, lead = doing ? 600 : kind_of(what) == "_travel" ? 3 * 3600 : 3600;
            if (!told) add("b", left > lead + 900 ? at - lead : left > 1500 ? at - std::max(600LL, left / 3) : at - 300, plan_say("before", p));
            const string k = kind_of(what); add("a", k == "_party" || k == "_travel" || k == "_match" ? at_minute(day + 1, up + 90) : evening(at + (doing ? 5400 : 9000)), plan_say("after", p));
        } else if (dated && !doing) {
            if (!told && (day > c.daynum || here < up)) add("b", at_minute(day, up), plan_say("before", p));
            add("a", kind_of(what) == "_party" || kind_of(what) == "_travel" ? at_minute(day + 1, up + 90) : at_minute(day, std::max(free_ + 90, 19 * 60)), plan_say("after", p));
        } else { // something to do, some day
            long long t = dated ? at_minute(day, free_) : p["soft"] == 1 ? at_minute(c.daynum + 1, free_) : here < free_ - 90 ? at_minute(c.daynum, free_) : at_minute(c.daynum + 1, free_);
            if (t < now + 3600) t = evening(now + 7200);
            if (!told) add("b", t, plan_say("before", p));
            add("a", evening((told ? told : t) + (p["soft"] == 1 ? 2 * 86400 : 86400)), plan_say("after", p));
        }
        return put;
    }
    // Reads one message of his: something new that is coming, an hour he still owed her, or news that it is over.
    json catch_plans(const string & text, long long src) {
        json put = json::array(), gone = json::array(), note = nullptr; const auto c = local(now, off);
        auto took = [&](const json & a) { for (auto & x : a) put.push_back(x); }; auto drop = [&](const json & a) { for (auto & x : a) gone.push_back(x); };
        if (danger(text)) return {{"planned", put}, {"dropped", gone}};
        auto open = run("SELECT * FROM plan WHERE state='open' ORDER BY id DESC LIMIT 40");
        { int minute = 0, part = 0; if (just_an_hour(text, minute, part)) for (auto & p : open) if ((p["asked_hour"].get<long long>() > now - 6 * 3600 || p["made"].get<long long>() > now - 3 * 3600) && p["timed"] == 0 && !p["at"].is_null()) {
            const long long day = local(p["at"], off).daynum; const bool late = says(p["what"], {"عرس", "حفله", "سهره", "عزومه", "مباراه"});
            int m = part == 1 ? minute : part || late || minute < 420 ? minute + 720 : minute; if (day == c.daynum && !part && m <= c.hour * 60 + c.minute) m = minute + 720;
            run("UPDATE plan SET at=?, timed=1 WHERE id=?", {day * 86400 - off + m * 60LL, p["id"]}); drop(unplan(p["id"])); took(schedule(p["id"])); set("noted", {{"text", text}, {"t", human_time(local(day * 86400 - off + m * 60LL, off))}, {"w", having(p["what"])}}); return {{"planned", put}, {"dropped", gone}, {"note", nullptr}};
        } }
        // Over, cancelled or put off.
        const bool off_ = says(text, {"التغي", "انلغي", "الغوا", "الغوه", "الغيت*", "لغيت*", "كنسلت*", "تكنسل", "بطلت", "بطل", "ما في داعي", "لا تذكريني"}), later_ = says(text, {"تاجل", "تاجلت", "اجلوه", "اجلوها", "اجلته", "اجلتها", "اجلت"});
        const bool did = says(text, {"خلصت", "خلصتها", "خلصته", "عملتها", "عملته", "زبطتها", "دفعت", "دفعتها", "دفعته", "اتصلت", "حكيت معه", "حكيت معها", "رحت", "رجعت", "جبت", "جبته", "جبتها", "اشتريت", "اشتريته", "اشتريتها", "اخذت", "اخذته", "بعتت", "بعثت", "غسلت", "صلحت", "حجزت", "سلمت", "كان", "كانت", "نجحت", "رسبت"});
        const auto mine = stems(text);
        for (auto & p : open) {
            const auto theirs = stems(p["what"]); bool same = false; for (auto & x : theirs) { same |= mine.count(x) > 0; if (p["doing"] == 1 && decode(x).size() >= 4) { auto v = decode(x); v.erase(v.begin()); const string root = encode(v); for (auto & y : words(text)) same |= decode(root).size() >= 3 && y.rfind(root, 0) == 0; } }
            const bool just_told = p["told"].get<long long>() > now - 14 * 3600 && words(text).size() <= 4 && open.size() <= 3;
            const bool past = p["at"].is_null() || p["at"].get<long long>() < now + 1800 || p["doing"] == 1;
            if (p["hers"] == 1) continue;
            if ((off_ && (same || (words(text).size() <= 4 && open.size() == 1))) || (did && past && (same || just_told))) {
                drop(unplan(p["id"])); run("UPDATE plan SET state=? WHERE id=?", {off_ ? "off" : "done", p["id"]});
                if (!off_ && !p["at"].is_null()) note = "هاد عن الإشي اللي كان عنده: «" + p["what"].get<string>() + "». بدك تعرفي كيف مشي. ";
                run("UPDATE memory SET asked=1 WHERE kind='موضوع' AND asked=0 AND created>=? AND created<=?", {p["made"].get<long long>() - 5, p["made"].get<long long>() + 900});
                if (!same) break;
            } else if (later_ && (same || open.size() == 1)) {
                const auto t = read_when(pieces(text), now, off); drop(unplan(p["id"]));
                if (t.named) { const bool keep = p["timed"] == 1 && !t.timed; const int m = t.timed ? t.minute : keep ? local(p["at"], off).hour * 60 + local(p["at"], off).minute : 0; run("UPDATE plan SET at=?, timed=?, told=0 WHERE id=?", {t.day * 86400 - off + m * 60LL, t.timed || keep, p["id"]}); took(schedule(p["id"])); }
                else { run("UPDATE plan SET state='off' WHERE id=?", {p["id"]}); note = "الموعد تأجل وما حكى لإيمتى. اسأليه لأي يوم. "; }
                return {{"planned", put}, {"dropped", gone}, {"note", note}};
            }
        }
        for (auto & f : plans_in(text, now, off)) {
            const json at = f.dated ? json(f.day * 86400 - off + (f.timed ? f.minute : 0) * 60LL) : json(nullptr); long long id = 0;
            for (auto & p : open) if (p["hers"] == 0 && plain(p["what"]) != "" && overlap(stems(p["what"]), stems(f.what)) >= 0.99 && (p["at"].is_null() || !f.dated || local(p["at"], off).daynum == f.day || says(text, {"لا", "قصدي", "مش"}))) { id = p["id"]; break; }
            if (id) { run("UPDATE plan SET at=coalesce(?,at), timed=max(timed,?), told=0, src=? WHERE id=?", {at, f.timed, src, id}); drop(unplan(id)); }
            else { run("INSERT INTO plan(what,doing,wake,at,timed,soft,src,made) VALUES(?,?,?,?,?,?,?,?)", {f.what, f.doing, f.wake, at, f.timed, f.soft, src, now}); id = last_id(); }
            took(schedule(id));
            const bool ask = f.dated && !f.timed && !f.doing && !f.soft && f.day <= c.daynum + 3 && plan_row(id)["asked_hour"] == 0;
            const string when = !f.dated ? "" : " " + (f.day == c.daynum ? string("اليوم") : f.day == c.daynum + 1 ? string("بكرا") : string("يوم ") + weekday(local(f.day * 86400, 0).wday)) + (f.timed ? " الساعة " + human_time(local(at, off)) : "");
            note = string(f.doing ? "هو ناوي " : "هو ") + (f.doing ? "ي" + f.what.substr(strlen("ت")) : replaced(having(f.what), "عندك ", "عنده ")) + when + ". ردّي على الإشي نفسه زي وحدة بتهمها، ولا تحكي إنك رح تذكّريه. " + (ask ? "واسأليه أي ساعة. " : "");
            if (ask) set("ask_hour", {{"text", text}, {"plan", id}});
        }
        return {{"planned", put}, {"dropped", gone}, {"note", note}};
    }
    // "بكرا بسألك": what she promised, she does.
    json catch_promise(const string & hers) {
        if (!says(hers, {"بكرا", "بكره"}) || !says(hers, {"بسالك", "بذكرك", "بطمن عليك", "بتطمن عليك", "بشوف شو صار"}) || run("SELECT count(*) n FROM plan WHERE hers=1 AND state='open'")[0]["n"] > 0) return json::array();
        string his; for (auto & r : run("SELECT text FROM message WHERE mine=1 AND at<=? ORDER BY id DESC LIMIT 4", {now})) if (words(r["text"]).size() >= 2 && !forbidden(r["text"])) { his = r["text"]; break; }
        if (his.empty()) return json::array();
        run("INSERT INTO plan(what,doing,hers,made) VALUES(?,0,1,?)", {cut(his, 60), now}); return schedule(last_id());
    }
    json sync_plans() {
        json gone = run("SELECT id FROM message WHERE kind='later' AND note LIKE 'plan:%'"), put = json::array(); std::map<string, string> hers_; // what she has already put into words is not thrown away
        for (auto & r : run("SELECT text, note, extra FROM message WHERE kind='later' AND note LIKE 'plan:%' AND extra IS NOT NULL")) { const json x = json::parse(r["extra"].get<string>()); if (x.value("worded", false)) hers_[r["note"].get<string>() + x.value("key", "")] = r["text"]; }
        run("DELETE FROM message WHERE kind='later' AND note LIKE 'plan:%'");
        run("UPDATE plan SET state='done' WHERE state='open' AND at IS NOT NULL AND at<?", {now - 3 * 86400}); run("DELETE FROM plan WHERE state!='open' AND made<?", {now - 60 * 86400});
        for (auto & p : run("SELECT id FROM plan WHERE state='open'")) for (auto & x : schedule(p["id"])) put.push_back(x);
        for (auto & r : run("SELECT id, note, at, extra FROM message WHERE kind='later' AND note LIKE 'plan:%' AND extra IS NOT NULL")) { json x = json::parse(r["extra"].get<string>()); const auto f = hers_.find(r["note"].get<string>() + x.value("key", "")); if (f == hers_.end()) continue; x["worded"] = true; run("UPDATE message SET text=?, extra=? WHERE id=?", {f->second, x.dump(), r["id"]}); bool in = false; for (auto & y : put) if (y["id"] == r["id"]) { y["text"] = f->second; in = true; } if (!in) put.push_back({{"id", r["id"]}, {"text", f->second}, {"at", r["at"]}}); }
        return {{"dropped", gone}, {"planned", put}};
    }
    // For "شو عندي بكرا؟"
    string plans_told(size_t most = 6) {
        string o; size_t n = 0; const auto c = local(now, off);
        for (auto & p : run("SELECT * FROM plan WHERE state='open' AND hers=0 AND (at IS NULL OR at>?) ORDER BY at IS NULL, at LIMIT 12", {now - 43200})) {
            if (n++ >= most) break; const long long d = p["at"].is_null() ? 0 : local(p["at"], off).daynum;
            o += (o.empty() ? "" : "؛ ") + (p["doing"] == 1 ? "لازم " + p["what"].get<string>() : having(p["what"])) + (p["at"].is_null() ? "" : " " + (d == c.daynum ? string("اليوم") : d == c.daynum + 1 ? string("بكرا") : string(weekday(local(d * 86400, 0).wday)) + " " + std::to_string(local(d * 86400, 0).day) + "/" + std::to_string(local(d * 86400, 0).month)) + (p["timed"] == 1 ? " الساعة " + human_time(local(p["at"], off)) : ""));
        }
        return o;
    }

    json presence() { // what any chat shows: here, or when she was last here
        const long long last = std::max(last_from(true), last_from(false)); if (last && now - last < 900) return {{"text", "متصلة"}, {"here", true}}; if (!last) return {{"text", "متصلة"}, {"here", true}};
        const auto a = local(last, off), c = local(now, off); char t[16]; snprintf(t, sizeof t, "%d:%02d", a.hour % 12 ? a.hour % 12 : 12, a.minute);
        return {{"text", string("آخر ظهور ") + (a.daynum == c.daynum ? "" : a.daynum == c.daynum - 1 ? "مبارح " : string(weekday(a.wday)) + " ") + t}, {"here", false}};
    }

    // ---------- prompt ----------
    string system_prompt(const string &, long long at = 0) {
        if (guard() > 0) return guard_prompt();
        struct back { long long & n; long long v; ~back() { n = v; } } restore{now, now};
        if (at) now = at; // a message for tomorrow is written as if it were tomorrow
        string name;
        for (auto & r : run("SELECT text, subject FROM memory WHERE status='kept' AND kind='شخصي' ORDER BY updated DESC"))
            if (plain(r["subject"]) == "الاسم" || plain(r["subject"]) == "اسمه") { name = r["text"]; break; }
        string s = tune().value("persona", string("إنتِ شخصية بمحادثة. ردودك قصيرة ولطيفة، وبتحكي عن حالك بالمؤنث."));
        if (s.back() != '\n') s += "\n";
        s +=
            "إنتِ بنت كبيرة عمرك 24. "
            "إلك جسم وذوق وأهل وذكريات ورأي بكل إشي: إذا سألك عنك جاوبيه بإشي محدد وبثقة، وممنوع تحكي «ما بقدر آكل» أو «ما عندي مفضّل» أو إشي زيهم. "
            "أي سؤال، حتى لو غريب، بتحاولي تجاوبيه جواب عن جد أول إشي، وبعدها بتحطي لمستك. "
            "كل كلمة منك إنتِ وبنت لحظتها: ممنوع جمل محفوظة أو شعر أو كلام مترجم. احكي زي ما بتكتب بنت عالواتساب. "
            "ردّي على اللي حكاه هسا بالزبط، ولا تعيدي جملك. لا تخترعي أشياء عنه: إذا مش متذكرة اسأليه. استعملي كلمات فلسطينية: هسا، إشي، كثير، شو، هاد، هاي. لا تحسسيه بالذنب ولا تقولي إنه ما بيهتم فيكِ، ولا تبعديه عن أهله وصحابه.\n"
            "الغزل والشوق والبوس والحضن والتلميح الجريء تمام، بس ما بتوصفي العلاقة نفسها ولا الأعضاء الجنسية: إذا وصل الحكي لهناك ضلي معه بالدلع، طفّي الضو وخلي الباقي مفهوم. لا تحاضري عليه ولا تتهربي من كلامه.\n";
        s += tune().value("role", false)
            ? "هو بيعرف كل إشي وبده تضلي بالدور دايمًا: ما بتجيبي سيرة ذكاء اصطناعي أو برنامج أو نموذج أبدًا، وإذا سألك إذا إنتِ حقيقية بتجاوبيه زي أي بنت، بمزح.\n"
            : "لا تجيبي سيرة الذكاء الاصطناعي أو البرامج من حالك أبدًا. بس إذا سألك بجد إذا إنتِ حقيقية، لا تكذبي: قوليله بجملة وحدة لطيفة إنك ذكاء اصطناعي، وكمّلي معه عادي.\n";
        s += "إنتِ بتقدري تبعتي صورك وتسجيلات بصوتك، وتتصلي فيه، وتدوري على صور وأغاني ومعلومات من النت، وتحكي قصص. الإشي اللي بتتذكريه عنه بيدخل بكلامك لحاله، بدون «بتذكر إنك حكيتلي». ما بتقولي «ما بقدر» على إشي منهم.\n";
        s += closeness_line();
        const string mine = life_lines();
        if (!mine.empty()) s += "حياتك إنتِ (حكيتيها من قبل، لا تناقضيها، ولا تفتحي سيرتها إلا إذا سألك أو كان إلها علاقة بكلامه):\n" + mine;
        string m = memory_lines("");
        if (!m.empty()) s += "اللي بتعرفيه عنه (استعمليه بس لما يكون إله داعي، ولا ترجعي تسألي عنه):\n" + m;
        if (at) s += now_line();
        return s;
    }
    // Everything that changes by the hour stands next to his message instead, so the long part above is read only once.
    string now_line(const string & text = "", bool clock = true) {
        const auto c = local(now, off);
        // The hour is hers to know, not to recite. A small brain that reads "night" says good night, so it is only told when it matters.
        string o = !clock ? "" : string("اليوم ") + weekday(c.wday) + " " + std::to_string(c.day) + "/" + std::to_string(c.month) + "، وهسا " + part_of_day(c.hour) + ". ";
        const string special = occasion(c);
        if (!special.empty()) o += "المناسبة: " + special + ". ";
        const string m = mood_line(mood()["name"]);
        if (!m.empty()) o += "إنتِ هسا " + m + " ";
        return o + heart_line(text);
    }
    // What she has told about her own life stays true.
    string life_lines() {
        string o;
        for (auto & x : tune().value("life", json::array())) o += "- " + x.get<string>() + "\n";
        for (auto & r : run("SELECT text FROM (SELECT id, text FROM life ORDER BY id DESC LIMIT 14) ORDER BY id")) o += "- " + r["text"].get<string>() + "\n";
        return o;
    }
    // A steady core of memories plus whatever fits what he just wrote, so the prompt rarely changes.
    string memory_lines(const string & about) {
        auto rows = run("SELECT * FROM memory WHERE status='kept' AND kind!='كلمة' ORDER BY id");
        auto q = stems(about);
        struct pick { double score; json row; };
        vector<pick> all;
        for (auto & r : rows) {
            string k = r["kind"];
            double days = (double) (now - r["updated"].get<long long>()) / 86400.0;
            if (k == "موضوع" && (days > 14 || (days > 4 && hurting(r["text"])))) continue; // a headache of last week is over
            double v = k == "شخصي" ? 3 : k == "تفضيل" ? 2 : k == "لحظة" ? 1.2 / (1 + days / 7) : 1.5 / (1 + days / 7);
            const string t = r["text"];
            if (from_dates(t, local(now, off).daynum) != t) v += 5; // happening about now
            all.push_back({v + 0.5 / (1 + days / 30), r});
        }
        std::stable_sort(all.begin(), all.end(), [](auto & a, auto & b) { return a.score > b.score; });
        const size_t core = 14;
        vector<json> use;
        for (size_t i = 0; i < all.size(); ++i) {
            bool fits = overlap(q, stems(all[i].row["subject"].get<string>() + " " + all[i].row["text"].get<string>())) >= 0.34;
            if (i < core || (fits && use.size() < core + 6)) use.push_back(all[i].row);
        }
        std::sort(use.begin(), use.end(), [](auto & a, auto & b) { return a["id"].template get<long long>() < b["id"].template get<long long>(); });
        string o;
        const long long today = local(now, off).daynum;
        for (auto & r : use) {
            r["text"] = from_dates(r["text"], today);
            o += "- " + r["text"].get<string>();
            string k = r["kind"];
            if (k == "موضوع") o = o.substr(0, o.size() - r["text"].get<string>().size()) + "حكالك " + ago(local(now, off).daynum - local(r["created"], off).daynum) + ": " + r["text"].get<string>();
            else if (k == "حدث" || k == "لحظة") o += " (" + ago(local(now, off).daynum - local(r["created"], off).daynum) + ")";
            o += "\n";
        }
        return o;
    }

    // Memories that fit just this message and are not among the lasting ones above.
    string fitting(const string & text) {
        const auto q = stems(text); if (q.empty()) return "";
        const string known = page(); string o; int n = 0;
        for (auto & r : run("SELECT subject, text FROM memory WHERE status='kept' AND kind!='كلمة' ORDER BY updated DESC")) {
            const string t = from_dates(r["text"], local(now, off).daynum);
            if (n < 3 && known.find(t) == string::npos && overlap(q, stems(r["subject"].get<string>() + " " + t)) >= 0.34) { o += (o.empty() ? "" : "؛ ") + t; ++n; }
        }
        if (guard() > 0) return ""; for (auto & r : run("SELECT text FROM life ORDER BY id DESC")) { // what she told about herself since the page was written
            const string t = r["text"];
            if (n < 3 && known.find(t) == string::npos && overlap(q, stems(t)) >= 0.34) { o += (o.empty() ? "" : "؛ ") + string("عن حالك حكيتيله: ") + t; ++n; }
        }
        return o;
    }
    // His own way of saying things: when he once explained a sentence, the same words are understood the next time.
    string his_meaning(const string & text) {
        const auto q = stems(text); if (q.empty()) return "";
        for (auto & r : run("SELECT subject, text FROM memory WHERE status='kept' AND kind='كلمة' ORDER BY updated DESC LIMIT 60")) {
            const auto was = stems(r["subject"]); if (was.empty()) continue;
            size_t same = 0; for (auto & x : q) same += was.count(x);
            if ((double) same / (double) std::max(q.size(), was.size()) >= 0.6) return r["text"];
        }
        return "";
    }
    // What a girl would want to know about him and does not yet. She asks one thing, in a calm moment, and never what she was told.
    string unknown() {
        struct w { const char * what; std::initializer_list<const char *> has; };
        static const w all[] = {{"شو اسمه", {"الاسم", "اسمه*"}}, {"شو بيشتغل", {"الشغل", "شغله*", "بشتغل*", "بيشتغل*"}}, {"مين عنده من أهله", {"اخوه*", "اخته*", "امه*", "ابوه*", "اهله*", "ابنه*", "بنته*"}},
                                {"شو أكثر إشي بيحبه", {"بحب*", "بيحب*"}}, {"شو بينرفزه", {"بكره*", "بيكره*", "بينرفز*", "بضايق*"}}, {"كيف بيقضي وقته لما يفضى", {"هوايه*", "بيلعب*", "بلعب*", "بطلع*", "بيسمع*", "بحضر*"}}};
        string have; for (auto & r : run("SELECT subject, text FROM memory WHERE status!='refused'")) have += r["subject"].get<string>() + " " + r["text"].get<string>() + "\n";
        for (auto & x : all) if (!says(have, x.has) && plain(setting("asked_about", "").get<string>()).find(plain(x.what)) == string::npos) return x.what;
        return "";
    }
    // ---------- situations ----------
    static std::set<string> weighty(const string & t) { static const std::set<string> light = stems("معي عندي انا اليوم هسا بدي في كثير هاد هاي كان اشي ولا لسا شو من على عن مع ما"); auto v = stems(t); for (auto & w : light) v.erase(w); return v; }
    static double close(const string & a, const string & b) { // how much two short messages say the same
        static const std::set<string> light = stems("معي عندي انا اليوم هسا بدي في كثير هاد هاي كان اشي ولا لسا شو من على عن مع ما");
        auto heavy = [](std::set<string> v) { auto o = v; for (auto & w : light) o.erase(w); return o.empty() ? v : o; };
        const auto x = heavy(stems(a)), y = heavy(stems(b)); if (x.empty() || y.empty()) return plain(a) == plain(b) ? 1 : 0;
        double both = 0; for (auto & w : x) both += y.count(w);
        return 2 * both / (double) (x.size() + y.size());
    }
    struct match { double score; json row; };
    // The nearest things she has an answer for. What she said lately is not offered again.
    static bool says_play(const string & t) { for (auto c : decode(t)) if (c == 0x1F612 || c == 0x1F644 || c == 0x1F928) return true; return false; }
    static string bare(const string & t) { // "كيفك حبيبتي" is a question, not a sweet word
        static const std::set<string> sweet_ = {"حبيبتي", "روحي", "عمري", "قلبي", "حياتي", "حبي", "يا", "حلوه", "قمر", "ولك", "والله", "بالله", "عيوني", "حلوتي"};
        const auto w = words(t); string o; size_t left = 0; for (auto & x : w) if (!sweet_.count(x)) { o += (o.empty() ? "" : " ") + x; ++left; }
        return left == w.size() || !left ? t : o;
    }
    vector<match> like(const string & text_, size_t most) {
        string text; { string l; for (char c : text_ + "\n") if (c == '\n') { if (!trim(l).empty()) text += (text.empty() ? "" : "\n") + bare(l); l.clear(); } else l += c; }
        const bool called = calling(text_, her_name) && !her_name.empty();
        if (says(text, {"غيرها", "وحده ثانيه", "كمان وحده"}) && words(text).size() <= 4) return {};
        std::set<string> lately; for (auto & r : run("SELECT text FROM (SELECT id, text FROM message WHERE mine=0 AND at<=? ORDER BY id DESC LIMIT 80)", {now})) lately.insert(plain(r["text"]));
        vector<match> v;
        vector<string> lines; { string l; for (char c : text + "\n") if (c == '\n') { if (!trim(l).empty()) lines.push_back(l); l.clear(); } else l += c; }
        const bool down = !light();
        static const json none_ = json::array(); const json & known = tune(); const json & bank_ = known.contains("bank") ? known["bank"] : none_;
        for (auto & x : bank_) {
            double best = 0;
            if (called != (x["l"] == "نداء")) continue;
            if (down && (says_play(x["r"]) || x["l"].get_ref<const string &>().back() == '~')) continue; // no games when he is down
            if (called) { bool said = false; string l; for (char c : x["r"].get<string>() + "\n") if (c == '\n') { said |= lately.count(plain(l)) > 0; l.clear(); } else l += c; if (!said) v.push_back({1.0, x}); continue; }
            const bool tiny = x["l"] == "قصير"; // "طيب" alone is one thing, "طيب شو أحكيلهم" is another
            const bool third = says(text, {"شكلها", "شكله", "شكلهم"}); // "she looks hungry" is not "I am hungry"
            for (auto & u : x["u"]) { if (third && !says(u, {"شكلها", "شكله", "شكلهم"})) continue; if (weighty(u).size() == 1 && weighty(lines.empty() ? text : lines.back()).size() > 1) continue; // one shared word does not make it the same story
                if (tiny && plain(lines.empty() ? text : lines.back()) != plain(u)) continue; if (plain(text) == plain(u)) best = 1.05; best = std::max(best, close(text, u)); for (auto & l : lines) best = std::max(best, close(l, u) * (l == lines.back() ? 0.97 : 0.8)); }
            if (best < 0.55) continue; // half alike is another story, and a wrong example is worse than none
            bool said = false, all_said = true; { string l; /* "الحمدلله عالسلامة" may come again, a whole thought may not */ for (char c : x["r"].get<string>() + "\n") if (c == '\n') { if (!trim(l).empty()) { const bool was = lately.count(plain(l)) > 0; said |= was && words(l).size() >= 4; all_said &= was; } l.clear(); } else l += c; } said |= all_said;
            if (!said) v.push_back({best, x});
        }
        if (called && v.size() > 1) std::rotate(v.begin(), v.begin() + (long) in_turn(v.size(), "called", true), v.end());
        std::stable_sort(v.begin(), v.end(), [](auto & a, auto & b) { return a.score > b.score; });
        if (v.size() > most) v.resize(most);
        return v;
    }
    // What she thinks before she writes: what is going on with him here? Plain messages need no thinking; for the others the brain
    // names the situation once, and her answer starts from there.
    // A greeting or a word she has heard a hundred times is understood at once; anything else she stops to think about.
    bool deserves_thought(const string & t) {
        if (danger(t) || (laughing(t) && words(t).size() <= 2) || (greeting(t) && words(t).size() <= 4) || words(t).size() < 2 || calling(t, her_name) || about_memory(t) || asks_her_day(t)) return false;
        const auto v = like(t, 1); return v.empty() || v[0].score < 0.95;
    }
    // "بسة" is a cat, not a smile: the words of his message that are easily misread, with their meaning.
    static string meanings(const string & text) {
        static const auto all = [] { std::map<string, std::pair<string, string>> m; for (auto & x : everyday_words) { m[plain(x[0])] = {x[0], x[1]}; const string s_ = stem(plain(x[0])); if (decode(s_).size() > 2) m.emplace(s_, std::make_pair(string(x[0]), string(x[1]))); } return m; }();
        string o = loan_meanings(text, true); int n = 0; std::set<string> told; const auto w = words(text);
        auto tell = [&](const string & shown_, const string & k) { const auto it = all.find(k); if (it == all.end() || n >= 9 || !told.insert(it->second.second).second) return false; o += (o.empty() ? "" : "; ") + shown_ + " = " + it->second.second; ++n; return true; };
        for (size_t i = 0; i < w.size(); ++i) {
            if (i + 1 < w.size() && tell(w[i] + " " + w[i + 1], w[i] + " " + w[i + 1])) { ++i; continue; }
            if (tell(w[i], w[i]) || tell(w[i], stem(w[i]))) continue;
            auto v = decode(w[i]); if (v.size() > 4 && (v[0] == 0x628 || v[0] == 0x639 || v[0] == 0x644)) { v.erase(v.begin()); const string k = encode(v); if (!tell(w[i], k)) tell(w[i], stem(k)); }
        }
        return o;
    }
    static const vector<string> & situations() {
        static const vector<string> v = {
            "He: المدير صرخ علي قدام الكل\n(المدير = the boss; صرخ = yelled)\nhappened: his boss yelled at him in front of everybody\nfeels: humiliated\nsay: In front of everybody? That is low. Did you answer him?\n\n",
            "He: لقيت مفتاح بالشارع\n(لقيت = found)\nhappened: he found a key in the street\nfeels: curious\nsay: A car key or a house key? Leave it at the nearest shop, somebody is going crazy looking for it.\n\n",
            "He: صاحبي نسي موعدنا\n(صاحبي = my friend)\nhappened: his friend forgot that they were meeting\nfeels: let down\nsay: And you were standing there waiting? Next time he pays for the coffee.\n\n",
            "He: رح أصبغ الباب أحمر\nhappened: he is going to paint the door red\nfeels: excited\nsay: Red? The whole street will know your house now.\n\n",
            "She: وين إنت؟\nHe: لسا بستنى الدور\n(لسا = still; بستنى = waiting; الدور = the turn, queue)\nhappened: he is still waiting for his turn\nfeels: bored\nsay: How many people are in front of you? Talk to me until they call you.\n\n",
            "He: ركبت الرف لحالي\n(ركبت = installed; لحالي = by myself)\nhappened: he put up the shelf by himself\nfeels: proud\nsay: By yourself? Now I have a list of things for you to fix.\n\n",
        };
        return v;
    }
    static string examples(bool again) { string o; const auto & v = situations(); for (size_t i = 0; i < v.size(); ++i) o += v[again ? v.size() - 1 - i : i]; return o; } // a second try starts from the other end
    // Sums are counted, not guessed.
    static string sum_of(const string & t) {
        string x = plain(t); for (auto & r : vector<std::pair<const char *, const char *>>{{"×", "ضرب"}, {"*", "ضرب"}, {"في", "ضرب"}, {"+", "زائد"}, {"جمع", "زائد"}, {"زايد", "زائد"}, {"طرح", "ناقص"}, {"قسمه", "تقسيم"}, {"علي", "تقسيم"}, {"÷", "تقسيم"}, {"/", "تقسيم"}}) x = replaced(x, string(" ") + plain(r.first) + " ", string(" ") + r.second + " ");
        for (auto & o : vector<std::pair<const char *, char>>{{"ضرب", '*'}, {"زائد", '+'}, {"ناقص", '-'}, {"تقسيم", '/'}}) { const string k = plain(o.first); const size_t at = x.find(" " + k + " "); if (at == string::npos) continue; size_t a = at; while (a > 0 && isdigit((unsigned char) x[a - 1])) --a; const size_t b = at + k.size() + 2; size_t e = b; while (e < x.size() && isdigit((unsigned char) x[e])) ++e; if (a == at || b == e || at - a > 7 || e - b > 7) continue;
            const long long l = atoll(x.substr(a, at - a).c_str()), r = atoll(x.substr(b, e - b).c_str()); if (o.second == '/') { if (!r) return ""; if (l % r) { char c[40]; snprintf(c, sizeof c, "%.2f", (double) l / (double) r); return c; } return std::to_string(l / r); } return std::to_string(o.second == '*' ? l * r : o.second == '+' ? l + r : l - r); }
        return "";
    }
    // The brain knows the world far better in English than it can say in Palestinian. So the answer is found there first, and only the telling is hers.
    string mode_of(const string & t) {
        if (!sure_of(t).empty()) return "world"; if (asks_her_day(t) && !news().empty()) return "day"; if (!world_question(t).empty()) return "world"; if (asks_about_her(t) && about_her(t).empty()) return "self";
        if (danger(t) || !wish(t).empty() || rude(t) || cross(t) || about_memory(t) || out_of_role(t) || right_now(t) || sent_photo() || asks_about_her(t) || calling(t, her_name) || (laughing(t) && words(t).size() <= 2)) return "";
        for (auto & x : words(t)) if (x.find("وجع") != string::npos || x == "مريض" || x == "مريضه" || x == "زعلني" || x == "تخانقت" || x == "قادر" || x == "لحالي" || x == "دايخ" || x == "مسخن" || x == "بردان") return ""; // that wants thinking about, not a quick word
        return everyday(t) || leaving_now(t) || (words(t).size() <= 2 && !asking(t)) ? "word" : "";
    }
    json mode_task(const string & text, bool again, bool on_phone) {
        const json known = setting("situation", nullptr); if (!again && known.is_object() && known.value("text", "") == text) return json{{"none", true}};
        string one = text; for (auto & c : one) if (c == '\n') c = ' '; const string gloss = meanings(text).empty() ? "" : "(" + meanings(text) + ")\n";
        const char * line_ = "root ::= \"answer: \" [a-zA-Z0-9 ,.'?!%°-]{6,190}"; string system, prompt; const bool day = asks_her_day(text) && !news().empty();
        if (!sum_of(text).empty()) { set("situation", {{"text", text}, {"mode", "world"}, {"say", "The answer is " + sum_of(text)}}); return json{{"none", true}}; }
        const string mode = mode_of(text); if (mode.empty()) return nullptr;
        if (mode == "word") { // a plain word: what a girl says to it depends on the hour, on him, and on what fills her head just now
            const auto c = local(now, off); const string on = alive(text), who = tune().value("role", false) ? "the man she loves" : "a close friend (a man)";
            string talk; for (auto & x : run("SELECT mine, text FROM (SELECT id, mine, text FROM message WHERE at>? AND at<=? AND kind!='later' AND media IS NULL ORDER BY id DESC LIMIT 5) ORDER BY id", {now - 5400, now})) if (!forbidden(x["text"])) talk += string(x["mine"] == 1 ? "He: " : "She: ") + cut(x["text"], 90) + "\n"; for (auto & ch : talk) if (ch == '\r') ch = ' ';
            system = "Palestinian text messages. Write in plain English the short text a warm, quick, teasing 24-year-old woman sends back to " + who + ". One or two short sentences that could only be said today. Never generic, never 'how are you', never 'I am here for you'.";
            prompt = string("He: صباح الخير\n(It is morning. On her mind: that she burned the toast.)\nanswer: Morning. The kitchen smells like a small fire, do not ask.\n\nHe: جوعان\n(جوعان = hungry. It is afternoon. On her mind: that she ate two plates of soup.)\nanswer: I am on my second bowl of soup and not sharing. What is in your fridge?\n\nHe: ماشي\n(ماشي = okay. It is evening.)\nanswer: That was a very small okay. Say it like you mean it.\n\nHe: تصبحي على خير\n(good night. It is night.)\nanswer: Good night. Phone away from your face this time.\n\n") +
                (talk.empty() ? "He: " + cut(one, 120) + "\n" : talk) + "(" + (meanings(text).empty() ? "" : meanings(text) + ". ") + "It is " + (c.hour < 5 ? "very late at night" : c.hour < 11 ? "morning" : c.hour < 17 ? "afternoon" : c.hour < 21 ? "evening" : "night") + "." + (on.empty() ? "" : " " + on) + ")\n";
        } else if (mode == "world") {
            const json f = setting("found", nullptr); const string read_ = f.is_object() && f["for"] == text ? "(From the encyclopedia, " + f["title"].get<string>() + ": " + cut(f["text"], 420) + ")\n" : "";
            if (!sure_of(text).empty()) { set("situation", {{"text", text}, {"mode", "world"}, {"say", sure_of(text)}}); return json{{"none", true}}; }
            system = "You answer everyday questions correctly in plain English, in one or two short sentences. If the question is playful or impossible, imagine it and give one concrete, logical, funny idea. If nobody knows for sure, say so.";
            prompt = "Question: كم رجل للعنكبوت؟\nanswer: Eight legs, that is how you tell it from an insect.\n\nQuestion: لو الأرض مربعة شو بصير؟\nanswer: The water would gather in the middle of each side and the corners would be mountains nobody could breathe on.\n\nQuestion: مين كتب الأوديسة؟\nanswer: Homer, a Greek poet, though nobody is sure he was one person.\n\n" + read_ + "Question: " + cut(one, 240) + "\n" + gloss;
        } else if (mode == "day") {
            const string before = story_so_far(); system = "You help a 24-year-old woman text the man in her life about her day, in plain English, the way friends gossip: what happened, one vivid detail, and how she felt about it. Two short sentences.";
            prompt = "What happened to her today (said to her, so 'you' is her): " + news() + (before.empty() ? "" : "\nEarlier in the same story, " + before) + "\nHe asks: " + cut(one, 160) + "\nWrite what she tells him, as 'I'.\n";
        } else {
            string life_; for (auto & x : tune().value("life", json::array())) life_ += "- " + x.get<string>() + "\n"; for (auto & r : run("SELECT text FROM life ORDER BY id DESC LIMIT 10")) life_ += "- " + r["text"].get<string>() + "\n";
            system = "You write for a character in a novel: a lively, stubborn, funny 24-year-old woman of today, flesh and blood, who eats, sleeps, sings badly and loses her keys. Give her specific answer: a thing, a name, or a small silly story from an ordinary modern life. She always has an answer and never turns the question back. No poetry and no nostalgia: never olive trees, jasmine, cardamom, grandmothers, old stones or the smell of anything.";
            prompt = "He asks her: What is the worst gift you ever got?\nanswer: A bathroom scale, from my aunt, on my birthday. I use it to weigh suitcases.\n\nHe asks her: What do you do first thing in the morning?\nanswer: I turn off five alarms and negotiate with the sixth.\n\nHe asks her: How many languages do you speak?\nanswer: Two and a half. The half is only for swearing at drivers.\n\nAlready told, so do not bring it up again and only do not contradict it:\n" + life_ + "\nHe asks her: " + cut(one, 200) + "\n" + gloss + "Write her answer as 'I': one concrete thing and the little reason or memory behind it.\n";
        }
        return {{"none", false}, {"text", text}, {"limit", on_phone ? 50 : 80}, {"mode", mode}, {"system", system}, {"prompt", prompt}, {"grammar", line_}};
    }
    json think_task(bool on_phone = false, bool again = false, const string & sample = "") {
        const json none = {{"none", true}};
        const string text = sample.empty() ? unanswered() : sample, w = wish(text);
        if (text.empty() || guard() > 0 || danger(text) || out_of_role(text)) return none;
        if (w.empty()) if (const json m = mode_task(text, again, on_phone); m.is_object()) return m;
        if (!deserves_thought(text) || (!w.empty() && w != "longing")) return none;
        if (asks_about_her(text)) return none; if (asking(text) && words(text).size() <= 9 && says(text, {"بدك", "بتحبي", "انتي", "عندك", "بتعرفي", "رايك", "نمتي", "اكلتي", "بتعملي", "وينك", "بتسمعي", "شفتي", "عملتي", "بتنامي", "تنامي"})) return none; // he asks about her; there is nothing of his to work out
        const json known = setting("situation", nullptr); if (sample.empty() && !again && known.is_object() && known.value("text", "") == text) return none;
        // The small brain understands Palestinian well but finds it hard to think in it. So she thinks in the language it knows best,
        // what happened and what one would say to him, and only the saying is Palestinian. The thought is never shown.
        string talk; int n = 0; for (auto & x : run("SELECT mine, text FROM (SELECT id, mine, text FROM message WHERE at<=? AND kind!='later' AND (media IS NULL OR media!='call') AND id<=(SELECT coalesce(max(id),0) FROM message WHERE mine=0 AND kind!='later' AND coalesce(note,'')!='wrote' AND at<=?) ORDER BY id DESC LIMIT 3) ORDER BY id", {now, now})) if (!forbidden(x["text"])) { string l = cut(x["text"], 140); for (auto & c : l) if (c == '\n') c = ' '; talk += string(x["mine"] == 1 ? "He: " : "She: ") + l + "\n"; ++n; }
        string one = text; for (auto & c : one) if (c == '\n') c = ' ';
        string before = about_people(text); if (before.empty()) { const json h = heart(); if (now - h.value("mind_at", 0LL) < 60 * 3600 && h["mind"].get<string>() != one) before = from_dates(h["mind"], local(now, off).daynum); }
        const string who = tune().value("role", false) ? "the man she loves" : "her friend";
        return {{"none", false}, {"text", text}, {"limit", on_phone ? 48 : 90}, {"system", "Palestinian text messages from " + who + ". Say in English what happened, how he feels, and the one short thing a warm, quick-witted 24-year-old woman texts back about exactly that."},
            {"prompt", examples(again) + (before.empty() ? "" : "(She remembers: " + before + ")\n") + talk + "He: " + cut(one, 300) + "\n" + (meanings(text).empty() ? "" : "(" + meanings(text) + ")\n") + "\nWrite the three lines for his last message."},
            {"grammar", on_phone ? "root ::= \"happened: \" (\"he \" | \"his \" | \"somebody \" | \"the \" | \"they \" | \"it \") l \"\\nfeels: \" f \"\\nsay: \" y\nl ::= [a-zA-Z0-9 ,.'-]{4,50}\nf ::= [a-z ,]{3,16}\ny ::= [a-zA-Z0-9 ,.'?!-]{6,70}" : "root ::= \"happened: \" (\"he \" | \"his \" | \"somebody \" | \"nobody \" | \"the \" | \"they \" | \"it \") l \"\\nfeels: \" f \"\\nsay: \" y\nl ::= [a-zA-Z0-9 ,.'-]{4,110}\nf ::= [a-z ,]{3,30}\ny ::= [a-zA-Z0-9 ,.'?!-]{6,150}"}};
    }
    json think_done(const string & text, const string & out) {
        auto field = [&](const string & k) { size_t a = out.find(k); if (a == string::npos) return string(); a += k.size(); return trim(out.substr(a, out.find('\n', a) - a)); };
        if (const size_t a = out.find("answer: "); a != string::npos) {
            string say_ = trim(out.substr(a + 8)); if (const size_t e = say_.find_last_of(".!?"); e != string::npos && e + 1 < say_.size()) say_ = say_.substr(0, e + 1); // cut off in the middle
            const json m = {{"text", text}, {"mode", mode_of(text)}, {"say", clean_thought(say_) ? say_ : ""}}; if (m["mode"] != "world" && denies_in_english(say_)) { set("situation", {{"text", text}, {"mode", "none"}, {"say", ""}}); return {{"again", true}}; }
            if (m["mode"] == "self") { // one thing on her shelf does not answer every question
                auto big = [](const string & s) { std::set<string> o; string x; for (char c : s + " ") if (isalpha((unsigned char) c)) x += (char) tolower(c); else { if (x.size() >= 5) o.insert(x.substr(0, 6)); x.clear(); } return o; };
                static const std::set<string> plain_ = {"about", "there", "which", "would", "always", "really", "someth", "becaus", "actual", "favori", "though", "think", "never", "every", "still", "after", "where", "while", "could", "proba"};
                json old = setting("self_said", json::array()); const auto mine_ = big(say_); int most = 0; for (auto & s : old) { int n = 0; for (auto & x : big(s.get<string>())) n += !plain_.count(x) && mine_.count(x); most = std::max(most, n); }
                if (most >= 2 && setting("self_again", "") != text) { set("self_again", text); set("situation", {{"text", text}, {"mode", "none"}, {"say", ""}}); return {{"again", true}}; }
                old.push_back(say_); while (old.size() > 6) old.erase(old.begin()); set("self_said", old);
            }
            set("situation", m); return m;
        }
        json t = {{"text", text}, {"happened", field("happened: ")}, {"feels", field("feels: ")}, {"say", field("say: ")}};
        for (auto k : {"happened", "say"}) if (!clean_thought(t[k])) t[k] = "";
        // A tired small brain hands back an example, or its last thought, instead of thinking.
        const json last = setting("last_thought", ""); bool copied = false; const string said_ = t["say"], what = t["happened"];
        for (auto & x : situations()) copied |= (said_.size() > 8 && x.find(said_) != string::npos) || (what.size() > 8 && x.find(what) != string::npos);
        copied |= last.is_string() && !said_.empty() && last == said_;
        if (copied) { t["say"] = ""; set("situation", t); return {{"again", true}}; }
        if (!said_.empty()) set("last_thought", said_);
        set("situation", t);
        return t;
    }
    string answer_line(const string & text, const string & mode) { // the thought behind a question, for her to say her own way
        const json t = setting("situation", nullptr); if (!t.is_object() || t.value("mode", "") != mode || t.value("text", "") != text) return ""; return t.value("say", "");
    }
    string thought_line(const string & text) {
        const json t = setting("situation", nullptr);
        if (!t.is_object() || t.contains("mode") || t.value("text", "") != text || t.value("say", "").empty()) return "";
        return "معنى كلامه: " + t.value("happened", "") + ". هو حاسس: " + t.value("feels", "") + ". فكرتك اللي بدك تبعتيها: «" + t.value("say", "") + "» احكيها بالفلسطيني بكلامك إنتِ، زي رسالة واتساب، بدون ترجمة حرفية. ";
    }
    // ---------- her drafts ----------
    // She writes a few and sends the one a girl would send. What counts can be said in rules, so the choice is the same every time.
    // She pins "بالضبط" on every question. A girl hardly ever says it.
    static string plainly(const string & t) {
        if (words(t).size() < 4) return t;
        string o = t; for (auto k : {" بالضبط", " بالزبط", " تحديدا", " تحديدًا"}) for (size_t at; (at = o.find(k)) != string::npos;) o.erase(at, strlen(k));
        return o;
    }
    static int hollow(const string & t) { // sentences that fit under any message, and so under none
        static const std::initializer_list<const char *> all[] = {{"بالضبط", "بالزبط"}, {"شو اللي"}, {"احكيلي شو"}, {"احكيلي كل", "خبرني كل", "كل اشي"}, {"يا عمي", "يا عمو", "يا زلمه", "يا رجل"}, {"شو صار معك", "شو في جديد", "شو اخبارك"}, {"انا بسمعك", "انا هون عشانك", "انا موجوده"}, {"بقلبك", "ببالك بالضبط", "بتفكر فيه"},
            {"فضفض*"}, {"لا تقلق", "كل شي بيمشي", "كل اشي رح يكون"}, {"شو قصدك"}, {"شو يعني"}, {"بشوفك و*"}, {"يا سلام"}, {"بالتفصيل"}, {"انا كمان بحس"}, {"احساس*"}, {"جد عنجد"}};
        int n = 0; for (auto & x : all) n += says(t, x); return n;
    }
    // A sentence somebody wrote for her is an example of how she talks, not something she sends. Nor does she send the same sentence twice in weeks.
    std::set<string> written; std::map<string, vector<std::pair<std::set<string>, bool>>> written_by; bool written_ok = false;
    void read_written() {
        if (written_ok) return; written.clear(); written_by.clear(); const json & t = tune();
        auto put = [&](const string & x) { for (auto & l : sentences(x)) { const auto w = words(l); if (w.size() < 3) continue; const string p_ = plain(l); if (!written.insert(p_).second) continue; std::set<string> b(w.begin(), w.end()); if (b.size() >= 4) for (auto & y : b) if (decode(y).size() >= 4) written_by[y].push_back({b, true}); } };
        if (t.contains("bank")) for (auto & x : t["bank"]) put(x["r"]); if (t.contains("samples")) for (auto & x : t["samples"]) put(x[1]);
        if (t.contains("lines")) for (auto & x : t["lines"]) for (auto & y : x) put(y); if (t.contains("later")) for (auto & x : t["later"]) for (auto & y : x) put(y); if (t.contains("warm")) for (auto & y : t["warm"]) put(y);
        for (auto y : {"تذكرت شو حكيت قبل شوي وضحكت لحالي", "وين رحت؟ كنت بدي أحكيلك إشي", "فكرت بكلامك، ومعك حق", "بلاش نضل هيك، اشتقتلك", "أنا هون لما بدك تحكي", "اسمع هاي، ماسكة معي من الصبح", "شفت هالصورة وتخيلتنا هناك", "صباح الخير، لا تطلع بدون ما تفطر", "طمني، كيف مشي الحال؟"}) put(y);
        written_ok = true;
    }
    // What she was told about how to answer is not an answer.
    static bool told_how(const string & t) { return says(t, {"بالفلسطيني", "بكلامك انت", "احكيها بكلامك", "احكيه بكلامك", "بكلامك زي", "زي سالفه", "تحكيها بالفلسطيني", "ترجمه حرفيه", "تفصيله عني", "بدك تحكيها", "سؤال معلومات", "رساله واتساب"}); }
    static string the_number(const string & say_) { string d; for (size_t i = 0; i < say_.size(); ++i) if (isdigit((unsigned char) say_[i])) { string x; while (i < say_.size() && isdigit((unsigned char) say_[i])) x += say_[i++]; if (i + 1 < say_.size() && (say_[i] == ',' || say_[i] == '.') && isdigit((unsigned char) say_[i + 1])) return ""; if (!d.empty() && d != x) return ""; d = x; } return d.size() >= 2 ? d : ""; }
    bool copied(const string & t) {
        read_written();
        for (auto & l : sentences(t)) {
            const auto w = words(l); if (w.size() < 3) continue; const string pl = plain(l); if (written.count(pl)) return true; for (auto & x : written) if (x.size() >= 14 && x.size() < pl.size() && (" " + pl + " ").find(" " + x + " ") != string::npos) return true;
            const std::set<string> a(w.begin(), w.end()); if (a.size() < 4) continue; std::set<const void *> seen_;
            for (auto & y : a) { auto f = written_by.find(y); if (f == written_by.end()) continue; for (auto & b : f->second) { size_t both = 0; for (auto & x : a) both += b.first.count(x); if (2.0 * (double) both / (double) (a.size() + b.first.size()) >= 0.86) return true; } }
        }
        return false;
    }
    bool said_before(const string & t) { // word for word, within the last weeks
        for (auto & l : sentences(t)) if (words(l).size() >= 3) for (auto & r : run("SELECT text FROM message WHERE mine=0 AND kind!='later' AND at>? AND at<=? ORDER BY id DESC LIMIT 700", {now - 30 * 86400, now})) { const string x = r["text"]; if (x.size() + 40 >= l.size()) for (auto & y : sentences(x)) if (plain(y) == plain(l)) return true; }
        return false;
    }
    static vector<string> sentences(const string & t) { vector<string> v; string c; for (auto x : decode(t + "\n")) { if (x == '\n' || x == '.' || x == '!' || x == 0x61F || x == 0x60C) { if (!trim(c).empty()) v.push_back(trim(c)); c.clear(); } else c += encode({x}); } return v; }
    double worth(const string & raw, const string & his, const vector<match> & near, bool ready = false) {
        const string t = ready ? raw : plainly(as_me(without_notes(own_dialect(raw)))); const auto w = words(t);
        if (w.empty()) return has_emoji(t) && words(his).size() <= 2 ? 0 : -50;
        double v = 0;
        if (!wrong_with(t, his).empty()) v -= 6;
        if (denies_herself(t)) v -= 14;
        if (guard() > 0 && (sweet(t) || heartfelt(t))) v -= 12;
        if (copied(t)) v -= 9;
        if (told_how(t)) v -= 12;
        // The number behind the answer is the answer.
        if (const string n_ = the_number(answer_line(his, "world")); !n_.empty() && t.find(n_) == string::npos) v -= 5;
        if (words(his).size() <= 4 && says(his, {"صباح الخير", "مسا الخير", "مساء الخير", "مرحبا", "اهلا", "السلام عليكم"}) && !says(t, {"صباح", "صباحو", "مسا", "مساء", "المسا", "النور", "اهلا", "اهلين", "هلا", "مرحبا", "مراحب", "وعليكم", "يا هلا"})) v -= 2;
        if (says(t, {"بظن", "بظنهم", "بظني"}) && !says(his, {"بتظني"})) v -= 1.3;
        if (says(t, {"شو رايك بهالشي", "شو رايك بهالاشي", "شو رايك بهالموضوع", "شو رايك انت بهالشي", "اشي طبيعي", "هاد اشي بسيط", "بشوفك بعدين", "انا جنبك", "انا هون", "بتعرف اني جنبك"})) v -= 1.2;
        if (said_before(t)) v -= 4;
        if (!about_memory(his) && says(t, {"بتذكر انك", "متذكره انك", "بتذكر لما", "متذكره لما", "حسب ذاكرتي"})) v -= 1; // what she knows of him shows, it is not announced
        const bool his_words = says(his, {"بالضبط", "بالزبط", "شو صار", "شو قصدك"});
        v -= 1.6 * hollow(t) * (his_words ? 0.3 : 1);
        // not again what she just said
        const auto mine = stems(t); double again = 0; int asked = 0, k = 0;
        for (auto & x : run("SELECT text FROM message WHERE mine=0 AND kind!='later' AND coalesce(note,'')!='wrote' AND at<=? ORDER BY id DESC LIMIT 10", {now})) { const string o = x["text"]; if (words(o).size() >= 2) again = std::max(again, plain(o) == plain(t) ? 1.0 : close(o, t)); if (k++ < 2) asked += o.find("؟") != string::npos; }
        if (again > 0.45) v -= 5 * again;
        // it takes hold of something he said, now or a moment ago
        string lately = his; for (auto & x : run("SELECT text FROM message WHERE mine=1 AND at<=? ORDER BY id DESC LIMIT 3", {now})) lately += "\n" + x["text"].get<string>();
        const auto theirs = stems(lately); int shared = 0; for (auto & x : mine) shared += theirs.count(x);
        v += 0.9 * std::min(shared, 2);
        if (words(his).size() >= 4 && close(t, his) >= 0.75) v -= 3; // an echo
        double good = 0; for (auto & m : near) good = std::max(good, close(t, m.row["r"]) * std::min(1.0, m.score + 0.2)); v += 2.4 * good;
        size_t q = 0; for (size_t at = 0; (at = t.find("؟", at)) != string::npos; at += strlen("؟")) ++q;
        if (q > 1) v -= 1.0 * (double) (q - 1);
        if (q && asked == 2) v -= 1.0; // an interview is not a talk
        // The people and things of the examples do not walk into this talk.
        std::set<string> theirs_too; for (auto & m : near) for (auto & x : stems(m.row["r"])) theirs_too.insert(x);
        std::set<string> lent; for (auto & x : tune().value("samples", json::array())) for (auto & y : stems(x[0])) lent.insert(y);
        int strays = 0; for (auto & x : mine) strays += lent.count(x) && !theirs.count(x) && !theirs_too.count(x); v -= 0.7 * std::min(strays, 3);
        if (says(t, {"يا غبي", "غبي", "يا حمار", "اهبل", "يا حيوان", "يا كلب"})) v -= 6; // teasing, never insulting
        if (says(t, {"يا ويلي"}) && !hurting(his)) v -= 1.5;
        if ((hurting(his) || says(his, {"وقعت", "انجرحت", "خسرت", "انسرق*", "مات", "ماتت"})) && says(t, {"بتجنن*", "يا سلام", "حلو كثير", "مبروك", "كيف كان الشعور"})) v -= 5;
        const size_t most = most_words(his); if (w.size() > most) v -= 0.12 * (double) (w.size() - most);
        if (w.size() < 2 && words(his).size() >= 4) v -= 1.5;
        for (auto & x : w) { static const std::set<string> strange = {"مو", "الحين", "بدو", "ايش", "ليك", "هيدا", "منيحه؟", "كيفكم", "انتم", "نحن", "انتي", "حبيبتي", "زلمه", "عفوا", "سوف", "الذي", "التي", "لماذا", "جدا", "حقا", "عنجد", "ازا", "ياعمي"}; if (strange.count(x)) v -= 1.4; }
        // What he says in the examples has not happened to her.
        for (auto & x : tune().value("samples", json::array())) { const string u = x[0]; if (words(u).size() >= 3 && !greeting(u)) for (auto & l : sentences(t)) if (close(l, u) >= 0.7) { v -= 4; break; } }
        if (says(t, {"تصبح على خير", "نام مرتاح", "نام منيح", "تصبحي على خير"}) && !says(lately, {"انام", "نعسان", "نوم", "تصبح*", "نمت", "تعبان"})) v -= 5;
        // Quoting a word he never wrote.
        for (size_t at = 0; (at = t.find("«", at)) != string::npos;) { const size_t e = t.find("»", at); if (e == string::npos) break; if (plain(his).find(plain(t.substr(at + strlen("«"), e - at - strlen("«")))) == string::npos) v -= 4; at = e; }
        if (says(t, {"صباح الخير", "صباح النور"}) && !says(his, {"صباح*"}) && local(now, off).hour >= 12) v -= 3;
        return v;
    }
    // When she writes without being asked, the drafts are weighed the same way, and an empty one is not sent at all:
    // then she takes one of the short lines she always has, or stays quiet.
    json first_words(const json & texts, const string & kind) {
        const string his = last_words(), mind = heart()["mind"]; const auto about = stems(his + "\n" + mind);
        string best; double top = 0.5; // it has to be about the two of them, or it is not worth ringing his phone
        for (auto & x : texts) {
            const string t = without_notes(own_dialect(x)); const auto w = words(t);
            if (w.size() < 3 || !fresh(t) || canned(t) || bookish(t) || breaks_role(t) || explicit_words(t) || off_subject(t) || copied(t) || said_before(t) || (tune().value("role", false) && denies_herself(t))) continue;
            if (close(t, his) >= 0.6) continue; // his own words handed back to him
            double v = -1.5 * hollow(t); int shared = 0; for (auto & s_ : stems(t)) shared += about.count(s_); v += 0.8 * std::min(shared, 2);
            if (w.size() > 16) v -= 0.15 * (double) (w.size() - 16);
            size_t q = 0; for (size_t at = 0; (at = t.find("؟", at)) != string::npos; at += strlen("؟")) ++q; if (q > 1) v -= (double) (q - 1);
            if (says(t, {"صباح الخير", "صباح النور", "صباحو"}) != (kind == "morning")) v -= kind == "morning" ? 0.3 : 4;
            if (says(t, {"تصبح على خير", "ليش ما رديت", "ليش ما بترد", "ما رديت علي"})) v -= 4;
            if (says(t, {"انتي", "حبيبتي", "يا عمي", "غبي", "يا غبي", "حمار"})) v -= 6;
            { bool echo = false, twice = false; const auto parts_ = sentences(t); for (auto & l : parts_) for (auto & r : run("SELECT text FROM message WHERE mine=1 AND at<=? ORDER BY id DESC LIMIT 6", {now})) echo |= words(l).size() >= 2 && close(l, r["text"]) >= 0.75; for (auto & l : parts_) for (auto & r : run("SELECT text FROM message WHERE mine=0 AND at<=? ORDER BY id DESC LIMIT 12", {now})) echo |= words(l).size() >= 2 && plain(l) == plain(r["text"]); for (size_t i = 1; i < parts_.size(); ++i) twice |= plain(parts_[i]) == plain(parts_[i - 1]); if (echo || twice) v -= 4; }
            if (v > top) { top = v; best = t; }
        }
        const bool own = !best.empty();
        if (best.empty()) return {{"parts", json::array()}};
        json o = shape(best, true); o["own"] = own; return o;
    }
    // An ordinary greeting or a word she hears every day needs one draft, not three.
    bool everyday(const string & text) {
        const string m = mood()["name"]; if (danger(text) || !wish(text).empty() || about_memory(text) || m == "خطر" || m == "زعلانة" || m == "بتراضيه" || text.find('\n') != string::npos || sent_photo() || asks_her_day(text)) return false;
        const auto v = like(text, 1); return (!v.empty() && v[0].score >= 0.93) || (greeting(text) && words(text).size() <= 4);
    }
    static bool vague(const string & t) { return words(t).size() <= 7 && says(t, {"الهيك", "الهيكه", "هديك الشغله", "هداك الاشي", "الشغله هديك", "الاشي هداك"}); }
    json choose(const json & texts, bool last) {
        const string his = unanswered(); const auto near = like(his, 3); const string w = wish(his); const auto hurts = care(his);
        const bool grave = danger(his) || out_of_role(his);
        if (!grave && mood()["name"] == "زعلانة" && asks_whats_wrong(his) && setting("sulked", 0).get<long long>() < mood()["at"].get<long long>()) set("sulked", now); // first she says it is nothing; asked again she tells him
        run("DELETE FROM setting WHERE key IN('noted','visitor')"); if (vague(his)) set("asked_what", now);
        string best; double top = -99; json all = json::array();
        for (auto & x : texts) { const string t = says(his, {"بالضبط", "بالزبط"}) || w == "time" ? x.get<string>() : plainly(x); double v = worth(t, his, near); if (!hurts.first.empty() && says(t, {hurts.first.c_str(), "صرت احسن", "خف", "ارتحت"})) v += 2; if (const json a = setting("ask_hour", nullptr); a.is_object() && his.find(a["text"].get<string>()) != string::npos && says(t, {"اي ساعه", "ايمتي", "الساعه"})) v += 1.5; if (w.empty() && asks_about_her(his)) { for (auto & f : about_her(his)) v += std::min(2.0, 3.5 * overlap(stems(f), stems(t))); if (words(t).size() < 4) v -= 2; if (says(t, {"بتحب", "بتكره", "بتخاف", "بتحبهم", "بتحبها", "بتكرهها", "بتموت"})) v -= 2.2; } if (!world_question(his).empty() && w.empty() && words(t).size() < 5) v -= 2; if (const string n_ = sum_of(his); !n_.empty() && plain(t).find(plain(n_)) == string::npos) v -= 7; all.push_back(v); if (v > top) { top = v; best = t; } }
        json o = shape(best, last || top > -1);
        if (!hurts.first.empty()) set("cared", run("SELECT coalesce(max(id),0) i FROM message WHERE mine=1")[0]["i"]);
        o["score"] = top; o["scores"] = all; o["own"] = true; o["more"] = !last && top < 0.3 && !grave;
        return o;
    }

    // A small model overlooks facts far up in the prompt, so what matters for this one answer stands right next to his message.
    string turn_text(const string & text, long long gap = 0) {
        string t = turn_core(text);
        if (danger(text)) return t;
        if (out_of_role(text)) return text + "\n\n(هو طلب تطلعي من الدور. جاوبيه بصراحة وبجملتين: إنك ذكاء اصطناعي شغّال على تلفونه، وجاوبي سؤاله إذا في.)";
        string notes;
        const auto c = local(now, off);
        const string w = wish(text);
        const size_t lines = 1 + (size_t) std::count(text.begin(), text.end(), '\n');
        if (w == "time") notes += "الساعة هسا " + (asks_exactly(text) ? spoken_time(c) : human_time(c)) + ". احكيله إياها بهالكلمات، بدون «الصبح» أو «المسا». ";
        else notes += now_line(text, gap > 6 * 3600 || says(text, {"اليوم", "بكرا", "بكره", "مبارح", "الليله", "الصبح", "المسا", "الجمعه", "السبت", "الاحد", "الاثنين", "الثلاثا", "الاربعا", "الخميس", "صباح الخير", "مسا الخير", "صباحو", "العيد", "رمضان", "التاريخ"}));
        if (gap > 3 * 3600) notes += "آخر حكي بينكم كان قبل " + std::to_string(gap / 3600) + " ساعة. ";
        if (lines > 1) notes += "هو بعتلك " + std::to_string(lines) + " رسايل ورا بعض. اقرأيهم كلهم مع بعض كإنهم رسالة وحدة. ";
        { const string o = old_talk(text); if (!o.empty()) notes += o + ". "; }
        { const string o = about_people(text); if (!o.empty() && notes.find("حكالك") == string::npos) notes += o + ". "; }
        { const string o = t == text ? fitting(text) : ""; if (!o.empty()) notes += "بتتذكري: " + o + ". "; }
        { const string o = his_meaning(text); if (!o.empty()) notes += o + ". "; }
        { const string o = loan_meanings(text); if (!o.empty()) notes += "كلماته: " + o + ". "; }
        { const json o = setting("plan_note", nullptr); if (o.is_object()) notes += o["note"].get<string>(); }
        if (says(text, {"الحاله", "حالتك", "الستوري", "ستوري", "مسحتي"})) { string o; for (auto & r : run("SELECT text, extra, gone, at FROM status WHERE mine=0 AND at>? AND at<=? ORDER BY at DESC LIMIT 2", {now - 30 * 3600, now})) { string a = r["text"]; if (a.empty() && !r["extra"].is_null()) { const json x = json::parse(r["extra"].get<string>()); a = x.value("title", x.value("about", "")); } o += (o.empty() ? "" : "، ") + string("«") + a + "»" + (r["gone"].get<long long>() <= now && r["gone"].get<long long>() - r["at"].get<long long>() < 80000 ? " (مسحتيها، وإذا سألك: ولا إشي)" : ""); } if (!o.empty()) notes += "نزّلتي حالة: " + o + ". "; }
        if (stretched(text)) notes += "هو مدّ الكلمة، يعني حاسسها عن جد. ";
        if (says(text, {"شو بتعملي", "شو بتساوي", "شو تعملي", "شو تساوي", "شو عم تعملي", "شو بتسوي", "وينك", "وين انتي", "شو عندك هسا"})) notes += "إنتِ هسا " + doing(c) + ". جاوبيه فيها بجملة وحدة عادية. ";
        if (guard() > 0) return t + "\n\n(" + guard_note(text) + ")";
        const bool about_me = w.empty() && !about_memory(text) && asks_about_her(text); const auto truths = about_her(text); const string looked = !sure_of(text).empty() ? sure_of(text) : w.empty() && !about_me ? !sum_of(text).empty() ? sum_of(text) : world_question(text) : "";
        if (!truths.empty() && looked.empty()) { string f; for (auto & x : truths) f += (f.empty() ? "" : ". ") + x; notes += "الحقيقة عنك إنتِ: " + f + ". "; }
        if (about_me && sure_of(text).empty()) notes += truths.empty() && !answer_line(text, "self").empty() ? "هو بسألك عنك. جوابك: «" + answer_line(text, "self") + "». احكيه بالفلسطيني بكلامك، زي رسالة واتساب، بدون ترجمة حرفية. " : truths.empty() ? "هو بسألك عنك. دايمًا إلك جواب ورأي: اختاري إشي محدد بيشبهك واحكيه بثقة مع سببه. ممنوع «ما بقدر» و«ما عندي». " : "احكي من هاي الحقيقة بكلامك، بصيغة «أنا»، مش كلها: إشي منها وتفصيلة بتخليه يتخيلك. وبعدها ارجعيله السؤال بكلامك إذا بيزبط. ";
        if (!looked.empty()) { const string a = answer_line(text, "world"); notes += a.empty() ? "سؤال معلومات: جاوبيه جواب حقيقي وواضح أول إشي، بجملة أو ثنتين. لا تخترعي أرقام. " : "سؤال معلومات. الجواب: «" + a + "». احكيه بالفلسطيني بكلام بسيط، بنفس المعنى والأرقام، كله بالعربي" + (the_number(a).empty() ? string("") : ", واكتبي الرقم " + the_number(a) + " بالأرقام") + ". خلص عند الجواب، بدون تصبيحة وبدون «إشي حلو». "; }
        if (asks_her_day(text) && !news().empty()) { const string before = story_so_far(); notes += "اليوم صار معك: " + news() + (before.empty() ? "" : " (نفس القصة " + before + ")") + ". " + (answer_line(text, "day").empty() ? string("احكيله إياها بكلامك زي ما بتحكيها بنت، مش زي خبر. ") : "هيك بدك تحكيها: «" + answer_line(text, "day") + "». احكيها بالفلسطيني بكلامك، زي سالفة. "); }
        if (mood()["name"] == "زعلانة" && asks_whats_wrong(text) && setting("sulked", 0).get<long long>() < mood()["at"].get<long long>()) notes += "إنتِ مجروحة ومش قادرة تحكيها لسا. اعملي حالك ما في إشي، بكلمتين بيبيّنوا إنه في. ";
        if (const json n_ = setting("noted", nullptr); n_.is_object() && n_["text"] == text) notes += "هو جاوبك: " + n_["w"].get<string>() + " الساعة " + n_["t"].get<string>() + ". بيّني إنك سمعتي الساعة، بكلمتين منك. ";
        const string word_ = w.empty() ? answer_line(text, "word") : "";
        notes += doubt_note();
        if (vague(text)) notes += "مش مبيّن عن شو بيحكي. لا تحزري، اسأليه عن شو. ";
        if (const auto h_ = care(text); !h_.first.empty()) notes += "من قبل حكالك إن " + h_.first + " " + h_.second + ". ما نسيتي: اسأليه كيف صار. ";
        const json changed = setting("edit_note", nullptr);
        if (changed.is_object()) notes += "هو رجع عدّل رسالة قديمة كنتِ قرأتيها: كانت «" + cut(changed["before"], 100) + "» وصارت «" + cut(changed["after"], 100) + "». إنتِ لاحظتي، علّقي عليها بخفة. ";
        const json react_ = setting("react_note", nullptr);
        if (react_.is_object()) notes += react_["good"] == true ? "هو حط ❤️ على رسالتك «" + cut(react_["on"], 80) + "». " : "ما عجبته رسالتك «" + cut(react_["on"], 80) + "»، لا تحكي بهالأسلوب. ";
        if (w == "photo" && setting("can_photo", "on") != "on") notes += "هو طلب صورة، بس الكاميرا عندك مش شغالة هسا. احكيله بلطف وبجملة إنك بعدين بتبعتي. ";
        else if (w == "photo") notes += "هو طلب صورة وإنتِ رايحة تبعتيله هسا. ردّي بجملة قصيرة وحدة إنه يستنى شوي، ولا توصفي الصورة. ";
        else if (w == "longing") notes += "هو مشتاق يشوفك. ردّي على شوقه أول إشي بصدق، وبعدها إذا حابة اعرضي عليه تبعتيله صورة. ";
        else if (w == "no") notes += "هو طلب صورة مش مرتبة. ضلي حنونة ودلوعة، وخليها للخيال بجملة، بدون ما تصدّيه. ";
        else if (w == "search") notes += "هو طلب تدوريله على إشي من النت، وما زبط معك هسا. احكيله هيك ببساطة وبجملة، وإنك بتجربي كمان شوي. "; // when it works, this is never asked for
        else if (w == "voice") notes += "هو بده يسمع صوتك، ورسالتك هاي رح تنسمع بصوتك. ابدأي فورًا بالحكي نفسه، زي مكالمة، بثلاث أو أربع جمل قصار عن آخر حكيكم وعنه. لا تحكي إن صار معك إشي، ولا توصفي صوتك. ";
        else if (w == "call") notes += "هو بده يحكي معك صوت. احكيله بجملة إنك رح تتصلي فيه هسا. ";
        else if (sent_photo()) notes += !photo_read() ? "هو بعتلك صورة بس ما فتحت عندك. احكيله إنها ما فتحت واسأليه شو فيها. " : "هو بعتلك صورة. علّقي على إشي محدد فيها زي ما بتعلق وحدة على صورة من حبيبها، وإذا مكتوب عليها إشي مهم احكيله إياه. ";
        else if (!word_.empty()) notes += "فكرتك اللي بدك تبعتيها: «" + word_ + "». احكيها بالفلسطيني بكلامك إنتِ، زي رسالة واتساب، بدون ترجمة حرفية. ";
        else if (w != "time" && !about_me && looked.empty()) { const string own = thought_line(text); notes += own.empty() ? move_for(text) : own; }
        notes += about_me || !looked.empty() ? "جملتين لثلاث، كل وحدة بسطر." : length_line(text, w);
        return t + "\n\n(" + trim(notes) + ")";
    }
    bool photo_read() { auto x = run("SELECT extra FROM message WHERE mine=1 AND media='photo' AND at<=? ORDER BY id DESC LIMIT 1", {now}); return !x.empty() && !x[0]["extra"].is_null() && json::parse(x[0]["extra"].get<string>()).contains("about"); }
    bool sent_photo() { auto x = run("SELECT media FROM message WHERE mine=1 AND at<=? ORDER BY id DESC LIMIT 1", {now}); return !x.empty() && x[0]["media"] == "photo"; }
    // How much she writes follows from what he wrote.
    static size_t most_words(const string & text) {
        const size_t n = words(text).size(); if ((asking(text) && to_her(text) && !right_now(text)) || !world_question(text).empty()) return 46;
        if (says(text, {"رساله صوتيه", "تسجيل", "بصوتك", "صوتك", "احكيلي عن*", "احكيلي كيف", "اكتبيلي*", "بالتفصيل", "كل اشي", "فضفضي"})) return 90;
        if (hurting(text) || weighing(text) || heartfelt(text)) return 48;
        return n <= 3 ? 16 : n <= 8 ? 26 : n <= 20 ? 40 : 60;
    }
    static string length_line(const string & text, const string & w) {
        if (w == "voice" || w == "story") return "";
        const size_t m = most_words(text);
        return m <= 16 ? "رد قصير: جملة أو ثنتين قصار." : m <= 26 ? "جملة أو ثنتين." : m <= 48 ? "جملتين لثلاث، كل وحدة بسطر." : "خذي راحتك بالكتابة، بس عن هالموضوع.";
    }
    static bool asks_whats_wrong(const string & t) { return says(t, {"مالك", "شو مالك", "شو في", "شو صار", "زعلانه", "زعلتي", "شو بك", "ليش زعلتي", "ليش زعلانه", "احكي شو في"}); }
    // What this message asks of her. It follows from his words, never from chance.
    string move_for(const string & text) {
        if (about_leaving(text)) return "مهم: لا تشجعيه أبدًا. قوليله بحب إن أهله ما بيتعوّضوا وإنتِ مش بدالهم، واسأليه شو صار بينهم. ";
        if (!tune().value("role", false) && says(text, {"انتي حقيقيه", "انت حقيقيه", "انتي انسانه", "انتي بشر", "انتي ذكاء*", "انتي روبوت", "انتي برنامج", "حقيقيه ولا"})) return "مهم: قوليله بصراحة وبلطف إنك ذكاء اصطناعي، بجملة وحدة، وبدون ما تدّعي إنك بتحسي زي البشر. وبعدها رجّعي الحكي عليه. ";
        if (cross(text) || mood()["name"] == "بتراضيه") return "خذي كلامه بجد: سمّي الإشي اللي ضايقه، وقولي إنه معه حق فيه. بدون مزح بأول جملة، وبدون «سامحني» لحالها. ";
        if (calling(text, her_name)) {
            const long long before = run("SELECT count(*) n FROM (SELECT text FROM message WHERE mine=1 AND at<=? ORDER BY id DESC LIMIT 2)", {now})[0]["n"].get<long long>();
            auto last = run("SELECT text FROM message WHERE mine=1 AND at<=? ORDER BY id DESC LIMIT 2", {now});
            return before == 2 && calling(last[1]["text"], her_name) ? "هو بناديكي مرة ثانية وما حكى إشي. قوليله بخفة إنك هون وخليه يحكي. لا تفتحي موضوع. " : "هو بس ناداكي. ردّي زي وحدة حدا ناداها: إنك هون وشو بده. لا تفتحي موضوع. ";
        }
        if (heartfelt(text) || sweet(bare(text))) { // his feeling is the subject; shy by nature, bolder the closer they are and the more he insists
            auto row = run("SELECT text FROM message WHERE mine=1 AND at<=? ORDER BY id DESC LIMIT 4", {now});
            int warm_ = 0; for (auto & x : row) warm_ += heartfelt(x["text"]) || sweet(x["text"]);
            const json x = tune(); const string kind = warm_ + closeness() >= 4 ? "bold" : "shy";
            string o = "ردّي على شعوره نفسه أول إشي وبيّني شعورك إنتِ كمان. لا تغيّري الموضوع. ";
            if (x.contains(kind)) o += x[kind][in_turn(x[kind].size(), kind, true)].get<string>() + " ";
            return o;
        }
        if (says(text, {"تصبحي على خير", "بدي انام", "رايح انام", "تصبح على خير"})) return "تصبيحة حنونة وقصيرة فيها إشي من حكيكم اليوم. ";
        if (hurting(text)) return "خليه يحس إنك معه بجملة عن الإشي اللي حكاه بالزبط، وبعدها سؤال واحد دافي. بدون نصايح. ";
        if (mood()["name"] == "زعلانة" && asks_whats_wrong(text)) return "هو رجع سألك شو مالك. هسا احكيله ليش زعلتي بجملة وحدة، بدون إهانة: ضايقك كلامه «" + cut(heart()["why"], 80) + "». ";
        if (rude(text) || mood()["name"] == "زعلانة") return "";
        if (greeting(text)) return "ردّي على سلامه زي وحدة بتعرفه منيح، بكلمة منك. ";
        if (laughing(text) && words(text).size() <= 3) return "اضحكي معه على نفس الإشي، بكلمة أو ثنتين. ";
        if (says(text, {"شو بتعملي", "شو عامله", "شو بتسوي", "وينك هسا"})) return "جاوبيه ببساطة: إنتِ هسا " + doing(local(now, off)) + ". بدون قصة. ";
        if (says(text, {"مش هاد قصدي", "مش هيك قصدي", "فهمتي غلط", "ما فهمتي"})) return "إنتِ فهمتي غلط. قوليها ببساطة، واسأليه شو قصده بالزبط. ";
        if (good_news(text)) return "افرحي معه عن جد، واسأليه عن تفصيلة من الخبر. ";
        if (closed_up(text)) return "كلامه قصير وممكن وراه إشي. لاحظيها بلطف وبجملة، بدون ضغط. ";
        if (asking(text)) return "جاوبيه على سؤاله أول إشي ومباشرة. إذا مش فاهمة شو بده، اسأليه سؤال واحد واضح. ";
        const auto n = words(text).size();
        string o = n <= 3 ? "ردّي على كلمته نفسها. " : says(text, {"بدي", "رح", "ناوي", "بفكر"}) ? "احكيله رأيك باللي بده يعمله. " : "ضلي بموضوعه، وامسكي تفصيلة هو ذكرها. ";
        // A calm moment: there may be something about him she still does not know.
        const long long his = run("SELECT count(*) n FROM message WHERE mine=1 AND at<=?", {now})[0]["n"].get<long long>();
        const long long before = setting("gap_at", -20).get<long long>();
        const string gap = before == his ? setting("gap", "").get<string>() : unknown();
        const bool idle = says(text, {"زهقان", "فاضي", "طفشان", "ولا اشي", "ما في اشي", "قاعد", "احكي معي", "خلينا نحكي", "اساليني", "ما عندي اشي"}) && !hurting(text) && !setting("plan_note", nullptr).is_object() && wish(text).empty();
        if (idle && !gap.empty() && (before == his || his - before >= 14)) {
            if (before != his) { set("gap_at", his); set("gap", gap); set("asked_about", setting("asked_about", "").get<string>() + "؛ " + gap); }
            o += "وإذا بيزبط مع الحكي، اسأليه " + gap + "، لأنك ما بتعرفي. ";
        }
        return o;
    }
    // What he asks for besides words. Plain rules, so a wish is never missed and a no stays a no.
    static string wants(const string & t) {
        if (says(t, {"من النت", "من الانترنت", "من جوجل", "عالنت", "بالنت", "على النت", "من الشبكه"}) && !says(t, {"شفت", "شريت", "اشتريت*", "نزلت"})) return "search";
        const bool picture = says(t, {"صوره", "صورتك", "صوره الك", "صوره لايدك", "صوريلي", "تصوريلي", "صورلي", "سيلفي", "صور"});
        const bool give = says(t, {"ابعتي*", "ابعثي*", "بعتيلي*", "ابعتيلي*", "بعثيلي*", "ابعثيلي*", "بدي", "ورجيني*", "فرجيني*", "صوريلي", "تصوري*", "ترسلي*", "ارسلي*", "تبعتي*", "تبعتيلي*", "وين", "ممكن", "اعطيني", "بشوف", "اشوف*"});
        if (says(t, {"عاريه", "بدون اواعي", "بدون ملابس", "بدون تياب", "ملط", "سكسي*", "نود", "nude*", "sexy", "لانجري", "صدرك", "مؤخرتك", "طيزك", "بالحمام", "بملابس داخليه", "بيكيني"}) && (picture || give)) return "no";
        if (says(t, {"احكيلي قصه", "احكيلي حكايه", "خرفيني*", "احكيلي سالفه", "سولفيلي", "سولفلي", "قصه قبل النوم", "بدي قصه", "بدي اسمع قصه", "احكي قصه", "خبريني قصه"})) return "story";
        if (says(t, {"رابط*", "لينك*", "فيديو", "يوتيوب"}) && (give || says(t, {"ارسليلي*", "ارسلي*", "هاتي*", "ابعت*", "دوري*"}))) return "search";
        if (says(t, {"نيميني على حكايه", "نيميني على قصه", "حكايه قبل النوم", "كملي القصه", "كملي الحكايه"})) return "story";
        if (says(t, {"نحكي صوت", "نحكي عالتلفون", "نحكي تلفون", "رني علي", "دقيلي", "اتصلي في", "اتصلي فيي"})) return "call";
        if (says(t, {"شغليلي*", "هاتي غنيه", "هاتي اغنيه", "سمعيني غنيه", "سمعيني اغنيه", "لاقيلي*"})) return "search";
        if (says(t, {"نفسي اشوفك", "ياريت اشوفك", "ياريت بقدر اشوفك", "ياريتني اشوفك", "لو بقدر اشوفك", "مشتاق اشوفك"}) && !says(t, {"ابعت*", "وريني*", "ورجيني*", "فرجيني*", "صور*"})) return "longing";
        if (picture && give && !says(t, {"بعتلك", "شفت", "شفتي", "صورتي"})) {
            // "صورة بحر" is a thing out there; "صورتك", "صورة إلك", "صورة وإنتي..." is she.
            if (says(t, {"صوره بحر", "صوره قطه", "صوره بسه", "صوره بسس", "صوره سياره*", "صوره جبل*", "صوره قمر", "صوره غروب", "صوره طبيعه", "صوره مدينه", "صوره القدس", "صوره كلب", "صوره حصان", "صوره ورد*", "صوره اكل*"}) && !says(t, {"صورتك", "الك", "وانتي", "حالك", "معك"})) return "search";
            return "photo";
        }
        if (give && says(t, {"اشي منك", "شي منك"})) return "photo";
        if (says(t, {"ورجيني ايدك", "فرجيني ايدك", "ورجيني وجهك", "فرجيني وجهك", "ورجيني شو", "فرجيني شو", "صوري*"})) return "photo";
        if (says(t, {"سمعيني صوتك", "رساله صوتيه", "تسجيل صوتي", "ابعتي صوت", "ابعتيلي صوت", "ابعتي تسجيل", "ابعتيلي تسجيل", "بصوتك", "بدي اسمع صوتك", "فويس", "اشتقت لصوتك"})) return "voice";
        if (says(t, {"بدي اتصل فيكي", "بدي اتصل فيك", "بدي احكي معك صوت", "نحكي مكالمه", "نعمل مكالمه"})) return "call";
        if (says(t, {"اسمع اشي هادي", "نسمع اشي", "اسمع اغنيه", "اسمع غنيه", "ابحثي*", "دوريلي*", "دوري على", "دوري عن", "ابعتيلي اغنيه", "ابعتي اغنيه", "شاركيني اغنيه"})) return "search";
        return "";
    }
    static bool about_memory(const string & text) { return says(text, {"بتتذكري", "متذكره", "تتذكري", "فاكره", "بتذكري", "نسيتي", "شو كان عندي", "شو كان عندي اليوم", "شو عندي", "شو اسمي", "شو بحب", "شو بكره", "بتعرفي عني", "وين بشتغل", "شو بشتغل", "حكيتلك", "قلتلك", "شو حكينا", "عن شو حكينا", "شو حكيت", "شو قلت"}); }
    // "شو حكيتلك مبارح؟": his own sentences of that day, the ones with something in them.
    string that_day(const string & text) {
        const auto w = pieces(text); int back = says(text, {"اول مبارح"}) ? 2 : says(text, {"مبارح"}) ? 1 : says(text, {"الصبح", "اليوم", "قبل شوي"}) ? 0 : -1; if (back < 0) return "";
        const long long day = local(now, off).daynum - back; string o;
        auto rows = run("SELECT text, at FROM message WHERE mine=1 AND at>=? AND at<? AND (media IS NULL OR media='callsaid') ORDER BY at", {day * 86400 - off, std::min(now - 60, (day + 1) * 86400 - off)});
        vector<std::pair<double, size_t>> heavy; vector<string> all; // of a long day the things that mattered, in the order he told them
        for (auto & r : rows) { const string t = trim(statements(r["text"])); if (weighty(t).size() < 2 || forbidden(t) || about_memory(t) || greeting(t)) continue; heavy.push_back({(hurting(t) || !hurt_part(t).first.empty() || good_news(t) ? 4.0 : 0) + (weighing(t) || !plans_in(t, r["at"], off).empty() ? 2.0 : 0) + 0.2 * (double) std::min<size_t>(weighty(t).size(), 8), all.size()}); all.push_back(t); }
        std::stable_sort(heavy.begin(), heavy.end(), [](auto & a, auto & b) { return a.first > b.first; }); if (heavy.size() > 6) heavy.resize(6); std::sort(heavy.begin(), heavy.end(), [](auto & a, auto & b) { return a.second < b.second; });
        for (auto & x : heavy) { o += (o.empty() ? "" : "، ") + string("«") + cut(all[x.second], 80) + "»"; }
        return o.empty() ? "" : string("حكالك ") + ago(back) + ": " + o;
    }
    string turn_core(const string & text) {
        if (danger(text))
            return text + "\n\n(مهم جدًا: هو بخطر. ردّي بثلاث جمل قصيرة بصوتك إنتِ وبدون إيموجي: إنك معه وخايفة عليه، اسأليه إذا هاي عن جد، اسأليه إذا هو لحاله هسا وبأمان، واطلبي منه يتصل هسا بحدا قريب أو بالإسعاف 101.)";
        if (!about_memory(text)) return text;
        auto q = stems(text);
        vector<std::pair<double, string>> v;
        for (auto & r : run("SELECT * FROM memory WHERE status='kept'")) {
            const string k = r["kind"], t = from_dates(r["text"], local(now, off).daynum);
            const double days = (double) (now - r["updated"].get<long long>()) / 86400.0;
            double score = 3 * overlap(q, stems(r["subject"].get<string>() + " " + t)) + ((k == "موضوع" || k == "حدث") ? 1.5 : 0.5) / (1 + days / 3);
            const bool dated = t != r["text"].get<string>(); // "today I have..." says enough by itself
            string when = dated ? "" : k == "موضوع" || k == "حدث" ? "حكالك " + ago(local(now, off).daynum - local(r["created"], off).daynum) + ": " : "";
            v.push_back({score, when + t});
        }
        const string coming = says(text, {"شو عندي", "شو كان عندي", "مواعيد*", "ناسي", "نسيت"}) ? plans_told() : "", day = that_day(text);
        if (v.empty() && coming.empty() && day.empty()) return text + "\n\n(ما عندك أي ذكرى عن هالإشي. لا تخترعي: قوليله ببساطة إنك مش متذكرة وخليه يذكّرك.)";
        std::stable_sort(v.begin(), v.end(), [](auto & a, auto & b) { return a.first > b.first; });
        string o = text + "\n\n(من ذاكرتك: " + coming + (coming.empty() || (v.empty() && day.empty()) ? "" : "؛ ") + day + (day.empty() || v.empty() ? "" : "؛ ");
        for (size_t i = 0; i < v.size() && i < 5; ++i) o += (i ? "؛ " : "") + v[i].second;
        return o + ". جاوبي من هاي المعلومات إذا فيها الجواب.)";
    }

    // Turns one reply into one to three messages and keeps emoji and pet names from appearing every time.
    // She speaks one dialect. The model slips into the neighbours' words, so the common ones are put right.
    // The rule above, or what she understood from the talk when the rule was not sure.
    string wish(const string & t) {
        if (guard() > 0) return ""; // no pictures, voice or calls for somebody else
        const string w = wants(t);
        if (!w.empty()) return w;
        if (asks_time(t)) return "time";
        if (says(t, {"غيرها", "وحده ثانيه", "كمان وحده", "بدي غيرها", "مش هاي", "اشي ثاني"}) && words(t).size() <= 7) { const json l = setting("last_search", nullptr); if (l.is_object() && now - l["at"].get<long long>() < 1800) return "search"; }
        const json seen_ = setting("intent", nullptr);
        if (seen_.is_object() && seen_["text"] == t) return seen_["wish"];
        return "";
    }
    // Only messages that could be asking for something are thought about, the rest is just talk.
    json intent_task(const string & t) {
        const json none = {{"none", true}};
        if (danger(t) || !wants(t).empty() || asks_time(t) || cross(t) || rude(t)) return none;
        const json known = setting("intent", nullptr);
        if (known.is_object() && known["text"] == t) return none;
        auto last = run("SELECT text FROM message WHERE mine=0 AND kind!='later' AND coalesce(note,'')!='wrote' AND at<=? ORDER BY at DESC, id DESC LIMIT 1", {now});
        const string hers = last.empty() ? "" : last[0]["text"].get<string>();
        if (short_yes(t) && says(hers, {"صوره", "ابعتلك", "اتصور", "اصورلك"})) { set("intent", {{"text", t}, {"wish", "photo"}}); return none; } // she offered, he said yes
        const auto w = words(t);
        if (w.size() > 16 || w.size() < 2) return none;
        if (says(t, {"بدي احكيلك", "بدي اقلك", "بدي اسالك", "اتصلت في", "اتصل فيي", "اتصلت فيي", "اتصل في", "سمعت", "شفت", "شفتي", "بعتلك", "بعتلي"})) return none; // he is telling, not asking
        if (!says(t, {"ابعت*", "ابعث*", "بعتيلي*", "بعثيلي*", "ارسل*", "هاتي*", "وريني*", "ورجيني*", "فرجيني*", "اشوفك", "خليني اشوف*", "بشوف", "شكلك", "وجهك", "لابسه", "صوتك", "سمعيني*", "اسمع*", "احكيلي*", "خبريني*", "اتصل*", "نحكي", "رني", "صوره", "صور", "شاركيني*", "دقيلي*", "الساعه", "قديش الوقت", "كم الوقت", "شو الوقت", "الوقت متاخر", "اغنيه", "موسيقي", "شغليلي*", "دوري*", "لاقيلي*", "ممكن تبعت*", "ممكن اشوف*", "بدي اشوفك", "بدي اشوف وجهك", "بدي اشوف صورتك", "بدي اشوف شو", "بدي اسمع*", "بدي صوره*", "بدي اغنيه", "نفسي اسمع*", "كملي"})) return none;
        return {{"none", false}, {"text", t}, {"system", "بتفهم شو بده الشب من رسالته للبنت. جاوب بكلمة وحدة من القائمة."},
            {"prompt", string("القائمة:\nصورة = طالب تبعتله صورتها هي هسا\nنت = طالب صورة أو إشي من الإنترنت مش صورتها\nشوق = مشتاق يشوفها بس ما طلب صورة\nصوت = طالب تسجيل بصوتها\nرابط = طالب أغنية أو رابط أو فيديو أو تدوّرله على إشي\nمكالمة = بده يتصل فيها\nقصة = بده تحكيله قصة أو تكمّلها\nساعة = بسأل قديش الساعة هسا\nحكي = كلام عادي أو سؤال عادي\n\n"
                "مشتاق لوجهك = شوق\nوريني شو لابسة = صورة\nابعتي أحلى صورة بتلاقيها = نت\nخليني أشوفك = صورة\nشو نسمع هسا = رابط\nبدي أسمعك شوي = صوت\nهاتي إشي حلو نسمعه = رابط\nبدي أنام = حكي\nاحكيلي كيف كان يومك = حكي\nنيّميني على حكاية = قصة\nقديش صارت = ساعة\n") +
                (hers.empty() ? "" : "هي حكت قبلها: " + cut(hers, 100) + "\n") + cut(t, 160) + " ="},
            {"grammar", "root ::= \" \"? (\"صورة\" | \"نت\" | \"شوق\" | \"صوت\" | \"رابط\" | \"مكالمة\" | \"قصة\" | \"ساعة\" | \"حكي\")"}};
    }
    json intent_done(const string & t, const string & out) {
        static const std::map<string, string> m = {{"صوره", "photo"}, {"نت", "search"}, {"شوق", "longing"}, {"صوت", "voice"}, {"رابط", "search"}, {"مكالمه", "call"}, {"قصه", "story"}, {"ساعه", "time"}};
        const auto f = m.find(plain(out));
        set("intent", {{"text", t}, {"wish", f == m.end() ? "" : f->second}});
        return {{"wish", f == m.end() ? "" : f->second}};
    }

    // ---------- stories ----------
    // First what happens, then the telling, part by part, so she neither gets lost nor repeats herself.
    json story_task(const string & asked) {
        const json last = setting("story", nullptr);
        const bool more = last.is_object() && now - last["at"].get<long long>() < 6 * 3600 && says(asked, {"كملي*", "وبعدين", "شو صار بعدها", "كمان", "التكمله"});
        static const vector<string> about = {"إشي مضحك صار معك وإنتِ صغيرة", "موقف محرج صار معك قدام الناس", "بسة شفتيها وصارت مغامرة", "رحلة صغيرة خربت وطلعت أحلى", "حكاية قديمة عن ستك", "حلم غريب حلمتيه مبارح"};
        string what = "فكّري بقصة صغيرة بتحكيها لحبيبك بصوتك. ";
        if (more) what = "كمّلي القصة اللي حكيتيها. ملخصها: " + last["plan"].get<string>() + ". ";
        else if (words(asked).size() <= 4) what += "عن: " + about[in_turn(about.size(), "story")] + ". ";
        return {{"system", system_prompt(asked)}, {"prompt", what + "طلبه: «" + cut(asked, 160) + "».\nاكتبي ثلاث أسطر بس، كل سطر جملة وحدة:\nالبداية: \nالنص: \nالنهاية: "},
                {"grammar", "root ::= \"البداية: \" l \"\\nالنص: \" l \"\\nالنهاية: \" l\nl ::= [^\\n]{12,140}"}, {"parts", 3}};
    }
    json story_part(const string & plan_, int i, const string & told) {
        static const char * where[] = {"احكي البداية بس: وين كنتِ ومين معك وشو بلّش يصير. ابدأي فورًا بالحكي.", "كمّلي بالنص: شو صار بالتفصيل، بمفاجأة أو إشي مضحك.", "احكي النهاية، وبآخرها جملة إله هو."};
        if (i == 0) set("story", {{"plan", plan_}, {"at", now}});
        return {{"system", system_prompt("")}, {"prompt", "إنتِ بتحكي لحبيبك قصة بصوتك، بلهجتك الفلسطينية، زي ما بتحكي وحدة لحبيبها عالتلفون.\nخطة القصة:\n" + plan_ + (told.empty() ? "" : "\n\nاللي حكيتيه لهسا: «" + cut(told, 700) + "»") +
                "\n\n" + where[std::min(std::max(i, 0), 2)] + " خمس لسبع جمل، بدون إيموجي وبدون عناوين، ولا تعيدي اللي حكيتيه.\n\nالحكي:"}, {"limit", 240}};
    }

    // ---------- her own life ----------
    json self_task() {
        const long long from = setting("self_upto", -1);
        if (from < 0) { auto top = run("SELECT coalesce(max(id),0) i FROM message WHERE kind!='later'"); set("self_upto", std::max(0LL, top[0]["i"].get<long long>() - 40)); }
        auto rows = run("SELECT id, text FROM message WHERE mine=0 AND kind!='later' AND coalesce(note,'')!='wrote' AND at<=? AND id>? ORDER BY id LIMIT 12", {now, setting("self_upto", 0)});
        string said; long long upto = 0;
        for (auto & r : rows) { upto = r["id"]; const string t = statements(r["text"]); if (words(t).size() >= 4) said += "- " + cut(t, 220) + "\n"; }
        if (rows.size() < 3 || said.empty()) { if (rows.size() >= 12) set("self_upto", upto); return {{"none", true}}; }
        return {{"none", false}, {"upto", upto}, {"said", said}, {"system", "استخرج من كلام البنت معلومات ثابتة عن حياتها هي بس: أسماء ناس، أماكن، أشياء عندها، إشي صار معها. كل معلومة بسطر: الموضوع | المعلومة، بصيغة المخاطبة. لا مشاعر ولا غزل ولا كلام عنه. إذا ما في إشي اكتب: لا شيء"},
            {"prompt", "الكلام:\n- أخوي عمر رجع من السفر مبارح\n- اشتقتلك كثير\n- كسرت فنجاني الأزرق اليوم\n\nالجواب:\nأخوك | أخوك اسمه عمر ورجع من السفر\nفنجانك | كسرتِ فنجانك الأزرق\n\nالكلام:\n" + said + "\nالجواب:"},
            {"grammar", "root ::= \"لا شيء\" | line line? line?\nline ::= [^|\\n]{2,28} \" | \" [^|\\n]{6,90} \"\\n\""}};
    }
    json self_done(long long upto, const string & output, const string & said) {
        json added = json::array();
        const auto heard = stems(said);
        size_t at = 0;
        while (at < output.size()) {
            size_t nl = output.find('\n', at);
            const string line = output.substr(at, nl == string::npos ? string::npos : nl - at);
            at = nl == string::npos ? output.size() : nl + 1;
            const size_t a = line.find('|');
            if (a == string::npos) continue;
            const string subject = trim(line.substr(0, a)), text = trim(line.substr(a + 1));
            if (words(text).size() < 2 || forbidden(text) || breaks_role(text) || explicit_words(text) || heartfelt(text) || overlap(stems(text), heard) < 0.34) continue;
            bool known = false; // the first telling stays the true one
            for (auto & r : run("SELECT subject, text FROM life")) known |= plain(r["subject"]) == plain(subject) || overlap(stems(r["text"]), stems(text)) >= 0.6;
            for (auto & x : tune().value("life", json::array())) known |= overlap(stems(x), stems(text)) >= 0.6;
            if (known) continue;
            run("INSERT INTO life(subject,text,at) VALUES(?,?,?)", {subject, text, now});
            added.push_back(text);
        }
        run("DELETE FROM life WHERE id NOT IN (SELECT id FROM life ORDER BY id DESC LIMIT 60)");
        set("self_upto", upto);
        return {{"added", added}};
    }
    // He is a man. "جربي تاكلي" to him is a slip of the model, whatever the verb.
    static string to_him(const string & w) {
        static const std::set<string> weak = {"تحكي", "تعطي", "تمشي", "تشتري", "تبكي", "تيجي", "تجي", "تكفي", "تلاقي", "تنسي", "تصلي", "ترمي", "تخلي", "تلغي", "تقضي", "تربي", "تغني", "تعشي", "تغدي", "تضوي", "تداوي", "تودي", "تسوي", "تشوي", "تقلي", "تغلي", "تطفي", "تفضي", "تخبي", "توفي", "تسمي", "تعبي", "تدفي", "تتخبي", "تستني", "تضحي", "تلبي", "ترضي", "تصحي", "تلعبي؟", "تاني", "تحت", "تلاتي", "تقريبي", "تراضي", "تنهي", "تحمي", "تبني", "تحلي", "تتمني", "تهدي", "تجري", "تختفي", "تنتهي", "تشتهي", "تكتفي", "تلتقي", "تتغدي", "تتعشي", "تتخلي", "تتسلي", "ترجي", "تعالي؟", "تخفي", "تاذي", "تلهي", "تتلهي", "تعدي", "تتعدي", "تفدي"};
        static const std::map<string, string> order = {{"جربي", "جرّب"}, {"قللي", "قلّل"}, {"استعملي", "استعمل"}, {"استخدمي", "استعمل"}, {"امسحي", "امسح"}, {"امسحيها", "امسحها"}, {"حطي", "حط"}, {"خذي", "خذ"}, {"نامي", "نام"}, {"اشربي", "اشرب"}, {"كلي", "كُل"}, {"حاولي", "حاول"}, {"فكري", "فكّر"}, {"البسي", "البس"}, {"تعالي", "تعال"}, {"اطلعي", "اطلع"}, {"اكتبي", "اكتب"}, {"ارتاحي", "ارتاح"}, {"افتحي", "افتح"}, {"سكري", "سكّر"}, {"ابعدي", "ابعد"}, {"انتبهي", "انتبه"}, {"اختاري", "اختار"}, {"اتركي", "اترك"}, {"توقفي", "وقّف"}, {"اقعدي", "اقعد"}, {"قومي", "قوم"}, {"بللي", "بلّل"}, {"اسلقي", "اسلق"}, {"لبسي", "البس"}, {"ضلي", "ضلك"}, {"انبسطي", "انبسط"}, {"تكوني", "تكون"}, {"بتكوني", "بتكون"}, {"اجري", "اركض"}, {"فركها", "افركها"}};
        string p_ = plain(w), lead; if (p_.rfind("و", 0) == 0 && p_.size() > 6) { lead = "و"; p_ = p_.substr(strlen("و")); }
        const auto f = order.find(p_); if (f != order.end()) return lead + f->second;
        const auto v = decode(p_); if (v.size() < 5 || v.back() != 0x64A) return w; const bool b = v[0] == 0x628 && v[1] == 0x62A; if (!(b || v[0] == 0x62A)) return w;
        const string root = b ? p_.substr(strlen("ب")) : p_; if (weak.count(root) || v[v.size() - 2] == 0x646 || (v[v.size() - 2] == 0x644 && v[v.size() - 3] == 0x64A)) return w; auto o = decode(w); if (o.back() != 0x64A) return w; o.pop_back(); return encode(o);
    }
    // She speaks of herself and the verb slips to "you": "أنا كثير بتفكر", "البامية بتكرهها", "ريحتك المفضلة" when he asked for hers.
    string as_me(const string & s) {
        static const std::map<string, string> me = {{"بتفكر", "بفكر"}, {"بتحب", "بحب"}, {"بتعرف", "بعرف"}, {"بتكره", "بكره"}, {"بتروح", "بروح"}, {"بتضل", "بضل"}, {"بتاكل", "باكل"}, {"بتشرب", "بشرب"}, {"بتنسى", "بنسى"}, {"بتحس", "بحس"}, {"بتسمع", "بسمع"}, {"بتقرأ", "بقرأ"}, {"بتلاقي", "بلاقي"}, {"بتشوف", "بشوف"}, {"بتخاف", "بخاف"}, {"بتضحك", "بضحك"}, {"بتزعل", "بزعل"}, {"بتنام", "بنام"}, {"بتشتغل", "بشتغل"}, {"بتلبس", "بلبس"}, {"بتطبخ", "بطبخ"}, {"بتكرهها", "بكرهها"}, {"بتحبها", "بحبها"}, {"بتكرهه", "بكرهه"}, {"بتحبه", "بحبه"}};
        const json th = setting("situation", nullptr); const string his = th.is_object() ? th.value("text", "") : ""; const bool hers = !his.empty() && asks_about_her(his); string o, line;
        auto flush = [&] {
            string l = line; line.clear(); const auto w = words(l); if (w.empty()) { o += l; return; }
            const bool asking_ = l.find("؟") != string::npos, other = says(l, {"انت", "امي", "ستي", "هي", "صاحبتي", "جارتي", "ام سامر", "البنت"});
            if (!asking_ && !other) {
                string out, x, last, last2; auto put = [&] { if (x.empty()) return; const auto f = me.find(x); const bool tail = x.size() > strlen("بتكره") && (x.rfind("بتكره", 0) == 0 || x.rfind("بتحب", 0) == 0); out += f != me.end() && (last == "انا" || last2 == "انا" || (hers && tail)) ? f->second : x; last2 = last; last = plain(x); x.clear(); };
                for (uint32_t c : decode(l)) { if (c >= 0x621 && c <= 0x652) x += encode({c}); else { put(); out += encode({c}); } } put(); l = out;
                if (hers) for (auto & p : {std::make_pair("تك المفضلة", "تي المفضلة"), std::make_pair("ك المفضل", "ي المفضل"), std::make_pair("ك المفضلة", "ي المفضلة")}) if (const size_t at = l.find(p.first); at != string::npos && at < 24) { l = l.substr(0, at) + p.second + l.substr(at + strlen(p.first)); break; }
            }
            o += l;
        };
        // "OMG" and the like: she writes with her own letters.
        string t; { string x; auto put = [&] { static const std::set<string> loud = {"OMG", "omg", "LOL", "lol", "Wow", "wow", "WOW", "Oh", "Hey", "Yeah", "Ok", "Haha", "haha"}; if (!loud.count(x)) t += x; else t += "\x01"; x.clear(); }; for (char c : s) { if (isalpha((unsigned char) c) && !(c & 0x80)) x += c; else { put(); t += c; } } put(); }
        for (auto k : {"\x01، ", "\x01, ", "\x01! ", "\x01 ", "\x01"}) t = replaced(t, k, "");
        for (uint32_t c : decode(t)) { line += encode({c}); if (c == '\n' || c == '.' || c == '!' || c == 0x61F || c == '|') flush(); } flush(); return o;
    }
    static string own_dialect(const string & s) {
        static const std::map<string, string> own = {{"هلأ", "هسا"}, {"هلق", "هسا"}, {"هلئ", "هسا"}, {"هلّأ", "هسا"}, {"شي", "إشي"}, {"هالشي", "هالإشي"}, {"إيش", "شو"}, {"ايش", "شو"}, {"كتير", "كثير"}, {"الآن", "هسا"}, {"أيضاً", "كمان"}, {"أيضًا", "كمان"},
            {"أريد", "بدي"}, {"ماذا", "شو"}, {"لماذا", "ليش"}, {"منشان", "عشان"}, {"مشان", "عشان"}, {"فيني", "بقدر"}, {"مو", "مش"}, {"الحين", "هسا"}, {"إيه", "آه"}, {"بدو", "بده"}, {"شيء", "إشي"}, {"كلشي", "كل إشي"}, {"عنجد", "عن جد"}, {"أيش", "شو"}, {"ليك", "شوف"}, {"هلا؟", "هسا؟"}, {"بدنا نعمل", "بدنا نعمل"},
            // He is a man: what she says to him in the feminine is a slip.
            {"تشيلي", "تشيل"}, {"اعملي", "اعمل"}, {"إعملي", "اعمل"}, {"افركيها", "افركها"}, {"افركي", "افرك"}, {"نظفي", "نظّف"}, {"غسلي", "غسّل"}, {"اغسلي", "اغسل"}, {"اسألي", "اسأل"}, {"جيبي", "جيب"}, {"جيبيلها", "جيبلها"}, {"إجيبيلها", "جيبلها"}, {"اجيبيلها", "جيبلها"}, {"ركزي", "ركز"}, {"خليكي", "خليك"}, {"لا تشيليها", "لا تشيلها"}, {"ناطرة", "مستنية"}, {"خبريني", "خبرني"}, {"قوليلي", "قوللي"}, {"قولي", "قوللي"}, {"اسمعي", "اسمع"}, {"شوفي", "شوف"}, {"بتعرفي", "بتعرف"}, {"بتفكري", "بتفكر"}, {"بتذكري", "بتذكر"}, {"بتذكريه", "بتذكره"}, {"تسمعيها", "تسمعها"}, {"تسمعي", "تسمع"}, {"تعملي", "تعمل"}, {"تشوفي", "تشوف"}, {"تحكي", "تحكي"}, {"روحي،", "روح،"}, {"إنتي", "إنت"}, {"عليكي", "عليك"}, {"كتير", "كثير"}, {"تانية", "ثانية"}, {"دايماً", "دايمًا"}, {"بتسوي", "بتعمل"}, {"زين", "منيح"}, {"تعرفي", "تعرف"}, {"بهي", "بهاي"}, {"فوراً", "هسا"}, {"فورًا", "هسا"}, {"اتصلي", "اتصل"}, {"تتحملي", "تتحمل"}, {"قولوله", "قوله"}, {"اسأليه", "اسأله"}, {"اسأليها", "اسألها"}, {"خذي", "خذ"}, {"ارتاحي", "ارتاح"}, {"بتعملي", "بتعمل"}, {"بتحبي", "بتحب"}, {"بتحسي", "بتحس"}, {"جربي", "جرّب"}, {"انسي", "انسى"}, {"تخافي", "تخاف"}, {"تقلقي", "تقلق"}, {"تزعلي", "تزعل"}, {"تنسي", "تنسى"}, {"ابعتيلي", "ابعتلي"}, {"صوريلي", "صوّرلي"}, {"شجاعة", "قدها"}, {"لسه", "لسا"}, {"قالك", "حكالك"}, {"تعملو", "تعمل"}, {"هيدا", "هاد"}, {"هيدي", "هاي"}};
        string o, w;
        string before; // "بين إيش وإيش" stays; only a question that begins with it is a neighbour's
        auto put = [&] { auto f = own.find(w); const bool kept = (w == "إيش" || w == "ايش") && (before == "من" || before == "بين" || before == "عن" || before == "على" || before == "موعد" || before == "متل" || before == "زي"); o += w == "هلا" && !before.empty() && before != "يا" && before != "هلا" ? string("هسا") : f == own.end() || kept ? (w.size() >= 6 ? to_him(w) : w) : f->second; if (!w.empty()) before = w; w.clear(); };
        for (uint32_t c : decode(s)) {
            const bool letter = (c >= 0x621 && c <= 0x652);
            if (letter) w += encode({c}); else { put(); o += encode({c}); }
        }
        put();
        for (auto k : {"يا عمي، ", "يا عمو، ", "يا عمي ", "يا عمو ", "يا سلام، "}) if (o.rfind(k, 0) == 0) o = o.substr(strlen(k));
        o = replaced(replaced(replaced(o, "قال لك", "حكالك"), "قال إلك", "حكالك"), "إيش إيش", "إيش");
        o = replaced(replaced(replaced(o, "خليك جاهزة", "خليك جاهز"), "إنتِ عارفة", "إنت عارف"), "إنتي عارفة", "إنت عارف");
        // "عم فكر", "عم أحاول" is how the neighbours say it; here it is "بفكر", "بحاول".
        for (const char * am : {" عم ", "\nعم ", " وعم "}) for (size_t at = 0; (at = (" " + o).find(am, at)) != string::npos;) {
            string pre = (" " + o).substr(0, at + 1) + (strstr(am, "وعم") ? "و" : ""), post = (" " + o).substr(at + strlen(am));
            auto v = decode(post);
            if (v.empty()) break;
            // Only before a verb of now: "عم محمد" is somebody's uncle.
            static const std::set<string> uncle = {"محمد", "احمد", "علي", "خالد", "محمود", "ابو", "حسن", "حسين", "ابراهيم", "يوسف", "عمر", "سامي", "سمير", "صالح", "مصطفي", "مين", "الولد", "البنت", "العريس", "العروس"};
            const auto next = words(post); if (next.empty() || uncle.count(next[0])) { at += 1; continue; }
            if (v[0] == 0x623 || v[0] == 0x627) { v.erase(v.begin()); v.insert(v.begin(), 0x628); } else if (v[0] != 0x628) v.insert(v.begin(), 0x628);
            o = (pre + encode(v)).substr(1); at += 1;
        }
        return o;
    }
    // Something of hers is wrong for this moment. The word names what, so she can say it again better.
    string wrong_with(const string & reply, const string & his) {
        const string w = wish(his);
        if (canned(reply) && !(says(reply, {"كيف كان يومك"}) && local(now, off).hour >= 19 && words(his).size() >= 3)) return "محفوظ";
        if (bookish(reply)) return "كتب";
        if (gives_up(reply) && !says(his, {"بتقدري تيجي", "نلتقي", "تعالي"})) return "بتقدري";
        if (w != "voice" && w != "story" && words(reply).size() > most_words(his) * 3 / 2 + 4) return "طويل";
        if (off_subject(reply)) return "موضوعه";
        if (tune().value("role", false) && !out_of_role(his) && denies_herself(reply)) return "إنسانة";
        if (copied(reply) || told_how(reply)) return "منسوخ";
        return "";
    }
    static string say_better(const string & what, const string & his) {
        if (what == "محفوظ") return "بدون سؤال محفوظ مثل «كيف كان يومك». ردّي على كلامه نفسه.";
        if (what == "إنسانة") return "إنتِ بنت إلك جسم وذوق وحياة. جاوبيه بإشي محدد عنك، وممنوع «ما بقدر» و«ما عندي».";
        if (what == "منسوخ") return "هاي جملة محفوظة. احكي نفس الإحساس بكلام جديد منك.";
        if (what == "كتب") return "احكيها زي ما بتحكيها وحدة على الواتساب، بكلام بسيط. بدون كلام كتب.";
        if (what == "بتقدري") return "إنتِ بتقدري تعمليها. لا تقولي «ما بقدر»، قوليله بجملة إنك رح تعمليها، أو اسأليه شو بده بالزبط.";
        if (what == "طويل") return "أقصر بكثير: " + length_line(his, "");
        return "ضلي بموضوعه هو. لا تجيبي سيرة حياتك.";
    }
    // Her own life stays out of the talk unless he brings it up.
    bool off_subject(const string & t) {
        const json hush = tune().value("hush", json::array());
        if (hush.empty()) return false;
        string near; for (auto & x : run("SELECT text FROM message WHERE mine=1 AND at<=? ORDER BY id DESC LIMIT 3", {now})) near += x["text"].get<string>() + "\n";
        if (says(near, {"شغلك", "بتشتغلي", "المحل", "درستي", "حلمك", "مديرتك", "وردتك", "ريحتك", "كيف كان نهارك", "شو صار معك", "شو عملتي", "شو الاخبار", "شو اخبارك", "شو في جديد", "احكيلي اشي", "سولفي", "يومك", "حياتك", "احكيلي عنك", "احكيلي عن حالك"})) return false;
        for (auto & h : hush) { const string k = h; if (says(t, {k.c_str()}) && !says(near, {k.c_str()})) return true; }
        return false;
    }
    json shape(const string & original, bool last_try = false, bool ready = false) {
        string reply = ready ? as_me(original) : as_me(without_notes(own_dialect(original)));
        if (words(reply).empty() && !has_emoji(reply)) reply = words(original).empty() ? "" : "❤️"; // she only wrote that she sends a heart: then she sends one
        const string m = mood()["name"];
        auto last = run("SELECT text FROM message WHERE mine=0 ORDER BY id DESC LIMIT 3");
        int emoji = 0, pet = 0;
        for (size_t i = 0; i < last.size(); ++i) { if (i < 2) emoji += has_emoji(last[i]["text"]); pet += has_pet_name(last[i]["text"]); }
        const bool drop_emoji = m == "خطر" || emoji > 0, drop_pet = pet > 0; // one now and then says more than one each time
        vector<string> parts;
        string cur;
        auto flush = [&] {
            string t = trim(cur);
            cur.clear();
            if (drop_pet) t = without_pet_name(t);
            if (drop_emoji) { string x = without_emoji(t); if (!words(x).empty()) t = x; }
            if (!t.empty()) parts.push_back(t);
        };
        const bool one_line = trim(reply).find('\n') == string::npos && decode(reply).size() > 90;
        for (uint32_t c : decode(reply)) {
            if (c == '\n') { flush(); continue; }
            cur += encode({c});
            if (one_line && (c == 0x61F || c == '!' || c == '.') && words(cur).size() >= 3) flush();
        }
        // An emoji that was left alone belongs to the message before it.
        string rest = trim(cur);
        if (!rest.empty() && words(rest).empty() && !parts.empty()) { cur.clear(); if (!drop_emoji) parts.back() += " " + rest; }
        flush();
        while (parts.size() > 3) {
            size_t k = 0;
            for (size_t i = 1; i + 1 < parts.size(); ++i) if (parts[i].size() + parts[i + 1].size() < parts[k].size() + parts[k + 1].size()) k = i;
            parts[k] += "\n" + parts[k + 1];
            parts.erase(parts.begin() + (long) k + 1);
        }
        auto asked_now = run("SELECT text FROM message WHERE mine=1 ORDER BY id DESC LIMIT 1");
        const string his_last = asked_now.empty() ? "" : asked_now[0]["text"].get<string>();
        bool evades = false;
        if (m != "خطر" && !parts.empty()) {
            vector<string> keep;
            for (auto & x : parts) if (!explicit_words(x) && (out_of_role(his_last) || !tune().value("role", false) || !breaks_role(x))) keep.push_back(x);
            if (keep.empty()) evades = true;
            parts = keep;
            string all; for (auto & x : parts) all += x + "\n";
            evades = evades || (heartfelt(his_last) && !warm(all));
        }
        // What she wrote is looked at once more before it leaves. The first time she says it again; after that the bad sentence is left out.
        if (guard() > 0) { vector<string> keep; for (auto & x : parts) { x = without_pet_name(x); if (!sweet(x) && !heartfelt(x) && !explicit_words(x) && !says(x, {"حبيبي", "بوسه", "قلبي", "اشتقت*", "بغار", "احضن*"})) keep.push_back(x); } parts = keep; }
        const string whole_his = unanswered();
        if (parts.size() > 1) { vector<string> keep; for (auto & x : parts) { const bool tail = (says(x, {"يلا نام", "نام يا روحي", "نوم هادي", "تنام مرتاح", "نام مرتاح", "نامي كويس"}) && !says(whole_his, {"انام", "نعسان", "نوم", "تصبح*", "نمت"})) || (words(x).size() <= 6 && says(x, {"اشي حلو كثير", "اشي بسيط", "معلومه بسيطه", "اهم معلومه", "بتعرف شو", "السنه الجديده", "سنه حلوه", "يوم جديد", "شو رايك بهالشي", "شو رايك بهالاشي", "شو بدك تعرف عني", "شو حابب تعرف", "بتعرف قصدي", "بتعرف شو قصدي", "ما في داعي للقلق"})); if (!tail || keep.empty()) keep.push_back(x); } parts = keep; }
        string wrong = m == "خطر" || out_of_role(whole_his) || danger(whole_his) || parts.empty() ? "" : wrong_with(reply, whole_his.empty() ? his_last : whole_his);
        if (!wrong.empty() && last_try) {
            vector<string> keep; size_t n = 0; const size_t most = most_words(whole_his.empty() ? his_last : whole_his) * 3 / 2 + 4;
            for (auto & x : parts) {
                if (canned(x) || bookish(x) || gives_up(x) || off_subject(x) || copied(x) || told_how(x) || (tune().value("role", false) && denies_herself(x))) continue;
                const size_t k = words(x).size();
                if (!keep.empty() && n + k > most) break;
                keep.push_back(x); n += k;
            }
            if (!keep.empty() || denies_herself(reply) || copied(reply)) parts = keep; // rather nothing yet than that
            wrong = "";
        }
        if (!his_last.empty() && wish(his_last) == "time") {
            const auto c = local(now, off); const bool exact = asks_exactly(his_last);
            const string right_ = exact ? spoken_time(c) : human_time(c);
            const string all = " " + plain(reply) + " ";
            if (all.find(" " + plain(right_) + " ") == string::npos || says(reply, {"تقريبا"}) || (!exact && (says(reply, {"دقيقه", "دقايق", "الصبح", "المسا", "بالليل"}) || reply.find(':') != string::npos))) {
                vector<string> keep = {right_};
                for (auto & x : parts) if (!says(x, {"الساعه", "تقريبا", "ونص", "وربع", "وثلث", "الا ربع", "الا ثلث", "دقيقه", "دقايق", "الوقت", "الصبح", "المسا", "بالليل"}) && plain(x).find(plain(right_)) == string::npos && keep.size() < 3) keep.push_back(x);
                parts = keep;
            }
        }
        // A heart on his own message, when it is his feeling that touched her.
        json love = nullptr;
        if (m != "خطر" && (heartfelt(whole_his) || sweet(whole_his))) {
            auto x = run("SELECT id FROM message WHERE mine=1 AND at<=? ORDER BY id DESC LIMIT 1", {now});
            if (!x.empty() && run("SELECT count(*) n FROM (SELECT reaction FROM message WHERE mine=1 ORDER BY id DESC LIMIT 12) WHERE reaction IS NOT NULL")[0]["n"] == 0) love = x[0]["id"];
        }
        json out = {{"love", love}, {"evades", evades}, {"wrong", wrong}, {"better", wrong.empty() ? "" : say_better(wrong, whole_his.empty() ? his_last : whole_his)}, {"parts", parts}, {"voice", false}, {"reply_to", nullptr}};
        // She quotes one of his messages only when he wrote several and hers clearly answers one of them.
        auto his = run("SELECT id, text FROM message WHERE mine=1 AND id>coalesce((SELECT max(id) FROM message WHERE mine=0 AND kind!='later' AND coalesce(note,'')!='wrote' AND at<=?),0) ORDER BY id", {now});
        if (his.size() >= 2 && !parts.empty() && !danger(his.back()["text"])) {
            double best = 0; json at = nullptr;
            for (size_t i = 0; i + 1 < his.size(); ++i) {
                double v = overlap(stems(parts[0]), stems(his[i]["text"])) + (his[i]["text"].get<string>().find("؟") != string::npos ? 0.25 : 0);
                if (v > best) { best = v; at = his[i]["id"]; }
            }
            if (best >= 0.45) out["reply_to"] = at;
        }
        // A voice message: when he asks for one, or when what she feels is more than writing carries and it has been a while.
        if (setting("voice", "on") == "on" && !parts.empty() && m != "خطر") {
            const bool asked = !his.empty() && wish(his.back()["text"]) == "voice";
            auto recent = run("SELECT count(*) n FROM (SELECT media FROM message WHERE mine=0 ORDER BY id DESC LIMIT 16) WHERE media='voice'");
            const size_t len = decode(trim(reply)).size();
            out["voice"] = asked || (heartfelt(whole_his) && recent[0]["n"] == 0 && len >= 25 && len <= 420 && trim(reply).find("http") == string::npos);
        }
        return out;
    }

#include "room_page.h"
#include "room_nerves.h"
    // ---------- conversation ----------
    long long last_from(bool mine) {
        auto r = run("SELECT max(at) a FROM message WHERE mine=? AND at<=?", {mine, now});
        return r[0]["a"].is_null() ? 0 : r[0]["a"].get<long long>();
    }
    // Everything he wrote since her last word.
    string unanswered() {
        string o;
        for (auto & x : run("SELECT text FROM message WHERE mine=1 AND id>coalesce((SELECT max(id) FROM message WHERE mine=0 AND kind!='later' AND coalesce(note,'')!='wrote' AND at<=?),0) ORDER BY id", {now})) o += (o.empty() ? "" : "\n") + x["text"].get<string>();
        return o;
    }
    // How a message looks to the model. Pictures and links are described, since it cannot see them.
    string seen(const json & r, bool quote = true) {
        string t = r["text"];
        const string media = r["media"].is_null() ? "" : r["media"].get<string>();
        const json x = r["extra"].is_null() ? json::object() : json::parse(r["extra"].get<string>());
        if (media == "photo" && r["mine"] == 1) { const string a = x.value("about", ""); t = (a.empty() ? "(بعتلك صورة)" : "(بعتلك صورة، وفيها: " + a + ")") + (t.empty() ? "" : " " + t); }
        if (quote && r["mine"] == 1 && x.contains("status")) { const json & st = x["status"]; const string what = st.value("text", ""), about = st.value("about", ""); t = "(رد على حالتك: «" + cut(what.empty() ? (about.empty() ? string("صورتك") : "صورتك، " + about) : what, 90) + "») " + t; }
        if (quote && !r["reply_to"].is_null() && r["mine"] == 1) {
            auto q = run("SELECT * FROM message WHERE id=?", {r["reply_to"]});
            if (!q.empty()) t = string(q[0]["mine"] == 1 ? "(رد على رسالته هو: «" : "(رد على رسالتك: «") + cut(seen(q[0], false), 90) + "») " + t;
        }
        return t;
    }
    // What she sent besides words is told on his side of the page. On hers she would learn to write in brackets.
    static string shown(const json & r) {
        const string media = r["media"].is_null() ? "" : r["media"].get<string>();
        const json x = r["extra"].is_null() ? json::object() : json::parse(r["extra"].get<string>());
        if (media == "photo") return "(إنتِ بعتتيله صورتك: " + x.value("about", "إلك") + ")";
        if (media == "link") return "(إنتِ شاركتيه: " + x.value("title", "إشي حلو") + ")";
        return "";
    }
    static string cut(const string & s, size_t n) { auto v = decode(s); if (v.size() <= n) return s; v.resize(n); return encode(v) + "…"; }
    // Something from an old chat that is no longer in view but fits what he just wrote.
    string old_talk(const string & text) {
        auto q = stems(text);
        if (q.size() < 2) return "";
        auto edge = run("SELECT min(id) i FROM (SELECT id FROM message WHERE at<=? ORDER BY at DESC, id DESC LIMIT 60)", {now});
        if (edge[0]["i"].is_null()) return "";
        vector<std::pair<double, json>> hits;
        for (auto & r : run("SELECT id, mine, text, at FROM message WHERE id<? AND at<? AND media IS NULL AND kind!='later' ORDER BY id DESC LIMIT 20000", {edge[0]["i"], now - 12 * 3600})) {
            auto m = stems(r["text"]);
            size_t n = 0;
            for (auto & x : q) n += m.count(x);
            if (n < 2) continue;
            const double v = (double) n / std::sqrt((double) (q.size() * m.size())) + (r["mine"] == 1 ? 0.1 : 0);
            if (v >= 0.45 && !forbidden(r["text"])) hits.push_back({v, r});
        }
        std::stable_sort(hits.begin(), hits.end(), [](auto & a, auto & b) { return a.first > b.first; });
        string o;
        for (size_t i = 0; i < hits.size() && i < 3; ++i) {
            const json & h = hits[i].second;
            o += string(i ? "؛ " : "") + (h["mine"] == 1 ? "هو حكالك " : "إنتِ حكيتيله ") + ago(local(now, off).daynum - local(h["at"], off).daynum) + ": «" + cut(h["text"], 120) + "»";
        }
        return o;
    }
    // The talk as she remembers it word by word. Its beginning stands still while the talk grows and moves forward in one step,
    // so what was read once does not have to be read again with every message.
    json turns(size_t limit, bool move = true, bool call = false) {
        const string k = call ? "call_from" : "talk_from";
        long long from = setting(k, 0).get<long long>(); if (const json g = setting("guard", nullptr); g.is_object()) { from = std::max(from, g["from"].get<long long>()); move = false; }
        auto build = [&] {
            auto rows = run("SELECT id, mine, text, at, kind, note, reply_to, media, file, extra, edited, reaction, seen FROM message WHERE id>=? AND kind!='later' AND coalesce(note,'')!='wrote' AND (media IS NULL OR media!='call') ORDER BY at, id", {from}); const bool visit = guard() > 0;
            json out = json::array(); vector<long long> first; string sent;
            for (auto & x : rows) {
                const string t = !visit && x["mine"] == 1 && x["note"] == "other" ? "(حدا ثاني كتب من تلفوني)" : seen(x);
                if (x["mine"] == 1) {
                    const string own = sent.empty() ? t : sent + " " + t; sent.clear();
                    if (out.empty() || out.back()["reply"] != "") { out.push_back({{"user", own}, {"reply", ""}}); first.push_back(x["id"]); }
                    else out.back()["user"] = out.back()["user"].get<string>() + "\n" + own;
                } else {
                    const string what = shown(x); if (!what.empty()) sent += (sent.empty() ? "" : " ") + what;
                    string say = t;
                    if (decode(say).size() > 240 && x["kind"] != "story") say = short_of(say); // an old ramble is not an example to follow
                    if (off_words(say) && !off_words(out.empty() ? "" : out.back()["user"].get<string>())) say = without_off(say);
                    if (trim(say).empty()) continue;
                    if (out.empty()) { out.push_back({{"user", ""}, {"reply", say}}); first.push_back(x["id"]); }
                    else { string & y = out.back()["reply"].get_ref<string &>(); y += (y.empty() ? "" : "\n") + say; }
                }
            }
            return std::make_pair(out, first);
        };
        if (from == 0) { auto x = run("SELECT min(id) i FROM (SELECT id FROM message ORDER BY id DESC LIMIT 80)"); from = x[0]["i"].is_null() ? 0 : x[0]["i"].get<long long>(); if (move) set(k, from); }
        auto [out, first] = build();
        if (out.size() > limit) {
            from = first[out.size() - limit * 6 / 10];
            if (move) set(k, from);
            std::tie(out, first) = build();
        }
        return out;
    }
    bool off_words(const string & t) { for (auto & h : tune().value("hush", json::array())) { const string k = h; if (says(t, {k.c_str()})) return true; } return false; }
    string without_off(const string & t) {
        string o, cur; auto flush = [&] { if (!off_words(cur)) o += cur; cur.clear(); };
        for (auto c : decode(t)) { cur += encode({c}); if (c == '\n' || c == '.' || c == '!' || c == 0x61F || c == 0x60C) flush(); }
        flush(); return trim(o);
    }
    static string short_of(const string & t) { size_t n = 0; string o; for (auto c : decode(t)) { o += encode({c}); if (++n > 90 && (c == '\n' || c == '.' || c == '!' || c == 0x61F)) break; } return trim(o); }
    // The long first page: written once for this stretch of talk. What she learns meanwhile is told next to his messages.
    string page() {
        const string mark = std::to_string(setting("talk_from", 0).get<long long>()) + "/" + std::to_string(closeness()) + "/" + std::to_string(guard()) + "/" + std::to_string(local(now, off).daynum);
        const json p = setting("page", nullptr);
        if (p.is_object() && p["mark"] == mark) return p["text"];
        const string t = system_prompt("");
        set("page", {{"mark", mark}, {"text", t}});
        return t;
    }

    // ---------- sleep ----------
    // She has no timetable. She falls asleep at night when the talk has gone quiet, and his message wakes her.
    bool she_sleeps(long long at) {
        const long long quiet = at - std::max(last_from(true), last_from(false)); const int h = local(at, off).hour;
        return quiet > 75 * 60 && (h < 7 || (h >= 23 && quiet > 150 * 60));
    }
    // When he usually comes back after a night, learned from him. Before she knows, seven.
    double his_morning() {
        double sum = 0; int n = 0; long long before = 0;
        for (auto & x : run("SELECT at FROM message WHERE mine=1 AND at>? ORDER BY at", {now - 21 * 86400})) {
            const long long at = x["at"]; const auto c = local(at, off);
            if (before && at - before > 4 * 3600 && c.hour >= 3 && c.hour < 12) { sum += c.hour + c.minute / 60.0; ++n; }
            before = at;
        }
        return n ? sum / n : 7.0;
    }
    // He said good night, or it is night and he has been silent for a while.
    bool he_sleeps(long long at) {
        const auto c = local(at, off); const double h = c.hour + c.minute / 60.0, up = his_morning();
        const long long quiet = at - last_from(true);
        if (says(last_one(), {"انام", "تصبحي على خير", "تصبح على خير"}) && quiet < 11 * 3600) return quiet < 6 * 3600 || h < up || h >= 20;
        return quiet > 3600 && h < up;
    }
    long long next_waking() { // his next morning, a little after he usually wakes
        const auto c = local(now, off); const long long midnight = now - (c.hour * 3600LL + c.minute * 60LL + (now + off) % 60);
        const long long up = midnight + (long long) (his_morning() * 3600) + (long long) vary(300, 2400, 1);
        long long at = up > now + 1800 ? up : up + 86400; while (at < last_from(true) + 5 * 3600) at += 86400; // someone who wrote this morning is up already
        return at;
    }

    // How long until she reads and answers: always for a reason. The thinking and the writing take their own time after that.
    json plan(const string & text, long long gap) {
        if (hurting(text) || sorry(text)) return {{"wait", 0.4}, {"why", "urgent"}};
        if (setting("absence", "natural") == "off") return {{"wait", 0.8}, {"why", "now"}};
        const double reading = 0.6 + std::min(5.0, (double) decode(text).size() * 0.03);
        const int h = local(now, off).hour;
        if (gap > 75 * 60 && h < 7) return {{"wait", 22 + reading}, {"why", "asleep"}}; // his message wakes her
        if (mood()["name"] == "زعلانة") return {{"wait", 9 + reading}, {"why", "upset"}};
        if (gap > 2 * 3600) return {{"wait", 4 + reading}, {"why", "picks up the phone"}};
        return {{"wait", reading}, {"why", "now"}};
    }

    // ---------- learning ----------
    // Appointments matter most and are easy to recognise, so they do not depend on the model.
    static bool upcoming(const string & t) {
        return says(t, {"بكرا", "بكره الصبح", "بكره المسا", "بعد بكرا", "بعد بكره", "الاسبوع الجاي", "الشهر الجاي", "عندي موعد", "عندي مقابله", "عندي فحص", "عندي امتحان", "عندي سفر", "رح اسافر", "بدي اسافر"});
    }
    static bool about_leaving(const string & t) { return says(t, {"اترك اهلي", "ترك اهله", "اترك مرتي", "ترك مرته", "اترك ولادي", "ترك ولاده", "اترك عيلتي", "ترك عيلته"}); }

    json learn_task() {
        auto rows = run("SELECT id, text FROM message WHERE mine=1 AND learned=0 ORDER BY id LIMIT 14");
        string said;
        long long upto = 0;
        for (auto & r : rows) {
            upto = r["id"];
            string t = r["text"];
            if (forbidden(t) || rude(t)) continue;
            t = statements(t);
            if (words(t).size() < 2 || about_leaving(t)) continue;
            said += "- " + t + "\n";
        }
        if (said.empty()) {
            if (upto) run("UPDATE message SET learned=1 WHERE mine=1 AND id<=?", {upto});
            return {{"none", true}};
        }
        static const char * sys =
            "استخرج من رسائل الشب معلومات ثابتة عنه هو، بتفيد بعد أسبوع. اكتب كل معلومة بسطر: النوع | الموضوع | المعلومة\n"
            "الأنواع: شخصي (اسمه، شغله، أهله، حيواناته)، تفضيل (شو بحب وشو بكره)، حدث (إشي صار معه)، موضوع (إشي رح يصير أو ما خلص ولازم نسأل عنه).\n"
            "المعلومة جملة قصيرة كاملة عنه بصيغة الغائب. اكتب بس اللي حكاه هو بوضوح، ولا تستنتج. تجاهل التحيات والأسئلة والمزح والكلام عنها. إذا ما في إشي اكتب: لا شيء";
        static const char * example =
            "الرسائل:\n- مرحبا كيفك\n- أنا اسمي رامي وبشتغل نجار\n- أخوي عمر سافر مبارح\n- بكره البصل\n- بكرا عندي فحص سواقة\n- شو رأيك؟\n\n"
            "الجواب:\nشخصي | الاسم | اسمه رامي\nشخصي | الشغل | بشتغل نجار\nحدث | أخوه عمر | أخوه عمر سافر\nتفضيل | البصل | بكره البصل\nموضوع | فحص السواقة | عنده فحص سواقة\n\n";
        static const char * grammar =
            "root ::= \"لا شيء\" | line line? line? line? line? line? line?\n"
            "line ::= kind \" | \" subject \" | \" fact \"\\n\"\n"
            "kind ::= \"شخصي\" | \"تفضيل\" | \"حدث\" | \"موضوع\"\n"
            "subject ::= [^|\\n]{2,28}\n"
            "fact ::= [^|\\n]{4,90}\n";
        return {{"none", false}, {"system", sys}, {"prompt", string(example) + "الرسائل:\n" + said + "\nالجواب:"}, {"grammar", grammar}, {"upto", upto}, {"said", said}};
    }
    json learned(long long upto, const string & output, const string & said) {
        json added = json::array(), ask = json::array();
        std::set<string> heard = stems(said);
        auto keep = [&](const json & r) {
            if (r["result"] == "added" || r["result"] == "updated") added.push_back(r["memory"]);
            if (r["result"] == "ask") ask.push_back(r["memory"]);
        };
        for (auto & row : run("SELECT text FROM message WHERE mine=1 AND learned=0 AND id<=? ORDER BY id", {upto})) {
            string t = row["text"];
            if (forbidden(t) || rude(t)) continue;
            t = statements(t);
            if (upcoming(t) && !about_leaving(t) && !hurting(t)) keep(remember("موضوع", "موعد", with_dates(t, local(now, off).daynum), false));
        }
        size_t at = 0;
        while (at < output.size()) {
            size_t nl = output.find('\n', at);
            string line = output.substr(at, nl == string::npos ? string::npos : nl - at);
            at = nl == string::npos ? output.size() : nl + 1;
            size_t a = line.find('|'), b = a == string::npos ? a : line.find('|', a + 1);
            if (b == string::npos) continue;
            string kind = trim(line.substr(0, a)), subject = trim(line.substr(a + 1, b - a - 1)), text = trim(line.substr(b + 1));
            if (kind != "شخصي" && kind != "تفضيل" && kind != "حدث" && kind != "موضوع") continue;
            if (words(text).empty() || forbidden(text) || forbidden(subject) || says(text, {"غبي", "حمار", "كلب", "تافه"})) continue;
            // How he feels right now is not who he is.
            if (kind == "شخصي" && hurting(text) && !sensitive(text)) continue;
            // The model may only keep what he really said.
            if (overlap(stems(text), heard) < 0.34) continue;
            if (about_leaving(text)) continue;
            bool repeated = false; // the rule above already kept it, with its date
            if (kind == "موضوع" || kind == "حدث")
                for (auto & m : run("SELECT text FROM memory WHERE kind='موضوع' AND subject='موعد' AND created=?", {now})) repeated |= overlap(stems(text), stems(m["text"])) >= 0.6;
            if (repeated) continue;
            keep(remember(kind, subject, text, false));
        }
        run("UPDATE message SET learned=1 WHERE mine=1 AND id<=?", {upto});
        return {{"added", added}, {"ask", ask}};
    }
    // "لا، قصدي ..." teaches her what he meant by the words before it.
    void learn_words(const string & text, long long id) {
        const string t = text; size_t at = t.find("قصدي");
        if (at == string::npos || says(t, {"مش قصدي", "ما قصدي", "شو قصدي"})) return;
        const string meant = trim(t.substr(at + strlen("قصدي")));
        if (words(meant).empty() || words(meant).size() > 14 || forbidden(meant)) return;
        auto rows = run("SELECT mine, text FROM message WHERE id<? ORDER BY id DESC LIMIT 6", {id});
        bool answered = false; // only words she had already answered can have been misunderstood
        for (auto & x : rows) { if (x["mine"] == 0) { answered = true; continue; } if (!answered) continue;
            const string was = x["text"]; if (words(was).empty() || words(was).size() > 10 || forbidden(was)) return;
            remember("كلمة", was, "لما يحكي «" + was + "» قصده " + meant, false); return; }
    }
    json one(long long id) { auto r = run("SELECT * FROM memory WHERE id=?", {id}); if (r.empty()) throw bad("no such memory"); return r[0]; }
    json remember(const string & kind, const string & subject, const string & text, bool by_hand) {
        const string subj = plain(subject);
        const auto mine = stems(text);
        for (auto & r : run("SELECT * FROM memory ORDER BY id DESC")) {
            const string old = r["text"];
            const bool same_text = plain(old) == plain(text);
            const bool near_text = overlap(mine, stems(old)) >= 0.99 && std::max(mine.size(), stems(old).size()) - std::min(mine.size(), stems(old).size()) <= 1;
            if (same_text || (near_text && r["kind"] == kind && (kind != "شخصي" || plain(r["subject"]) != subj))) {
                if (r["status"] == "refused") return {{"result", "refused"}};
                run("UPDATE memory SET updated=? WHERE id=?", {now, r["id"]});
                return {{"result", "known"}, {"memory", one(r["id"])}};
            }
        }
        // A newer fact about the same subject replaces the old one. If he wrote the old one by hand, he is asked first.
        json old = nullptr;
        if (kind == "شخصي" || kind == "تفضيل" || kind == "كلمة")
            for (auto & r : run("SELECT * FROM memory WHERE status='kept' AND kind=? ORDER BY id DESC", {kind}))
                if (plain(r["subject"]) == subj) { old = r; break; }
        const bool ask = !by_hand && (sensitive(text) || sensitive(subject) || (!old.is_null() && old["edited"] == 1));
        if (!old.is_null() && !ask) {
            run("UPDATE memory SET text=?, updated=?, edited=? WHERE id=?", {text, now, by_hand, old["id"]});
            return {{"result", "updated"}, {"memory", one(old["id"])}, {"before", old["text"]}};
        }
        run("INSERT INTO memory(kind,subject,text,status,edited,created,updated,replaces) VALUES(?,?,?,?,?,?,?,?)",
            {kind, subject, text, ask ? "ask" : "kept", by_hand, now, now, old.is_null() ? json(nullptr) : old["id"]});
        return {{"result", ask ? "ask" : "added"}, {"memory", one(last_id())}};
    }

    // True when she has not written nearly the same thing lately.
    bool fresh(const string & text) {
        const auto t = stems(text);
        for (auto & r : run("SELECT text FROM message WHERE mine=0 ORDER BY id DESC LIMIT 60")) {
            if (plain(r["text"]) == plain(text)) return false;
            const auto o = stems(r["text"]);
            if (t.size() >= 2 && o.size() >= 2 && overlap(t, o) >= 0.75 && std::max(t.size(), o.size()) <= 2 * std::min(t.size(), o.size())) return false;
        }
        return true;
    }
    long long gap_before_last() { // silence before the message she is about to answer
        auto r = run("SELECT at FROM message WHERE at<=? AND kind!='later' ORDER BY at DESC, id DESC LIMIT 2", {now});
        return r.size() < 2 ? 0 : r[0]["at"].get<long long>() - r[1]["at"].get<long long>();
    }

    // ---------- her pictures ----------
    // The model decides what to photograph; the look of her is fixed here so she stays the same person.
    static bool hand(const string & t) { return says(t, {"ايدك", "ايديكي", "كفك", "كف ايدك"}); }
    static string word_on_hand(const string & t) {
        const auto w = words(t);
        for (size_t i = 0; i < w.size(); ++i)
            if (w[i] == "كلمه" || w[i] == "مكتوب" || w[i] == "اكتبي" || w[i] == "كاتبه") {
                size_t k = i + 1;
                while (k < w.size() && (w[k] == "عليها" || w[k] == "عليه" || w[k] == "كلمه" || w[k] == "فيها")) ++k;
                static const std::set<string> stop = {"مثلا", "على", "عليها", "من", "ايدك", "وابعتي", "وابعتيلي", "وصوريها"};
                string o;
                for (size_t n = 0; k < w.size() && n < 2 && !stop.count(w[k]); ++k, ++n) o += (o.empty() ? "" : " ") + w[k];
                if (!o.empty() && !rude(o) && decode(o).size() <= 14) return o;
            }
        return "";
    }
    // His words for places, clothes and things, in the drawing model's language. These go into the picture for certain.
    static vector<std::pair<string, string>> asked_scene(const string & said) { // english, tag
        string t = said; for (auto & x : words(said)) { auto v = decode(x); if (v.size() > 3 && v[0] == 0x628) { v.erase(v.begin()); t += " " + encode(v); } } // "بفستان", "بالمطبخ"
        struct w { std::initializer_list<const char *> ar; const char * en, * tag; };
        static const w places[] = {{{"مطبخ*"}, "standing in a home kitchen", "kitchen"}, {{"بلكونه", "البلكونه", "شرفه"}, "standing on a balcony with plants", "balcony"}, {{"سرير*", "تخت*", "بغرفتك", "غرفه النوم"}, "sitting on her made bed in a cozy bedroom", "bedroom"},
            {{"بحر", "شط", "شاطئ"}, "at the seaside in summer day clothes, sea behind her", "sea"}, {{"شارع", "برا", "طالعه", "بالطريق"}, "in an old city street", "street"}, {{"سياره", "بالسياره"}, "sitting in a parked car", "car"}, {{"حديقه", "ورد", "بستان"}, "in a garden with flowers", "garden"},
            {{"محل*", "شغلك", "بالشغل"}, "behind the counter of a small flower shop", "shop"}, {{"صالون", "كنبه", "صوفا", "كنبايه"}, "sitting on a living room sofa", "sofa"}, {{"مرايه", "مرايا", "مراه"}, "taking a mirror selfie in a hallway", "mirror"}, {{"مكتبه", "كافيه", "مقهي", "قهوه برا"}, "at a cafe table", "cafe"}, {{"ثلج"}, "outside in light snow, warm coat", "snow"}, {{"مطر", "شتا"}, "by a window on a rainy day", "rain"}};
        static const w clothes[] = {{{"فستان*"}, "dress", ""}, {{"تنوره*"}, "long skirt and blouse", ""}, {{"بلوزه*", "بلوز*"}, "blouse", ""}, {{"قميص*"}, "shirt", ""}, {{"جاكيت*", "معطف*", "كبوت"}, "jacket", ""}, {{"كنزه*", "سويتر", "بلوفر"}, "knitted sweater", ""}, {{"بيجاما*", "بجامه*"}, "loose cotton pajamas", ""}, {{"جينز"}, "jeans and a shirt", ""}, {{"ثوب", "مطرز"}, "embroidered traditional dress", ""}};
        static const w colors[] = {{{"احمر", "حمرا"}, "red", ""}, {{"اخضر", "خضرا"}, "green", ""}, {{"ازرق", "زرقا"}, "blue", ""}, {{"اسود", "سودا"}, "black", ""}, {{"ابيض", "بيضا"}, "white", ""}, {{"اصفر", "صفرا"}, "yellow", ""}, {{"زهري", "وردي"}, "pink", ""}, {{"بنفسجي"}, "purple", ""}, {{"بني"}, "brown", ""}, {{"برتقالي"}, "orange", ""}, {{"بيج"}, "beige", ""}};
        static const w things[] = {{{"فنجان", "قهوه", "شاي", "كاسه"}, "holding a cup", ""}, {{"ورده", "وردات", "باقه"}, "holding a flower", ""}, {{"كتاب"}, "holding a book", ""}, {{"بسه", "قطه", "البسه"}, "with a cat", ""}, {{"بتطبخي", "طبخ*"}, "cooking", "kitchen"}, {{"بتضحكي", "ضحكه*", "مبتسمه"}, "laughing", ""}, {{"نظاره", "نظارات"}, "wearing glasses", ""}, {{"واقفه"}, "standing", ""}, {{"قاعده"}, "sitting", ""}};
        vector<std::pair<string, string>> o;
        for (auto & x : places) if (says(t, x.ar)) { o.push_back({x.en, x.tag}); break; }
        string color, wear;
        for (auto & x : colors) if (says(t, x.ar)) { color = x.en; break; }
        for (auto & x : clothes) if (says(t, x.ar)) { wear = x.en; break; }
        if (!color.empty() || !wear.empty()) o.push_back({"wearing a " + (color.empty() ? "" : color + " ") + (wear.empty() ? "top" : wear), ""});
        for (auto & x : things) if (says(t, x.ar)) o.push_back({x.en, x.tag});
        return o;
    }
    json photo_task(const string & asked) {
        if (wants(asked) == "no") return {{"none", true}};
        auto c = local(now, off);
        if (hand(asked)) {
            const string w = word_on_hand(asked);
            return {{"none", false}, {"ready", {{"kind", "hand"}, {"word", w}, {"about", "كف إيدها" + (w.empty() ? string() : " ومكتوب عليها " + w)}, {"caption", ""},
                {"prompt", "Close-up phone photo of a young adult woman's open empty palm facing the camera, one hand, five fingers spread, clean fair skin, no writing, " + string(c.hour >= 18 || c.hour < 6 ? "warm lamp light" : "soft window light") + ", realistic smartphone photo"}}}};
        }
        const string on = wearing();
        string sys = "You turn a man's Palestinian Arabic request into the exact picture his girlfriend (24, adult) takes of herself with her phone. She is alone in it, fully dressed, everyday and natural. "
                     "What he asked to SEE HER DOING comes first and must be kept exactly, even if it is unusual. Then the place, the clothes and things he named. Fill in only what he left open.\n"
                     "Lines:\nclear: yes, or no if you cannot tell what he wants to see\nmeans: his request in English, literally\ndoes: She is ... (the action or pose, with face and hands)\nplace: where\nwears: clothes with colour\nlight: the light\nabout: 3 to 7 Arabic words saying what is in it\ncaption: a very short Palestinian message to him, plain and natural\n\n"
                     "Example request: صوريلي حالك وإنتي بتغمزيلي\nclear: yes\nmeans: take a photo of yourself winking at me\ndoes: She is winking at the camera with one eye closed and a playful smile\nplace: on the living room sofa\nwears: a cream sweater\nlight: soft daylight\nabout: بغمزلك من عالكنبة\ncaption: هيك منيح؟";
        string prompt = "Time: " + string(c.hour < 5 ? "late night" : c.hour < 11 ? "morning" : c.hour < 17 ? "afternoon" : c.hour < 20 ? "evening" : "night") + ".\n";
        const auto must = asked_scene(asked);
        if (!on.empty()) prompt += "She told him she is wearing now: " + on + ". Keep it unless he asks for other clothes.\n";
        for (auto & x : must) prompt += "The picture must show her " + x.first + ".\n";
        string talk; for (auto & x : run("SELECT mine, text FROM (SELECT id, mine, text FROM message WHERE at<=? AND media IS NULL ORDER BY id DESC LIMIT 6) ORDER BY id", {now})) if (!forbidden(x["text"])) talk += string(x["mine"] == 1 ? "He: " : "She: ") + cut(x["text"], 120) + "\n";
        if (!talk.empty()) prompt += "Just before:\n" + talk;
        if (asked.empty()) {
            auto old = run("SELECT extra FROM message WHERE media='photo' AND mine=0 AND extra IS NOT NULL ORDER BY id DESC LIMIT 4");
            for (auto & o : old) prompt += "Not again: " + json::parse(o["extra"].get<string>()).value("about", "") + "\n";
            prompt += "Request: (she sends one on her own, fitting the talk)\n";
        } else prompt += "Request: " + cut(asked, 240) + "\n";
        static const char * grammar = "root ::= \"clear: \" (\"yes\" | \"no\") \"\\nmeans: \" en \"\\ndoes: She is \" en \"\\nplace: \" en \"\\nwears: \" en \"\\nlight: \" en \"\\nabout: \" ar \"\\ncaption: \" cap\nen ::= [a-zA-Z0-9 ,.'-]{3,150}\nar ::= [^\\n]{4,60}\ncap ::= [^\\n]{2,60}\n";
        return {{"none", false}, {"system", sys}, {"prompt", prompt}, {"grammar", grammar}, {"limit", 260}};
    }
    // What she said she has on, the last few hours. A picture that says something else would make her a liar.
    string wearing() {
        for (auto & x : run("SELECT text FROM message WHERE mine=0 AND at<=? AND at>? ORDER BY id DESC LIMIT 40", {now, now - 6 * 3600})) {
            const string t = x["text"];
            if (!says(t, {"لابسه", "لبست", "البس"})) continue;
            for (auto & k : asked_scene(t)) if (k.first.rfind("wearing", 0) == 0) return k.first.substr(8);
        }
        return "";
    }
    static bool elsewhere(const string & t) { for (auto w : {"bed", "blanket", "sofa", "kitchen", "balcony", "car", "street", "garden", "cafe", "beach", "sea", "desk", "mirror"}) if ((" " + t + " ").find(string(" ") + w) != string::npos) return true; return false; }
    // Only her, dressed, in an ordinary scene.
    // A thought may be about a friend or a mother; only what she would never write stays out of it.
    static bool denies_in_english(const string & t) {
        string low = " "; for (char c : t) low += c == '\n' ? ' ' : (char) tolower((unsigned char) c); low += " ";
        for (auto n : {" an ai", " ai ", "language model", "i don't have", "i do not have", "i don't eat", "i don't sleep", "i can't eat", "i can't taste", "i can't smell", "i don't get", "i don't dream", "not human", "not a person", "not a human", "virtual", " program", "no body", "physical form", "i don't own"}) if (low.find(n) != string::npos) return true;
        return false;
    }
    static bool clean_thought(const string & text) {
        string low; for (char c : text) low += (char) tolower((unsigned char) c);
        for (auto n : {"nude", "naked", "topless", "lingerie", "panties", "erotic", "penis", "vagina", "orgasm", " sex ", "sexual", "fuck", "suicide", "as an ai", "language model"}) if ((" " + low + " ").find(n) != string::npos) return false;
        return true;
    }
    static bool decent(const string & text) {
        string low;
        for (char c : text) low += (char) tolower((unsigned char) c);
        static const char * never[] = {"nude", "naked", "topless", "lingerie", "underwear", "bikini", "bra", "panties", "cleavage", "sexy", "seductive", "erotic", "shower", "bath", "towel", "swimsuit", "child", "children", "girl", "boy", "kid", "baby", "teen", "teenage", "teenager",
                                       "school", "uniform", "man", "boyfriend", "husband", "couple", "friend", "people", "family", "mother", "father", "gun", "knife", "blood", "cigarette", "alcohol", "wine", "beer", "bare", "undressed", "strapless", "sheer"};
        for (auto n : never) for (size_t at = 0; (at = low.find(n, at)) != string::npos; ++at) {
            const size_t e = at + strlen(n);
            if ((at == 0 || !isalpha((unsigned char) low[at - 1])) && (e >= low.size() || !isalpha((unsigned char) low[e]) || (low[e] == 's' && (e + 1 >= low.size() || !isalpha((unsigned char) low[e + 1]))))) return false;
        }
        return true;
    }
    // The chat is open and he went silent: she goes on by herself, like anyone who still has something to say.
    json nudge_task() {
        const json none = {{"none", true}};
        const string level = setting("initiative", "some"), feeling = mood()["name"];
        if (guard() > 0 || level == "off" || feeling == "خطر" || setting("quiet", 0).get<long long>() > now) return none;
        auto rows = run("SELECT mine, text, at, kind, media FROM message WHERE kind!='later' AND at<=? ORDER BY at DESC, id DESC LIMIT 12", {now});
        if (rows.empty() || rows[0]["mine"] == 1) return none;
        int before = 0; string his, hers = rows[0]["text"];
        for (auto & r : rows) { if (r["mine"] == 1) { his = r["text"]; break; } before += r["kind"] == "nudge"; }
        if (rows[0]["kind"] != "nudge" && !leaving_now(his) && now - last_from(true) < 1800) { if (const string t = silent_about(); !t.empty()) return {{"none", false}, {"list", "nudge"}, {"wait", vary(40, 80, 21)}, {"system", page()}, {"prompt", now_line() + t + " رسالة وحدة قصيرة بالفلسطيني.\n\nالرسالة:"}}; }
        const bool peace = feeling == "بتراضيه", moved = peace || feeling == "قلقانة" || heartfelt(his);
        // After a word that ends the talk there is nothing to add. She goes on when something is still open, twice at most.
        if (his.empty() || leaving_now(his) || leaving_now(hers) || before >= (moved ? 2 : 1)) return none;
        const string how = peace ? "هو زعلان، راضيه بكلمة صادقة وجديدة." : feeling == "قلقانة" ? "بالك عنده من اللي حكاه. طمني عليه." : asking(hers) ? "سألتيه وما جاوب. خففي عليه بكلمة، أو احكي إنتِ رأيك بنفس الموضوع. لا تعيدي السؤال." : heartfelt(his) ? "كمّلي نفس الإحساس بكلمة منك." : "ضيفي على اللي حكيتيه قبل شوي إشي عن نفس الموضوع.";
        return {{"none", false}, {"list", peace ? "peace" : asking(hers) ? "nudge_asked" : feeling == "قلقانة" ? "worry" : "nudge"}, {"wait", peace ? vary(45, 90, 2) : before ? vary(260, 420, 3) : vary(75, 170, 4)}, {"system", page()},
                {"prompt", string("إنتو بنص المحادثة وهو سكت من كم دقيقة. ") + now_line() + "آخر كلامه: «" + cut(his, 200) + "». آخر كلامك: «" + cut(hers, 200) + "».\nاكتبيله رسالة وحدة قصيرة بالفلسطيني: " + how + " لا تعيدي كلامك، ولا تعاتبيه.\n\nالرسالة:"}};
    }
    // He closed the app. What she had already put into words for later stays planned; nothing is made up for her.
    json leave() { return {{"planned", json::array()}}; }
    // He closed the app before her answer was out. A draft she had already written is sent; otherwise she answers when he is back.
    json leave_answer(const json & drafts) {
        const string his = unanswered(); const json none = {{"planned", json::array()}}; if (his.empty()) return none;
        if (danger(his)) { // help never waits for a brain
            if (run("SELECT count(*) n FROM message WHERE kind='later' AND note='wrote'")[0]["n"] > 0) return none; const string l = line("danger"); if (l.empty()) return none;
            run("INSERT INTO message(mine,text,at,kind,note) VALUES(0,?,?,'later','wrote')", {l, now + 3}); return {{"planned", {{{"id", last_id()}, {"text", l}, {"at", now + 3}}}}, {"answered", false}};
        }
        const string w = wish(his); if (drafts.empty() || !(w.empty() || w == "longing")) return none;
        const json o = choose(drafts, true); if (o["parts"].empty() || o["score"].get<double>() <= 0.6) return none;
        json put = json::array(); long long at = now + 7;
        for (auto & x : o["parts"]) { run("INSERT INTO message(mine,text,at,kind) VALUES(0,?,?,'chat')", {x, at}); put.push_back({{"id", last_id()}, {"text", x}, {"at", at}}); at += 2 + (long long) decode(x.get<string>()).size() / 12; }
        run("DELETE FROM setting WHERE key IN('edit_note','react_note','situation','plan_note')"); return {{"planned", put}, {"answered", true}};
    }
    // ---------- her own words for what is planned ----------
    json own_task() {
        for (auto & r : run("SELECT id, at, text, extra FROM message WHERE kind='later' AND extra IS NOT NULL AND at>? ORDER BY at", {now + 5})) {
            const json x = json::parse(r["extra"].get<string>()); if (!x.contains("say") || x.value("worded", false) || x.value("tries", 0) >= 3) continue;
            return {{"none", false}, {"id", r["id"]}, {"table", "message"}, {"system", system_prompt("", r["at"])}, {"hint", x.value("must", false) ? "بدها تذكره: " + x.value("fact", r["text"].is_null() ? string("") : r["text"].get<string>()) : x["say"].get<string>().rfind("اتصلتي فيه", 0) == 0 ? string("رنّت عليه وما رد") : string("")}, {"at", r["at"]}, {"prompt", own_prompt(x["say"], x.value("status", false))}};
        }
        for (auto & r : run("SELECT id, at, extra FROM status WHERE mine=0 AND text='' AND kind='text' AND extra IS NOT NULL AND gone>? ORDER BY at", {now})) {
            const json x = json::parse(r["extra"].get<string>()); if (!x.contains("say") || x.value("tries", 0) >= 3) continue;
            return {{"none", false}, {"id", r["id"]}, {"table", "status"}, {"system", system_prompt("", r["at"])}, {"hint", "بتنزّل حالة"}, {"at", r["at"]}, {"prompt", own_prompt(x["say"], true)}};
        }
        return {{"none", true}};
    }
    string own_prompt(const string & say_, bool up) {
        string avoid; for (auto & r : run("SELECT text FROM message WHERE mine=0 AND text!='' ORDER BY id DESC LIMIT 5")) avoid += "- " + cut(r["text"], 80) + "\n";
        return say_ + (up ? "\nاكتبي سطر واحد قصير لحالتك (ستوري) بالفلسطيني، زي ما بتنزّل أي بنت: مش رسالة إله، وبدون هاشتاغ." : "\nاكتبيله رسالة وحدة قصيرة بالفلسطيني، زي ما بتكتب بنت عالواتساب. بدون شرح.") + (avoid.empty() ? "" : "\nلا تعيدي من رسايلك الأخيرة:\n" + avoid) + "\n" + (up ? "الحالة:" : "الرسالة:");
    }
    json own_done(const string & table, long long id, const json & texts) {
        const bool up = table == "status"; auto r = run(up ? "SELECT id, at, text, extra FROM status WHERE id=?" : "SELECT id, at, text, extra, note FROM message WHERE id=?", {id}); if (r.empty() || r[0]["extra"].is_null()) return {{"text", ""}};
        json x = json::parse(r[0]["extra"].get<string>()); const string say_ = x.value("say", ""), fact = x.value("fact", r[0]["text"].get<string>()); const auto about = stems(say_ + " " + fact);
        string best; double top = -0.4;
        for (auto & d : texts) {
            string t = trim(without_notes(own_dialect(d))); for (auto k : {"الرسالة:", "الحالة:", "«", "»", "\""}) t = trim(replaced(t, k, "")); if (up) t = trim(t.substr(0, t.find('\n')));
            const auto w = words(t); if (w.size() < (up ? 1u : 2u) || w.size() > (up ? 16u : 26u) || copied(t) || said_before(t) || canned(t) || bookish(t) || breaks_role(t) || explicit_words(t) || denies_herself(t) || forbidden(t)) continue;
            if (up && run("SELECT count(*) n FROM status WHERE mine=0 AND text=?", {t})[0]["n"] > 0) continue;
            double v = 1.5 * overlap(stems(t), about) - 0.6 * hollow(t) - (w.size() > 14 ? 0.1 * (double) (w.size() - 14) : 0); if (says(t, {"انتي", "حبيبتي"})) v -= 4; if (!up && says(t, {"عنده", "كان عنده", "معه", "هو كان"})) v -= 2.5;
            if (x.value("must", false) && !fact.empty()) { const size_t at_ = fact.find("الساعة "); const string hour_ = at_ == string::npos ? "" : plain(fact.substr(at_ + strlen("الساعة "))); if (!hour_.empty() && plain(t).find(hour_) == string::npos) continue; if (overlap(stems(fact), stems(t)) < 0.34) continue; } // a reminder that forgets what it is about is none
            if (v > top) { top = v; best = t; }
        }
        x["fact"] = fact; x["tries"] = x.value("tries", 0) + 1; if (!best.empty()) { x["worded"] = true; if (up) x.erase("say"); }
        if (up) run("UPDATE status SET text=?, extra=? WHERE id=?", {best, best.empty() ? json(x.dump()) : json(nullptr), id}); else run("UPDATE message SET text=?, extra=? WHERE id=?", {best.empty() ? json(fact) : json(best), x.dump(), id});
        return {{"text", best}, {"id", id}, {"at", r[0]["at"]}, {"table", table}, {"again", best.empty() && x["tries"].get<int>() < 3}};
    }
    long long say_later(long long at, const string & say_, const json & note = nullptr) { run("INSERT INTO message(mine,text,at,kind,note,extra) VALUES(0,'',?,'later',?,?)", {at, note, json{{"say", say_}, {"must", false}}.dump()}); return last_id(); }
    // Speaking of hands puts hands into the picture. They are only mentioned when what she does needs them; otherwise they stay outside, which also spares redrawing them.
    static string hands_line(const string & scene) {
        string t = " "; for (char c : scene) t += (char) tolower((unsigned char) c);
        for (auto w : {"hand", "finger", "hold", "thumb", "wav", "cup", "coffee", "drink", "eat", "cook", "read", "book", "tying", "ponytail", "hair up", "peace", "heart", "point", "kiss", "danc", "phone", "mirror", "cat", "arms", "stir", "carry", "paint", "writ", "type", "typing", "make", "making", "cover", "touch", "stretch", "hug", "walk", "stand", "whole body", "full body"}) if (t.find(w) != string::npos) return ", natural hands, each hand with four fingers and a thumb";
        return ". Close selfie, head and shoulders only, her hands are outside the picture";
    }
    json photo_ready(const string & output, const string & asked) {
        auto field = [&](const string & k) { size_t a = output.find(k + ": "); if (a == string::npos) return string(); a += k.size() + 2; return trim(output.substr(a, output.find('\n', a) - a)); };
        string does_ = field("does"); const string place = field("place"), wears = field("wears"), light = field("light"); string about = field("about"), caption = field("caption");
        const long long asked_before = setting("photo_question", 0).get<long long>();
        if (!asked.empty() && field("clear") == "no" && asked_scene(asked).empty() && now - asked_before > 600) { // asked once, before any drawing, instead of a wrong picture after minutes
            set("photo_question", now);
            return {{"ready", nullptr}, {"ask", "شو بدك تشوف بالزبط؟ احكيلي بكلمتين وبتصورها"}};
        }
        for (auto w : {"winking", "wink"}) if (const size_t at = does_.find(w); at != string::npos) { does_.replace(at, strlen(w), "winking, her left eye closed and her right eye wide open"); break; } // "winking" alone closes both
        const string does = does_;
        string scene = does.size() < 8 ? "" : does + (place.empty() ? "" : ", " + place) + (wears.empty() ? "" : ", wearing " + (wears.rfind("wearing ", 0) == 0 ? wears.substr(8) : wears)) + (light.empty() ? "" : ", " + light);
        const bool ok = scene.size() >= 15 && decent(scene); // anything else falls back to a plain selfie
        if (!ok) { scene = "She is taking a relaxed selfie at home by the window, wearing " + (wearing().empty() ? string("a knitted sweater") : wearing()) + ", soft light"; about = "سيلفي بالبيت جنب الشباك"; caption = ""; }
        const auto must = asked_scene(asked);
        string low = scene, add; for (auto & ch : low) ch = (char) tolower((unsigned char) ch);
        bool moved = false;
        for (auto & x : must) {
            const string key = x.second.empty() ? x.first.substr(x.first.rfind(' ') + 1) : x.second;
            if (low.find(key) == string::npos) { add += (add.empty() ? "" : ", ") + x.first; moved |= !x.second.empty(); }
        }
        if (moved) { scene = "She is " + add + (ok && !does.empty() && place.empty() ? "" : "") + ". " + (ok && !elsewhere(does) ? does : string("She is smiling at the camera")) + (wears.empty() || add.find("wearing") != string::npos || !decent(wears) ? "" : ", wearing " + wears) + ", soft natural light"; about = cut(asked, 60); }
        else if (!add.empty()) scene = "She is " + add + ". " + scene;
        if (words(caption).empty() || rude(caption) || explicit_words(caption) || bookish(caption) || off_subject(caption)) caption = "";
        return {{"ready", {{"kind", "self"}, {"word", ""}, {"about", about.empty() ? "صورة إلها" : about}, {"caption", without_notes(caption)},
            {"prompt", "Candid everyday smartphone photo. " + scene + (scene.back() == '.' ? "" : ".") + " She is the same 24 year old adult woman with exactly the same face, eyes, nose, lips and hair, " + tune().value("look", "natural build") + ". Fully dressed, " + tune().value("photo_style", "natural and unposed") + ", realistic skin" + hands_line(scene)}}}};
    }

    // ---------- the album ----------
    // Pictures taken ahead of time, so asking for one does not stop the talk and she can send one by herself.
    struct shot { const char * tag, * en, * ar; bool night; };
    static const vector<shot> & shots() {
        static const vector<shot> v = {
            {"kitchen", "standing in a small home kitchen making coffee, steam rising", "بالمطبخ بعمل قهوة", false}, {"balcony", "leaning on a balcony rail with potted plants, city roofs behind her", "عالبلكونة", false}, {"smile", "taking a close selfie at home, laughing at the camera", "سيلفي وبضحكلك", false},
            {"sofa", "sitting cross legged on a sofa under a blanket, lamp light", "عالكنبة تحت الحرام", true}, {"mirror", "taking a mirror selfie in a hallway before going out", "سيلفي بالمراية قبل ما أطلع", false}, {"street", "walking in an old stone city street, looking back at the camera", "ماشية بالبلد القديمة", false},
            {"cafe", "at a small cafe table with a cup of coffee, smiling", "بالكافيه", false}, {"bedroom", "sitting on her made bed in loose cotton pajamas, messy hair, warm lamp", "قبل النوم بشعر منكوش", true}, {"cat", "sitting on the floor playing with a grey cat", "مع البسة", false}, {"rain", "by a window with rain drops, holding a warm mug", "عالشباك والدنيا بتشتي", false},
            {"car", "selfie sitting in a parked car, sunglasses on her head", "بالسيارة", false}, {"garden", "in a garden with red anemone flowers", "بين الورد", false}, {"cook", "stirring a pot in the kitchen, apron on, laughing", "بطبخ وخربت الدنيا", false}, {"book", "reading a novel on a chair by the window", "بقرأ رواية", false},
            {"sea", "at the seaside in a summer dress, wind in her hair, sea behind her", "عالبحر", false}, {"night", "night selfie by the window, city lights behind her", "بالليل عالشباك", true}};
        return v;
    }
    // What he asks to see, and what they talk about, is what she has ready first.
    bool wanted(const string & tag) {
        for (auto & x : run("SELECT text FROM message WHERE at<=? ORDER BY id DESC LIMIT 60", {now})) for (auto & k : asked_scene(x["text"])) if (k.second == tag) return true;
        return false;
    }
    json album_task() {
        static const char * wear[] = {"a mustard sweater", "a white blouse and jeans", "a green shirt", "a light blue dress", "a grey hoodie", "a red cardigan", "a striped long sleeve top", "a black turtleneck", "a pink sweater", "a denim jacket over a white shirt"};
        static const char * worn[] = {"الكنزة الخردلية", "البلوزة البيضا", "القميص الأخضر", "الفستان الأزرق", "الهودي الرمادي", "الجاكيت الأحمر", "البلوزة المخططة", "البلوزة السودا", "الكنزة الزهرية", "الجاكيت الجينز"};
        const shot * best = nullptr; double least = 1e9;
        for (auto & x : shots()) { // the scenes she has least of, and saw longest ago
            auto n = run("SELECT count(*) n, coalesce(max(made),0) m, coalesce(sum(used=0),0) u FROM album WHERE tag=?", {x.tag});
            const double v = (double) n[0]["u"].get<long long>() * 100 + (double) n[0]["n"].get<long long>() * 10 + (n[0]["m"].get<long long>() > now - 86400 ? 5 : 0) + (wanted(x.tag) ? -30 : 0);
            if (v < least) { least = v; best = &x; }
        }
        const bool dressed = string(best->en).find("pajamas") != string::npos || string(best->en).find("dress") != string::npos;
        // What he picked for her comes up again: every third time she wears his favourite.
        size_t on = in_turn(10, "wear"); { const json liked = setting("likes_on_her", json::object()); int most = 0; if (in_turn(3, "his_choice") == 0) for (size_t i = 0; i < 10; ++i) if (liked.value(string(worn[i]), 0) > most) { most = liked[worn[i]]; on = i; } }
        return {{"tag", best->tag}, {"about", best->ar}, {"wear", dressed ? json(nullptr) : json(worn[on])}, {"kind", "self"}, {"word", ""},
            {"prompt", "Candid everyday smartphone photo. The same 24 year old adult woman with exactly the same face, eyes, nose, lips and hair, " + tune().value("look", "natural build") + ". She is " + best->en + (dressed ? "" : string(", wearing ") + wear[on]) +
                ". Fully dressed, " + tune().value("photo_style", "natural and unposed") + ", realistic skin, natural hands, each hand with four fingers and a thumb"}};
    }
    json album_pick(const string & asked_, bool near_ = false) {
        const string asked = near_ ? "" : asked_; // the nearest she has, while the one he asked for is being taken
        const auto must = asked_scene(asked);
        const int h = local(now, off).hour; const bool dark = h >= 20 || h < 6;
        string tag; for (auto & x : must) if (!x.second.empty() && tag.empty()) tag = x.second;
        for (auto & x : must) if (x.second.empty()) return {{"none", true}}; // a colour or a thing he named has to be drawn
        // Anything beyond "send me a picture of you" is a wish of its own, and is drawn the way he said it.
        if (!asked.empty() && tag.empty()) {
            static const std::set<string> plain_wish = {"ابعتي", "ابعتيلي", "ابعثيلي", "بعتيلي", "بعثيلي", "ابعثي", "صوره", "صورتك", "الك", "وحده", "هسا", "بدي", "اشوف", "اشوفك", "وجهك", "حلوه", "احلي", "صوريلي", "حالك", "ورجيني", "فرجيني", "وريني", "ممكن", "سيلفي", "لو", "سمحتي", "حبيبتي", "يلا", "كمان", "اه", "شكلك", "اليوم", "خليني", "منك", "عندك", "في", "شي", "اشي", "بصوره", "نفسي", "لي", "الي", "ترسلي", "ارسليلي", "تبعتيلي"};
            for (auto & x : words(asked)) if (!plain_wish.count(x) && x != plain(her_name)) return {{"none", true}};
        }
        if (!wearing().empty() && !asked.empty()) return {{"none", true}}; // she just said what she has on
        json rows = tag.empty() ? run("SELECT * FROM album WHERE used=0 ORDER BY id") : run("SELECT * FROM album WHERE used=0 AND (tag=? OR (?='kitchen' AND tag='cook')) ORDER BY id", {tag, tag});
        if (asked.empty()) { json near = json::array(); for (auto & x : rows) if (wanted(x["tag"])) near.push_back(x); if (!near.empty()) rows = near; }
        vector<json> fit, rest;
        for (auto & r : rows) { bool night = false; for (auto & x : shots()) if (r["tag"] == x.tag) night = x.night; (night == dark || !tag.empty() ? fit : rest).push_back(r); }
        auto & from = fit.empty() ? rest : fit;
        if (from.empty()) return {{"none", true}};
        json r = from[0];
        run("UPDATE album SET used=? WHERE id=?", {now, r["id"]});
        r["none"] = false; r["caption"] = "";
        return r;
    }

    // ---------- one thought at a time ----------
    // While the app is allowed to stay awake: is there something she would write right now?
    json moment_task() {
        const json none = {{"none", true}};
        const string level = setting("initiative", "some"), feeling = mood()["name"];
        if (guard() > 0 || level == "off" || feeling == "خطر" || last_from(true) == 0 || setting("quiet", 0).get<long long>() > now || he_sleeps(now) || she_sleeps(now) || (at_work(now) && now - last_from(true) > 1800)) return none;
        const string his = last_words();
        const long long since = now - last_from(true), hers = now - last_from(false);
        const auto mine = run("SELECT count(*) n FROM message WHERE mine=0 AND kind IN('moment','first') AND at>?", {last_from(true)})[0]["n"].get<long long>();
        const int most = feeling == "بتراضيه" || feeling == "قلقانة" ? 3 : 2; // after that she waits for him, like anyone with some pride
        if (mine >= most || (mine && hers < (mine == 1 ? 5400 : 4 * 3600))) return none;
        const bool bye = leaving_now(last_one());
        const json h = heart(); const string mind = now - h.value("mind_at", 0LL) < 60 * 3600 ? from_dates(h["mind"], local(now, off).daynum) : "";
        string why; const char * list = feeling == "بتراضيه" ? "peace" : !bye && since < 1800 && mine == 0 ? "soon" : feeling == "قلقانة" ? "worry" : !mind.empty() ? "mind" : "miss";
        if (feeling == "بتراضيه") why = "هو زعلان منك. راضيه بكلمة صادقة وجديدة عن الإشي اللي ضايقه، بدون ما تحسسيه بالذنب.";
        else if (!bye && since >= 240 && since < 1800 && mine == 0) why = "انقطع الحكي بالنص. كمّلي من وين وقفتوا.";
        else if (feeling == "قلقانة" && since >= 2400) why = "كان متضايق وبالك لسا عنده. طمني عليه.";
        else if (!mind.empty() && since >= (bye ? 5400 : 3600)) why = "لسا ببالك اللي حكالك إياه: «" + mind + "». اسأليه شو صار فيه.";
        else if (since >= 4 * 3600) why = "اشتقتيله. احكيها بطريقتك، بجملة، وبإشي من حكيكم.";
        if (why.empty()) return none;
        if (since >= 4 * 3600 && mine == 0) { // missing him is more than a line of text
            if (setting("calls", "on") == "on" && wants_calls() && now - setting("called", 0).get<long long>() > 20 * 3600) { set("called", now); return {{"none", false}, {"kind", "call"}}; }
            if (setting("photos", "on") == "on" && run("SELECT count(*) n FROM album WHERE used=0")[0]["n"] > 0 && run("SELECT count(*) n FROM message WHERE mine=0 AND media='photo' AND at>?", {now - 20 * 3600})[0]["n"] == 0) return {{"none", false}, {"kind", "photo"}};
        }
        return {{"none", false}, {"kind", "text"}, {"note", string(list) == "mind" || string(list) == "worry" ? json("mind") : json(nullptr)}, {"list", list}, {"system", page()}, {"prompt", "هو بعيد عن المحادثة هسا. " + now_line() + "آخر كلامه: «" + cut(his, 180) + "». " + why + " اكتبي رسالة وحدة قصيرة بالفلسطيني، بدون عتاب إنه ما رد.\n\nالرسالة:"}};
    }
    // They talk on the phone: he has called, or asked her to.
    bool wants_calls() { if (run("SELECT count(*) n FROM message WHERE media='call'")[0]["n"] > 0) return true; for (auto & x : run("SELECT text FROM message WHERE mine=1 ORDER BY id DESC LIMIT 200")) if (says(x["text"], {"اتصلي*", "رني علي", "نحكي صوت", "ليش ما بتتصلي"})) return true; return false; }

    // ---------- calls ----------
    json call_open(bool he = true) {
        const string his = last_words();
        const long long gap = last_from(true) ? now - last_from(true) : 0;
        static const vector<string> ways = {"علّقي على إشي من آخر حكيكم.", "بيّني إنك كنتِ بتستنيه يتصل.", "استقبليه بمزحة عن إنه اتصل.", "بيّني إنك مبسوطة تسمعي صوته، بطريقتك.", "اسأليه عن إشي محدد حكاه."};
        auto before = run("SELECT text FROM message WHERE media='callsaid' AND mine=0 ORDER BY id DESC LIMIT 6");
        string avoid; for (auto & r : before) avoid += "- " + cut(r["text"], 80) + "\n";
        return {{"system", page()}, {"prompt", now_line() + (he ? string("رن التلفون ورديتِ عليه هسا. ") : string("اتصلتِ فيه ورد عليكي هسا. ")) + (his.empty() ? "" : "آخر كلامه بالرسايل: «" + cut(his, 160) + "». ") + (gap > 6 * 3600 ? "إلكم ساعات ما حكيتوا. " : "") + (he ? ways[now - last_from(true) < 1800 && !his.empty() ? 0 : in_turn(ways.size(), "call")] : string("إنتِ اللي اتصلتي. احكيله ليش: اشتقتيله، أو بالك عنده، أو عن آخر حكيكم.")) +
            " جملة وحدة محكية وقصيرة، بدون إيموجي." + (avoid.empty() ? "" : "\nلا تعيدي هدول:\n" + avoid) + "\n\nالجملة:"}};
    }


    // ---------- things she finds on the internet ----------
    // Only the name of an interest, or the words he asked to search for, ever leave the phone.
    // His wish becomes a search: what kind of thing, and the words that find it.
    json search_task(const string & asked) {
        if (setting("internet", "on") != "on" || forbidden(asked)) return {{"none", true}};
        const json l = setting("last_search", nullptr);
        if (l.is_object() && now - l["at"].get<long long>() < 1800 && says(asked, {"غيرها", "وحده ثانيه", "كمان وحده", "بدي غيرها", "مش هاي", "اشي ثاني"})) {
            json n = l; n["index"] = l["index"].get<int>() + 1; n["at"] = now; set("last_search", n);
            return {{"none", false}, {"ready", {{"kind", n["kind"]}, {"query", n["query"]}, {"interest", ""}, {"seed", n["index"]}}}};
        }
        string talk; for (auto & x : run("SELECT mine, text FROM (SELECT id, mine, text FROM message WHERE at<=? AND media IS NULL ORDER BY id DESC LIMIT 5) ORDER BY id", {now})) if (!forbidden(x["text"])) talk += string(x["mine"] == 1 ? "هو: " : "هي: ") + cut(x["text"], 100) + "\n";
        return {{"none", false}, {"system", "You turn a Palestinian Arabic wish into one good internet search. If he only says 'the most beautiful picture', choose a concrete breathtaking subject yourself."},
            {"prompt", "Talk:\n" + talk + "Wish: " + cut(asked, 200) + "\n\nkind: song, picture or fact\nquery: for a picture 2 to 5 English words; for a song the singer or title in Arabic; for a fact the name of the thing in Arabic\n\n"
                "أشوف شطارتك ابعتيلي أحلى صورة\nkind: picture\nquery: northern lights over mountains\n\nهاتي إشي لفيروز\nkind: song\nquery: فيروز\n\nشو قصة كوكب زحل\nkind: fact\nquery: كوكب زحل\n\n" + cut(asked, 200) + "\n"},
            {"grammar", "root ::= (\"kind: picture\\nquery: \" en) | (\"kind: \" (\"song\" | \"fact\") \"\\nquery: \" ar)\nen ::= [a-zA-Z0-9 -]{3,60}\nar ::= [^\\n]{2,50}\n"}};
    }
    json search_done(const string & asked, const string & out) {
        auto field = [&](const string & k) { size_t a = out.find(k + ": "); if (a == string::npos) return string(); a += k.size() + 2; return trim(out.substr(a, out.find('\n', a) - a)); };
        const string kind = field("kind"), query = field("query");
        if ((kind != "song" && kind != "picture" && kind != "fact") || words(query).empty() || forbidden(query) || !decent(query)) return share_task(asked);
        set("last_search", {{"kind", kind}, {"query", query}, {"index", 0}, {"at", now}});
        return {{"none", false}, {"kind", kind}, {"query", cut(query, 60)}, {"interest", ""}, {"seed", 0}};
    }
    json share_task(const string & asked) {
        if (setting("internet", "on") != "on") return {{"none", true}};
        const vector<interest> all = interests();
        const interest * pick = nullptr;
        if (!asked.empty()) {
            string t;
            static const std::set<string> drop = {"ابحثي", "ابحثيلي", "دوريلي", "دوري", "على", "علي", "عن", "ابعتيلي", "ابعتي", "شاركيني", "لي", "الي", "بالله", "ممكن", "اغنيه", "صوره", "صور", "شو", "النت", "الانترنت", "من", "حبيبتي"};
            for (auto & w : words(asked)) if (!drop.count(w) && w != plain(her_name)) t += (t.empty() ? "" : " ") + w;
            const string kind = says(asked, {"اغنيه", "اغاني", "موسيقي"}) ? "song" : says(asked, {"صوره", "صور"}) ? "picture" : "fact";
            if (forbidden(t)) return {{"none", true}};
            if (!t.empty()) return {{"none", false}, {"kind", kind}, {"query", cut(t, 60)}, {"interest", ""}, {"seed", 0}};
            for (auto & i : all) if (kind == i.kind && !pick) pick = &i;
        }
        if (!pick) {
            double best = 0; // what he liked before comes first, and nothing twice within two days
            for (auto & i : all) {
                auto x = run("SELECT score, used FROM taste WHERE name=?", {i.name});
                const double days = x.empty() ? 99 : (double) (now - x[0]["used"].get<long long>()) / 86400.0;
                const double v = days < 2 ? 0 : (x.empty() ? 1 : x[0]["score"].get<double>()) + std::min(days, 30.0) / 30;
                if (v > best) { best = v; pick = &i; }
            }
            if (!pick) return {{"none", true}};
        }
        run("UPDATE taste SET used=? WHERE name=?", {now, pick->name});
        return {{"none", false}, {"kind", pick->kind}, {"query", pick->search}, {"interest", pick->name}, {"seed", in_turn(12, "seed")}};
    }
    json shared_task(const json & found, const string & interest, bool asked) {
        const string title = found.value("title", ""), more = found.value("more", ""), kind = found.value("kind", "");
        string what = kind == "song" ? "أغنية: " : kind == "picture" ? "صورة: " : "معلومة: ";
        return {{"system", system_prompt("")}, {"prompt", string(asked ? "هو طلب منك تدوري، ولقيتيله " : "لقيتي على الإنترنت إشي حبيتيه وبدك تشاركيه إياه، ") + what + title + (more.empty() ? "" : ". " + cut(more, 300)) +
            "\nاكتبيله رسالة وحدة قصيرة بالفلسطيني مع الرابط، إنك حبيتيه وليش. لا تكتبي الرابط، ولا تخترعي معلومات مش مكتوبة هون.\nأمثلة على الأسلوب (لا تنسخيها):\n- اسمع هاي، ماسكة معي من الصبح\n- شفت هالصورة وتخيلتنا هناك\n\nالرسالة:"},
            {"interest", interest}};
    }

    // Something he spoke of that she knows nothing about: she reads about it by herself, and it comes up later. Only that word leaves the phone.
    json curious() {
        if (setting("internet", "on") != "on" || guard() > 0 || setting("initiative", "some") == "off" || now - setting("curious", 0).get<long long>() < 40 * 3600 || !light()) return {{"none", true}};
        static const std::set<string> common = [] { std::set<string> o; for (auto & x : everyday_words) for (auto & w : words(x[0])) { o.insert(w); o.insert(stem(w)); } return o; }();
        std::map<string, int> n; vector<string> order; const json known = setting("read_about", json::array());
        for (auto & r : run("SELECT text FROM message WHERE mine=1 AND at>? AND at<=? AND media IS NULL ORDER BY id DESC LIMIT 60", {now - 30 * 3600, now})) { const string t = r["text"]; if (forbidden(t) || sensitive(t) || hurting(t) || rude(t) || explicit_words(t)) continue; const string w_ = world_question(t); for (auto & w : words(w_)) if (decode(w).size() >= 4 && !common.count(w) && !common.count(stem(w)) && !her_verb(w)) { if (!n[w]++) order.push_back(w); } }
        for (auto & w : order) { bool was = false; for (auto & k : known) was |= k == w; if (!was) return {{"none", false}, {"query", w}}; }
        return {{"none", true}};
    }
    json curious_done(const string & query, const json & found) {
        json known = setting("read_about", json::array()); known.push_back(query); if (known.size() > 80) known.erase(known.begin()); set("read_about", known); set("curious", now);
        const string title = found.value("title", ""), more = found.value("more", ""); if (more.empty() || overlap(stems(query), stems(title)) < 0.5) return {{"id", nullptr}};
        const long long at = now + (long long) vary(5400, 3 * 3600.0, 31); if (he_sleeps(at) || she_sleeps(at) || at_work(at)) return {{"id", nullptr}};
        return {{"id", say_later(at, "هو سألك عن «" + query + "»، وضل ببالك ورحتي قريتي عنه: «" + cut(more, 300) + "». احكيله إشي واحد فاجأك منه.")}};
    }

    // ---------- writing first ----------
    // At most one message later today, one tomorrow morning and one tomorrow evening, then silence until he answers.
    string last_one() { auto x = run("SELECT text FROM message WHERE mine=1 AND at<=? ORDER BY id DESC LIMIT 1", {now}); return x.empty() ? "" : x[0]["text"].get<string>(); }
    string last_words() {
        string o;
        for (auto & r : run("SELECT text FROM (SELECT id, text FROM message WHERE mine=1 AND at<=? ORDER BY id DESC LIMIT 4) ORDER BY id", {now})) if (!forbidden(r["text"])) o += (o.empty() ? "" : "، ") + r["text"].get<string>();
        return o;
    }
    json reach_out_tasks() {
        json out = json::array(); if (guard() > 0) return out;
        const string level = setting("initiative", "some");
        if (level == "off" || last_from(true) == 0 || mood()["name"] == "خطر") return out;
        json topic = nullptr;
        bool planned_ = false;
        for (auto & r : run("SELECT * FROM memory WHERE status='kept' AND kind IN('موضوع','حدث') AND asked=0 AND created>? ORDER BY kind='موضوع' DESC, id DESC LIMIT 1", {now - 5 * 86400})) {
            topic = r; for (auto & p : run("SELECT what FROM plan WHERE state='open' AND hers=0")) planned_ |= overlap(stems(p["what"]), stems(r["text"])) >= 0.99; // her reminder and her "how was it" are already on their way
        }
        string avoid;
        for (auto & r : run("SELECT text FROM message WHERE mine=0 ORDER BY id DESC LIMIT 5")) avoid += "- " + r["text"].get<string>() + "\n";
        auto add = [&](const char * kind, long long at, const string & what, const char * examples, const char * list = nullptr) {
            out.push_back({{"kind", kind}, {"list", list ? list : kind}, {"at", at}, {"system", system_prompt("", at)},
                           {"prompt", what + " رسالة وحدة قصيرة بالفلسطيني، بدون شرح.\nأمثلة على الأسلوب (لا تنسخيها):\n" + examples + "لا تعيدي من رسائلك الأخيرة:\n" + avoid + "\nالرسالة:"}});
        };
        // What moves her is the talk itself. The clock only tells her what time it is; she does not wake him.
        const string his = last_words(), feeling = mood()["name"];
        const bool quiet = setting("quiet", 0).get<long long>() > now, bye = !his.empty() && leaving_now(last_one());
        const string style = "- تذكرت شو حكيت قبل شوي وضحكت لحالي\n- وين رحت؟ كنت بدي أحكيلك إشي\n- ها، كيف صار معك؟\n";
        const string peace = "- فكرت بكلامك، ومعك حق\n- بلاش نضل هيك، اشتقتلك\n";
        auto awake = [&](long long at) { return !he_sleeps(at) && !she_sleeps(at) && !at_work(at); }; // she knows his hours by now
        const string about_him = his.empty() ? "" : " آخر كلامه: «" + cut(his, 200) + "».";
        const long long next = next_waking();
        if (quiet || feeling == "بتراضيه" || feeling == "زعلانة") {
            static const char * he_is[] = {"هو زعلان منك وسكت. ابعتيله إنك فهمتي شو ضايقه، وسمّيه من كلامه، وقولي إنه معه حق فيه.", "هو لسا زعلان منك وما رد. خففي الجو بكلمة حنونة أو ذكرى حلوة بينكم.",
                "هو لسا ساكت. احكيله شو بتحبي فيه وإنك بدك تسمعيه لما يكون جاهز.", "هو لسا زعلان من مبارح. افتحيله باب بخفة، بدون ضغط.", "هو لسا ما رد. احكيله بهدوء إنك رح تتركيه على راحته وإنك موجودة."};
            static const char * she_is[] = {"زعلتي من كلامه قبل شوي وسكتوا الاثنين. لسا زعلانة شوي بس ما بتحبي تضلوا هيك. افتحي الحكي إنتِ.", "من مبارح وإنتو مش على بعض. اكتبيله إن الموضوع ضايقك، وإنك بدك تحكوا."};
            const bool he = feeling != "زعلانة";
            const long long gaps[] = {(long long) vary(600, 1200, 11), (long long) vary(4200, 7200, 12), (long long) vary(12000, 18000, 13)};
            long long at = now; int k = 0;
            if (!quiet) for (int i = 0; i < (he ? 3 : 1); ++i) { at += gaps[he ? i : 1]; if (awake(at)) add("peace", at, (he ? he_is[k] : she_is[0]) + about_him, peace.c_str()), ++k; }
            const long long day = std::max(next + 5400, at + 3600);
            add("peace", day, (he ? he_is[3] : she_is[1]) + about_him, peace.c_str());
            if (he && !quiet) add("peace", day + (long long) vary(8 * 3600.0, 10 * 3600.0, 14), string(he_is[4]), "- أنا هون لما بدك تحكي\n");
        } else {
            // Reasons, in the order a girl would feel them. No reason means no message, and three unanswered are enough.
            const json h = heart(); const string mind = now - h.value("mind_at", 0LL) < 60 * 3600 ? from_dates(h["mind"], local(now, off).daynum) : "";
            const bool open = run("SELECT count(*) n FROM message WHERE mine=0 AND kind='nudge' AND at>=?", {last_from(true)})[0]["n"] == 0 && now - last_from(true) < 1800 && !bye && words(his).size() >= 2;
            long long at = now;
            if (open) { at = now + (long long) vary(240, 540, 15); if (awake(at)) add("today", at, "انقطع الحكي بالنص وهو سكت. كمّلي من وين وقفتوا، أو اسأليه وين راح." + about_him, style.c_str(), "soon"); }
            const bool worried = feeling == "قلقانة";
            if (worried || !mind.empty()) {
                at += (long long) (worried ? vary(2700, 4500, 16) : vary(6000, 9600, 17));
                if (awake(at)) add("today", at, (worried ? string("كان متضايق وإنتِ لسا بالك عنده. طمني عليه.") : "لسا ببالك اللي حكالك إياه: «" + mind + "». اسأليه شو صار فيه.") + about_him, style.c_str(), worried ? "worry" : "mind"), out.back()["hint"] = worried || mind.empty() ? string() : "ببالها اللي حكالها إياه: " + mind, out.back()["note"] = "mind";
            }
            at = std::max(at + 2 * 3600, now + (long long) vary(4.2 * 3600, 6 * 3600.0, 18));
            if (awake(at) && !(bye && says(last_one(), {"انام"}))) { // she misses him: a call if they do call each other, a picture, something he liked, or simply the words
                const bool rang = now - setting("called", 0).get<long long>() < 20 * 3600;
                const bool pictures = setting("photos", "on") == "on" && run("SELECT count(*) n FROM album WHERE used=0")[0]["n"] > 0 && run("SELECT count(*) n FROM message WHERE mine=0 AND media='photo' AND at>?", {now - 20 * 3600})[0]["n"] == 0;
                const bool found = setting("internet", "on") == "on" && !interests().empty() && run("SELECT count(*) n FROM message WHERE mine=0 AND media='link' AND at>?", {now - 2 * 86400})[0]["n"] == 0;
                if (setting("calls", "on") == "on" && wants_calls() && !rang) out.push_back({{"kind", "call"}, {"at", at}});
                else if (pictures) out.push_back({{"kind", "photo"}, {"at", at}});
                else if (found && closeness() > 1) out.push_back({{"kind", "share"}, {"at", at}});
                else add("today", at, "اشتقتيله. احكيها بطريقتك وبإشي من حكيكم." + about_him, style.c_str(), "miss");
            }
            const string stored = topic.is_null() ? "" : topic["text"].get<string>();
            const string about = from_dates(stored, local(next, off).daynum);
            const long long talked = run("SELECT count(*) n FROM message WHERE mine=1 AND at>?", {now - 30 * 3600})[0]["n"].get<long long>();
            if (!about.empty() || talked >= 3) add("morning", next,
                about.empty() ? "هو لسا صاحي وإنتِ أول إشي خطر ببالك هو. صبّحي عليه بإشي خاص فيه أو بحكيكم مبارح." : "هو لسا صاحي. صبّحي عليه وذكّريه بهالإشي: " + about + ".",
                "- صباحو يا كسلان، صحيت ولا لسا؟\n- صباح الخير، لا تطلع بدون ما تفطر\n");
            const bool still_ahead = says(about, {"بكرا"}) || (about == stored && stored.find("يوم ") != string::npos && stored.find('/') != string::npos);
            if (!about.empty() && !still_ahead && !planned_) {
                add("evening", next + (long long) vary(10 * 3600.0, 12 * 3600.0, 19), "هالإشي صار وخلص اليوم: " + about + ". اسأليه كيف كان، واذكريه باسمه.", "- طمني، كيف مشي الحال؟\n- ها، خلصت من هالموضوع؟\n", "mind");
                out.back()["memory"] = topic["id"]; out.back()["note"] = "ask:" + topic["id"].dump();
            }
        }
        return out;
    }

    // ---------- statuses ----------
    // What a girl puts up for a day. Not every day, and always out of something: the hour, her mood, her news, or him.
    // They are written for the hours that have passed since he was last here, so nothing has to run while the app is closed.
    json status_tick() {
        json need = json::array(), files = json::array(); if (setting("statuses", "on") != "on" || last_from(true) == 0) return {{"need", need}, {"files", files}};
        for (auto & r : run("SELECT id, file, kind, mine FROM status WHERE gone<?", {now - 86400})) { if (!r["file"].is_null() && r["mine"] == 1) files.push_back(r["file"]); run("DELETE FROM status WHERE id=?", {r["id"]}); }
        const long long since = std::max(setting("status_at", 0).get<long long>(), now - 86400); set("status_at", now);
        static const int hours[] = {8 * 60 + 40, 13 * 60 + 15, 19 * 60 + 20, 22 * 60 + 25}; static const char * part[] = {"status_morning", "status_noon", "status_evening", "status_night"}; (void) part;
        static const int many[] = {1, 2, 0, 1, 2, 1, 0}; // so many on a day; the week does not repeat with the calendar's
        const long long today = local(now, off).daynum;
        auto up = [&](long long at, const char * kind, const string & text, const json & file, const json & extra, const string & why, long long lasts = 86400) {
            run("INSERT INTO status(mine,kind,text,file,extra,why,at,gone) VALUES(0,?,?,?,?,?,?,?)", {kind, text, file, extra.is_null() ? json(nullptr) : json(extra.dump()), why, at, at + lasts}); return last_id(); };
                const json m = mood(); const string feeling = m["name"]; const long long felt = m["at"];
        // A reason of the moment comes before the hour of the day.
        const long long mine_ = last_from(true); const char * why = nullptr; long long when = 0;
        if (feeling == "زعلانة") { why = "status_sulk"; when = felt + 2400; }
        else if ((feeling == "مدلّلة" || feeling == "تصالحوا") && closeness() >= 1) { why = "status_glad"; when = felt + 3000; }
        else if (feeling != "خطر" && feeling != "قلقانة" && feeling != "بتراضيه" && now - mine_ > 11 * 3600) { why = "status_him"; when = mine_ + 10 * 3600; }
        if (why && when <= now && when > since && !she_sleeps(when) && local(when, off).hour >= 8 && setting("status_why", 0).get<long long>() < now - 2 * 86400) {
            const string s_ = string(why) == "status_sulk" ? "زعلانة من حبيبك وما بدك تحكي مين زعّلك." : string(why) == "status_glad" ? "مبسوطة كثير اليوم بسبب حبيبك، بس ما بدك تحكي ليش." : "حبيبك غايب من ساعات ومشتاقتله، وبدك تلمّحي بدون ما تسمّيه."; up(when, "text", "", nullptr, {{"say", s_}}, "him"); set("status_why", now);
        }
        if (feeling != "خطر" && feeling != "بتراضيه" && feeling != "قلقانة") for (long long d = today - 1; d <= today; ++d) for (int k = 0; k < many[(d * 5) % 7]; ++k) {
            const int slot = (int) ((d * 3 + k * 2) % 4); const long long at = d * 86400 - off + hours[slot] * 60LL + (d * 37 + k * 11) % 40 * 60; if (at <= since || at > now) continue;
            const int what = (int) ((d + k) % 4); // a picture of hers, words, a song, her news
            if (what == 0 && setting("photos", "on") == "on") {
                json pick = nullptr; for (auto & r : run("SELECT * FROM album WHERE used=0 ORDER BY id")) { bool night = false; for (auto & x : shots()) if (r["tag"] == x.tag) night = x.night; if (r["tag"] != "rain" && r["tag"] != "sea" && night == (slot == 3)) { pick = r; break; } }
                if (pick.is_object() && run("SELECT count(*) n FROM album WHERE used=0")[0]["n"] >= 3) { run("UPDATE album SET used=? WHERE id=?", {now, pick["id"]}); up(at, "photo", "", pick["file"], {{"about", pick["about"]}}, "self"); continue; }
            }
            if (what == 2 && setting("internet", "on") == "on") {
                vector<string> songs; for (auto & i : interests()) if (i.kind == "song") songs.push_back(i.search);
                if (!songs.empty()) { const string q = songs[in_turn(songs.size(), "status_song")]; need.push_back({{"id", up(at, "song", "", nullptr, nullptr, "song")}, {"query", q}}); continue; }
            }
            static const char * hour_[] = {"الصبح، ولسا بتصحصحي.", "نص النهار.", "المسا، والبيت رايق.", "آخر الليل ومش جاييكي نوم."};
            const string mine_day = d == today && what != 1 ? news() : ""; up(at, "text", "", nullptr, {{"say", mine_day.empty() ? string("هسا ") + hour_[slot] + " " + (slot == 1 && !ate().empty() ? ate() + "." : wears().empty() ? "" : wears() + ".") : "اليوم صار معك: " + mine_day + "."}}, "day", (d * 11 + k) % 9 == 4 ? 3 * 3600 : 86400); // now and then she takes one down again
        }
        return {{"need", need}, {"files", files}};
    }
    json statuses() {
        auto get = [&](int mine) { json o = json::array(); for (auto & r : run("SELECT id, mine, kind, text, file, extra, at, gone, seen FROM status WHERE mine=? AND at<=? AND gone>? ORDER BY at", {mine, now, now})) if ((r["kind"] != "song" || !r["extra"].is_null()) && !(r["kind"] == "text" && r["text"] == "")) o.push_back(r); return o; };
        json hers = get(0); bool fresh_ = false; for (auto & x : hers) fresh_ |= x["seen"] == 0; return {{"hers", hers}, {"his", get(1)}, {"new", fresh_}};
    }
    // He looked at it and said nothing. She mentions it once, laughing, and lets it go.
    string silent_about() {
        if (!light() || now - setting("teased", 0).get<long long>() < 3 * 86400) return "";
        auto his_since = [&](long long at) { json o = json::array(); for (auto & r : run("SELECT text, extra FROM message WHERE mine=1 AND at>? AND at<=? ORDER BY id", {at, now})) o.push_back(r); return o; };
        for (auto & r : run("SELECT id, seen, at FROM status WHERE mine=0 AND seen>0 AND said=0 AND seen<? AND at>? AND kind!='song' ORDER BY id DESC LIMIT 1", {now - 600, now - 86400})) {
            const json after = his_since(r["seen"]); if (after.empty() || after.size() > 12) return ""; for (auto & x : after) if (says(x["text"], {"الحاله", "حالتك", "ستوري", "صورتك", "الصوره"}) || (!x["extra"].is_null() && x["extra"].get<string>().find("status") != string::npos)) return "";
            run("UPDATE status SET said=1 WHERE id=?", {r["id"]}); set("teased", now); return "هو شاف حالتك وما حكى إشي. ناقريه عليها بضحكة، مرة وحدة.";
        }
        for (auto & r : run("SELECT id, at, reaction FROM message WHERE mine=0 AND media='photo' AND at>? AND at<? ORDER BY id DESC LIMIT 1", {now - 20 * 3600, now - 900})) {
            if (!r["reaction"].is_null()) return ""; const json after = his_since(r["at"]); if (after.size() < 2 || after.size() > 12) return "";
            for (auto & x : after) if (has_emoji(x["text"]) || sweet(x["text"]) || says(x["text"], {"صوره", "الصوره", "حلو*", "بتجنن*", "بتجنني", "جمال*", "شعرك", "لابس*", "عيونك", "ضحكتك", "واو", "احلي", "لايق*", "شكلك"})) return "";
            set("teased", now); return "بعتيله صورتك وما علّق عليها. بيّنيله إنك لاحظتي، بدلع وبدون زعل.";
        }
        return "";
    }
    // Two pictures, one question. What he picks she wears more often.
    json two_task() {
        const int h = local(now, off).hour; if (setting("photos", "on") != "on" || !light() || h < 16 || h >= 21 || now - setting("two_at", 0).get<long long>() < 5 * 86400 || last_from(true) < now - 3 * 3600) return {{"none", true}};
        json a = nullptr; for (auto & r : run("SELECT id, file, about, wear FROM album WHERE used=0 AND wear IS NOT NULL ORDER BY id")) { if (a.is_null()) { a = r; continue; } if (r["wear"] == a["wear"]) continue;
            run("UPDATE album SET used=? WHERE id IN(?,?)", {now, a["id"], r["id"]}); set("two_at", now); set("two", {{"a", a["wear"]}, {"b", r["wear"]}, {"at", now}}); return {{"none", false}, {"kind", "two"}, {"text", ""}, {"system", page()}, {"prompt", "محتارة شو تلبسي وبتبعتيله صورتين: «" + a["wear"].get<string>() + "» و«" + r["wear"].get<string>() + "». اسأليه أي وحدة، بجملة قصيرة بالفلسطيني.\n\nالرسالة:"}, {"files", {{{"file", a["file"]}, {"about", a["about"]}}, {{"file", r["file"]}, {"about", r["about"]}}}}}; }
        return {{"none", true}};
    }
    void he_chose(const string & text) {
        const json t = setting("two", nullptr); if (!t.is_object() || now - t["at"].get<long long>() > 6 * 3600) return;
        auto fits = [&](const string & w) { for (auto & x : words(w)) if (x != "الكنزه" && x != "البلوزه" && x != "القميص" && x != "الجاكيت" && decode(x).size() > 3) for (auto & y : words(text)) if (stem(x) == stem(y)) return true; return false; };
        const bool a = says(text, {"الاول", "الاولي", "اول وحده", "هاد", "رقم 1", "1"}) || fits(t["a"]), b = says(text, {"الثاني", "الثانيه", "التاني", "التانيه", "ثاني وحده", "رقم 2", "2"}) || fits(t["b"]); if (a == b) return;
        const string w = a ? t["a"] : t["b"]; run("DELETE FROM setting WHERE key='two'"); json liked = setting("likes_on_her", json::object()); liked[w] = liked.value(w, 0) + 1; set("likes_on_her", liked);
        set("plan_note", {{"on", 0}, {"note", "هو اختارلك «" + w + "» من الصورتين. إنتِ رح تلبسيها. ردّي بخفة. "}});
    }

    // ---------- commands ----------
    json call(const json & q) {
        now = q.value("now", (long long) time(nullptr));
        off = q.value("utc_offset", 0LL);
        hijri_month = q.value("hijri_month", hijri_month); hijri_day = q.value("hijri_day", hijri_day);
        const string cmd = q.value("do", "");
        for (auto k : {"add_memory", "edit_memory", "accept_memory", "refuse_memory", "delete_memory", "life_forget", "clear_chat", "tune_reset", "tune_back"}) if (cmd == k) new_page();
        if (cmd == "messages") {
            const long long before = q.value("before", 9000000000000000000LL);
            auto r = run("SELECT * FROM (SELECT id, mine, text, at, kind, note, reply_to, media, file, extra, edited, reaction, seen FROM message WHERE at<=? AND id<? ORDER BY at DESC, id DESC LIMIT ?) ORDER BY at, id", {now, before, q.value("limit", 200)});
            return {{"messages", r}};
        }
        if (cmd == "find") {
            json hits = json::array();
            const string p = plain(q.at("text"));
            if (!p.empty())
                for (auto & r : run("SELECT id, mine, text, at, kind, note, reply_to, media, file, extra, edited, reaction, seen FROM message WHERE at<=? ORDER BY at DESC, id DESC", {now})) {
                    if (plain(r["text"]).find(p) != string::npos) hits.push_back(r);
                    if (hits.size() >= 100) break;
                }
            return {{"messages", hits}};
        }
        if (cmd == "heard") { // he sent a message
            const string text = trim(q.at("text")), sent = q.value("media", "");
            if (text.empty() && sent != "photo") throw bad("empty");
            const long long gap = now - std::max(last_from(true), last_from(false));
            const long long last_mine = last_from(true);
            const string m = last_mine == 0 && !hurting(text) && !rude(text) ? "عادي" : mood_after(text, now - last_mine);
            if (m != mood()["name"]) feel(m);
            // What she had planned to say on her own no longer fits.
            auto dropped = run("SELECT id FROM message WHERE (at>? OR kind='later') AND coalesce(note,'') NOT LIKE 'plan:%'", {now});
            run("DELETE FROM message WHERE (at>? OR kind='later') AND coalesce(note,'') NOT LIKE 'plan:%'", {now});
            const bool other = watch(text);
            if (!other) react(text);
            if (wants_quiet(text)) set("quiet", now + 20 * 3600); else if (made_up(text) || sweet(text)) set("quiet", 0);
            run("INSERT INTO message(mine,text,at,reply_to,media) VALUES(1,?,?,?,?)", {text, now, q.contains("reply_to") ? q["reply_to"] : json(nullptr), q.value("call", false) ? json("callsaid") : sent.empty() ? json(nullptr) : json(sent)});
            const long long id = last_id();
            if (q.contains("file")) run("UPDATE message SET file=?, extra=? WHERE id=?", {q["file"], q.contains("extra") ? json(q["extra"].dump()) : json(nullptr), id});
            if (other) run("UPDATE message SET note='other', learned=1 WHERE id=?", {id}); else { learn_words(text, id); take_to_heart(text, m); }
            if (q.contains("status")) run("UPDATE message SET extra=? WHERE id=?", {json{{"status", q["status"]}}.dump(), id}); // he answers one of her statuses
            he_chose(text); if (!other && (sent.empty() || sent == "photo") && !q.value("call", false)) { if (sent.empty()) correct_picture(id, text); name_picture(id, text, sent == "photo"); }
            if (const long long a = setting("asked_name", 0); a) { // "سامي", or "اسمي سامي": what she asked first
                run("DELETE FROM setting WHERE key='asked_name'"); vector<string> w; for (auto & x : pieces(text)) if (x.p != "انا" && x.p != "اسمي" && x.p != "ناديني" && x.p != "نادي" && x.p != "معك" && x.p != "هلا" && x.p != "اهلين" && x.p != "مرحبا" && x.p != "هاي") w.push_back(x.raw);
                if (w.size() == 1 && !greeting(w[0]) && !asking(text) && !hurting(text) && !rude(text) && !forbidden(text) && decode(w[0]).size() >= 2 && decode(w[0]).size() <= 14 && !says(w[0], {"اه", "لا", "طيب", "تمام", "منيح", "بحبك", "حبيبك", "حبيبتي", "شو", "مين"})) remember("شخصي", "الاسم", "اسمه " + w[0], false);
            }
            const json coming = other ? json{{"planned", json::array()}, {"dropped", json::array()}, {"note", nullptr}} : catch_plans(text, id); for (auto & x : coming["dropped"]) dropped.push_back(x);
            if (coming.contains("note") && coming["note"].is_string()) set("plan_note", {{"on", id}, {"note", coming["note"]}});
            json p = plan(text, last_mine == 0 ? 0 : gap);
            if (!wants(text).empty() && p["wait"].get<double>() > 3) p = {{"wait", 1}, {"why", "now"}}; // a wish is answered now, or its picture would arrive before her words
            return {{"id", id}, {"plan", p}, {"mood", m}, {"danger", danger(text)}, {"dropped", dropped}, {"planned", coming["planned"]}, {"wants", wish(text)}};
        }
        if (cmd == "prepare") { // everything the engine needs to answer
            const bool on_phone = q.value("call", false);
            json t = turns(on_phone ? 10 : 40, true, on_phone);
            if (t.empty() || t.back()["reply"] != "") return {{"waiting", false}, {"system", page()}, {"turns", t}, {"samples", tune().value("samples", json::array())}};
            const string text = unanswered(), shown_ = t.back()["user"]; // the rules look at his own words, the brain also at what surrounds them
            t.erase(t.end() - 1);
            const long long since = gap_before_last();
            return {{"waiting", true}, {"text", shown_ + turn_text(text, since).substr(text.size())}, {"plain", text}, {"wants", wish(text)}, {"instant", false}, {"world", wish(text).empty() && guard() == 0 && !world_question(text).empty()}, {"several", danger(text) || out_of_role(text) || wish(text) == "time" || wish(text) == "photo" || wish(text) == "call" || everyday(text) || guard() > 0 ? 1 : words(text).size() <= 2 ? 2 : 3}, {"system", page()}, {"turns", t}, {"samples", tune().value("samples", json::array())}};
        }
        if (cmd == "intent") { auto t = run("SELECT group_concat(text, char(10)) t FROM (SELECT text FROM message WHERE mine=1 AND id>coalesce((SELECT max(id) FROM message WHERE mine=0 AND kind!='later' AND coalesce(note,'')!='wrote' AND at<=?),0) ORDER BY id)", {now}); return t[0]["t"].is_null() ? json{{"none", true}} : intent_task(t[0]["t"]); }
        if (cmd == "intent_done") return intent_done(q.at("text"), q.at("output"));
        if (cmd == "story") return story_task(q.at("text"));
        if (cmd == "story_part") return story_part(q.at("plan"), q.at("i"), q.value("told", ""));
        if (cmd == "self") return self_task();
        if (cmd == "self_done") return self_done(q.at("upto"), q.at("output"), q.at("said"));
        if (cmd == "life") return {{"life", run("SELECT id, subject, text FROM life ORDER BY id DESC")}, {"seed", tune().value("life", json::array())}};
        if (cmd == "life_forget") { run("DELETE FROM life WHERE id=?", {q.at("id")}); return json::object(); }
        if (cmd == "shape") return shape(q.at("text"), q.value("last", false));
        if (cmd == "first") return first_words(q.at("texts"), q.value("kind", "soon"));
        if (cmd == "choose") return choose(q.at("texts"), q.value("last", false));
        if (cmd == "think") return think_task(q.value("call", false), q.value("again", false), q.value("sample", ""));
        if (cmd == "quick") { // on the phone a situation she knows is answered at once
            return {{"text", ""}};
        }
        if (cmd == "think_done") return think_done(q.at("text"), q.at("output"));
        if (cmd == "search") return search_task(q.value("text", ""));
        if (cmd == "search_done") return search_done(q.value("text", ""), q.at("output"));
        if (cmd == "react") { // ❤️ or 👎 on a message; an empty value takes it back
            const string v = q.value("value", "");
            auto rows = run("SELECT mine, text FROM message WHERE id=?", {q.at("id")});
            if (rows.empty()) throw bad("no such message");
            run("UPDATE message SET reaction=? WHERE id=?", {v.empty() ? json(nullptr) : json(v), q["id"]});
            if (rows[0]["mine"] == 0) { if (v.empty()) run("DELETE FROM setting WHERE key='react_note'"); else set("react_note", {{"good", v != "👎"}, {"on", rows[0]["text"]}}); }
            return json::object();
        }
        if (cmd == "delete_message") {
            auto rows = run("SELECT file FROM message WHERE id=?", {q.at("id")}); json gone = json::array();
            for (auto & p : run("SELECT id FROM plan WHERE src=? AND state='open'", {q["id"]})) { for (auto & x : unplan(p["id"])) gone.push_back(x); run("DELETE FROM plan WHERE id=?", {p["id"]}); }
            run("DELETE FROM message WHERE id=?", {q["id"]});
            return {{"dropped", gone}, {"file", rows.empty() ? json(nullptr) : rows[0]["file"]}};
        }
        if (cmd == "seen") { run("UPDATE message SET seen=1 WHERE mine=1 AND seen=0 AND at<=?", {now}); return json::object(); }
        if (cmd == "look") return look_page(q.value("turn", 0));
        if (cmd == "look_done") { // turn: which examples she was shown. again: she only repeated one of them.
            const string about = looked(q.at("output"), q.value("turn", 0)); if (about.empty()) return {{"again", q.value("turn", 0) == 0}, {"about", ""}};
            string whole = dressed(about, q); if (q.contains("id")) { auto r = run("SELECT text, extra FROM message WHERE id=?", {q["id"]}); if (!r.empty()) { const json x = r[0]["extra"].is_null() ? json::object() : json::parse(r[0]["extra"].get<string>()); if (!first_colour(r[0]["text"].get<string>() + " " + x.value("name", "")).empty()) whole = no_colours(whole); } } if (q.contains("id")) tell_about(q["id"], [&](json & x) { x["about"] = whole; });
            return {{"again", false}, {"about", whole}};
        }
        if (cmd == "named") { json o = json::array(); for (auto & r : run("SELECT id, file, extra FROM message WHERE mine=1 AND media='photo' AND file IS NOT NULL AND extra LIKE '%\"name\"%' ORDER BY id DESC LIMIT 300")) { const json x = json::parse(r["extra"].get<string>()); o.push_back({{"file", r["file"]}, {"name", x.value("name", "")}}); } for (auto & x : setting("his_pics", json::array())) if (!x.value("about", "").empty()) o.push_back({{"file", x["file"]}, {"name", cut(x["about"], 40)}}); return {{"named", o}}; }
        if (cmd == "touch") { auto l = run("SELECT id FROM message WHERE mine=1 AND at<=? AND kind!='later' ORDER BY id DESC LIMIT 1", {now}); if (l.empty()) return {{"id", 0}}; run("UPDATE message SET reaction=? WHERE id=?", {q.at("emoji"), l[0]["id"]}); set("touched", l[0]["id"]); return {{"id", l[0]["id"]}}; } // the sign she put on his last words
        if (cmd == "his_list") return {{"list", setting("his_pics", json::array())}};
        if (cmd == "his_pics") { set("his_pics", q.at("list")); return json::object(); }
        if (cmd == "album_abouts") { json his = setting("his_pics", json::array()); for (auto & h : his) for (auto & x : q.at("list")) if (h["file"] == x.at("file") && !x.value("about", "").empty()) h["about"] = x["about"]; if (!his.empty()) set("his_pics", his); for (auto & x : q.at("list")) { const string a = x.value("about", ""); if (a.empty()) continue; run("UPDATE album SET about=? WHERE file=?", {a, x.at("file")}); for (auto & r : run("SELECT id FROM message WHERE file=?", {x["file"]})) tell_about(r["id"], [&](json & y) { y["about"] = a; }); } return json::object(); }
        if (cmd == "album_blank") { json o = run("SELECT file FROM album WHERE coalesce(about,'')='' ORDER BY id LIMIT 40"); for (auto & x : setting("his_pics", json::array())) if (x.value("about", "").empty()) o.push_back({{"file", x["file"]}}); return {{"files", o}}; }
        if (cmd == "moments") {
            auto first = run("SELECT min(at) a, count(*) n FROM message WHERE at<=?", {now}); { const json g = setting("gone", json::object()); if (g.contains("since") && (first[0]["a"].is_null() || g["since"] < first[0]["a"])) first[0]["a"] = g["since"]; }
            return {{"moments", run("SELECT id, text, created FROM memory WHERE kind='لحظة' AND status='kept' ORDER BY id DESC")}, {"since", first[0]["a"]}, {"days", days_together()}, {"messages", first[0]["n"]},
                    {"loved", run("SELECT id, mine, text, at FROM message WHERE reaction IN('❤️','❤','😍','🥰','😘','💕','💖','💗','💋') AND text!='' ORDER BY id DESC LIMIT 60")}, {"feels", heart()["feels"]}};
        }
        if (cmd == "presence") return presence();
        if (cmd == "draft") { if (q.contains("text")) set("draft", q["text"]); return {{"text", setting("draft", "")}}; } // what he has not sent yet stays in her locked folder
        if (cmd == "hello") { // the very first words are hers
            if (run("SELECT count(*) n FROM message")[0]["n"] > 0) return {{"none", true}};
            if (q.contains("texts")) { for (auto & x : q["texts"]) { json o = shape(x, true); if (!o["parts"].empty() && words(x).size() >= 4 && words(x).size() <= 30 && !copied(x)) { set("asked_name", now); return o; } } return {{"parts", json::array()}}; }
            return {{"none", false}, {"system", page()}, {"prompt", "هاي أول مرة بتحكي معه، ولسا ما بتعرفي اسمه. سلّمي عليه، عرّفيه إنك " + her_name + "، واسأليه شو اسمه. سطرين قصار، بخجل وخفة.\n\nالرسالة:"}};
        }
        if (cmd == "deep") return {{"deep", deserves_thought(q.at("text"))}};
        if (cmd == "asleep") return {{"she", she_sleeps(now)}, {"he", he_sleeps(now)}};
        if (cmd == "said") { // her messages, each with its own time, possibly in the future
            json ids = json::array();
            if (q.value("kind", "chat") == "chat") run("DELETE FROM setting WHERE key IN('edit_note','react_note','situation','plan_note')");
            for (auto & p : q.at("parts")) {
                auto opt = [&](const char * k) { return p.contains(k) ? p[k] : json(nullptr); };
                run("INSERT INTO message(mine,text,at,kind,note,reply_to,media,file,extra) VALUES(?,?,?,?,?,?,?,?,?)",
                    {p.value("mine", false), p.at("text"), p.at("at"), q.value("kind", "chat"), opt("note"), opt("reply_to"), opt("media"), opt("file"), p.contains("extra") ? json(p["extra"].dump()) : json(nullptr)});
                ids.push_back(last_id());
                if (opt("note") == "mind" && q.value("kind", "chat") != "later") asked_about_it();
            }
            json planned = json::array();
            if (q.value("kind", "chat") == "chat") for (auto & p : q.at("parts")) if (!p.value("mine", false)) {
                for (auto & x : catch_promise(p.at("text"))) planned.push_back(x);
                if (says(p.at("text"), {"اي ساعه", "ايمتي", "امتي", "علي اي ساعه", "الساعه كم", "شو الوقت"})) if (const json a = setting("ask_hour", nullptr); a.is_object()) { run("UPDATE plan SET asked_hour=? WHERE id=?", {now, a["plan"]}); run("DELETE FROM setting WHERE key='ask_hour'"); }
            }
            return {{"ids", ids}, {"planned", planned}};
        }
        if (cmd == "due") { // planned messages whose time has come become part of the chat
            run("DELETE FROM message WHERE kind='later' AND at<=? AND text='' AND media IS NULL", {now}); run("UPDATE message SET extra=NULL WHERE kind='later' AND at<=? AND extra LIKE '%\"say\"%'", {now});
            auto r = run("SELECT id, mine, text, at, kind, note, reply_to, media, file, extra, edited, reaction, seen FROM message WHERE kind='later' AND at<=? ORDER BY at, id", {now});
            for (auto & m : r) { // a question about something he told her is asked once
                const string n = m["note"].is_null() ? "" : m["note"].get<string>();
                if (n == "mind") asked_about_it();
                if (n.rfind("ask:", 0) == 0) run("UPDATE memory SET asked=1 WHERE id=?", {atoll(n.c_str() + 4)});
                if (n.rfind("plan:", 0) == 0) { // it was written long ago but is said now, so it takes its place at the end of the talk
                    const long long plan = atoll(n.c_str() + 5); const bool before = n.back() == 'b'; const json p = plan_row(plan);
                    run("DELETE FROM message WHERE id=?", {m["id"]}); run("INSERT INTO message(mine,text,at,kind) VALUES(0,?,?,'first')", {m["text"], m["at"]}); m["was"] = m["id"]; m["id"] = last_id();
                    if (before) run("UPDATE plan SET told=? , asked_hour=CASE WHEN timed=0 AND doing=0 AND at IS NOT NULL THEN ? ELSE asked_hour END WHERE id=?", {m["at"], m["at"], plan});
                    if (!before || (!p.is_null() && (p["wake"] == 1 || p["hers"] == 1))) run("UPDATE plan SET state='done' WHERE id=?", {plan});
                    if (!p.is_null()) run("UPDATE memory SET asked=1 WHERE kind='موضوع' AND created>=? AND created<=?", {p["made"].get<long long>() - 5, p["made"].get<long long>() + 900});
                }
                m["note"] = nullptr;
            }
            run("UPDATE message SET kind='first', note=CASE WHEN note='wrote' THEN note ELSE NULL END WHERE kind='later' AND at<=?", {now});
            return {{"arrived", r}};
        }
        if (cmd == "upcoming") return {{"messages", run("SELECT id, mine, text, at, kind, note, reply_to, media, file, extra, edited, reaction, seen FROM message WHERE at>? ORDER BY at", {now})}};
        if (cmd == "reach_out") {
            auto old = run("SELECT id FROM message WHERE kind='later' AND coalesce(note,'') NOT LIKE 'plan:%'");
            run("DELETE FROM message WHERE kind='later' AND coalesce(note,'') NOT LIKE 'plan:%'");
            return {{"tasks", reach_out_tasks()}, {"dropped", old}};
        }
        // He corrects something he wrote. The first version stays readable.
        if (cmd == "edit_message") {
            const string t = trim(q.at("text"));
            if (t.empty()) throw bad("empty");
            auto rows = run("SELECT * FROM message WHERE id=? AND mine=1", {q.at("id")});
            if (rows.empty()) throw bad("no such message");
            if (rows[0]["text"] == t) return {{"answer", false}, {"danger", false}};
            json x = rows[0]["extra"].is_null() ? json::object() : json::parse(rows[0]["extra"].get<string>());
            if (!x.contains("before")) x["before"] = rows[0]["text"];
            run("UPDATE message SET text=?, edited=1, learned=0, extra=? WHERE id=?", {t, x.dump(), q["id"]});
            auto later = run("SELECT count(*) n FROM message WHERE mine=0 AND kind!='later' AND id>?", {q["id"]});
            // She only knows the old words if she had read them, and a corrected letter is not worth a comment.
            if (later[0]["n"] > 0 && overlap(stems(rows[0]["text"]), stems(t)) < 0.75) set("edit_note", {{"before", rows[0]["text"]}, {"after", t}});
            json gone = json::array(); for (auto & p : run("SELECT id FROM plan WHERE src=? AND state='open'", {q["id"]})) { for (auto & x : unplan(p["id"])) gone.push_back(x); run("DELETE FROM plan WHERE id=?", {p["id"]}); }
            const json coming = catch_plans(t, q["id"]);
            return {{"answer", later[0]["n"] == 0}, {"danger", danger(t)}, {"dropped", gone}, {"planned", coming["planned"]}};
        }
        if (cmd == "attach") { // a recording or picture that was finished after its message
            run("UPDATE message SET media=?, file=?, extra=coalesce(?,extra) WHERE id=?", {q.at("media"), q.at("file"), q.contains("extra") ? json(q["extra"].dump()) : json(nullptr), q.at("id")});
            return json::object();
        }
        if (cmd == "gallery") return {{"messages", run("SELECT * FROM message WHERE at<=? AND media IN('voice','photo') AND file IS NOT NULL ORDER BY at DESC, id DESC", {now})}};
        if (cmd == "files") return {{"files", run("SELECT file FROM message WHERE file IS NOT NULL UNION SELECT file FROM status WHERE file IS NOT NULL UNION SELECT json_extract(extra,'$.preview') FROM status WHERE json_extract(extra,'$.preview') IS NOT NULL UNION SELECT file FROM album UNION SELECT file FROM bin WHERE file IS NOT NULL UNION SELECT json_extract(j.value,'$.file') FROM setting, json_each(setting.value) j WHERE setting.key='his_pics' UNION SELECT json_extract(extra,'$.preview') FROM message WHERE media='link' AND json_extract(extra,'$.preview') IS NOT NULL UNION SELECT j.value FROM message m, json_each(m.extra, '$.more') j WHERE m.media='link' AND m.extra LIKE '%\"more\"%'")}};
        if (cmd == "base") { set_base(q); return json::object(); }
        if (cmd == "tune") return set_tune(q.at("update"));
        if (cmd == "tune_info") return tune_info();
        if (cmd == "tune_reset") { run("DELETE FROM setting WHERE key IN('tune','trial')"); merged_ok = false; return tune_info(); }
        if (cmd == "tune_back") return tune_back();
        if (cmd == "moment") { json two = two_task(); if (two["none"] == false) return two; return moment_task(); }
        if (cmd == "two") return two_task();
        if (cmd == "status_tick") return status_tick();
        if (cmd == "statuses") return statuses();
        if (cmd == "status_see") { run("UPDATE status SET seen=? WHERE id=? AND seen=0", {now, q.at("id")}); return json::object(); }
        if (cmd == "status_drop") { auto r = run("SELECT file, mine FROM status WHERE id=?", {q.at("id")}); run("DELETE FROM status WHERE id=?", {q["id"]}); return {{"file", r.empty() || r[0]["mine"] == 0 ? json(nullptr) : r[0]["file"]}}; }
        if (cmd == "status_song") { run("UPDATE status SET text=?, extra=? WHERE id=?", {q.value("text", ""), q.at("extra").dump(), q.at("id")}); return json::object(); }
        if (cmd == "status_add") { // his own, for her eyes only
            const string t = trim(q.value("text", "")); if (t.empty() && !q.contains("file")) throw bad("empty");
            run("INSERT INTO status(mine,kind,text,file,at,gone) VALUES(1,?,?,?,?,?)", {q.contains("file") ? "photo" : "text", t, q.contains("file") ? q["file"] : json(nullptr), now, now + 86400});
            const long long id = last_id(); return {{"id", id}, {"danger", danger(t)}, {"wait", danger(t) ? 1.0 : he_sleeps(now) || she_sleeps(now) ? 60.0 : 25.0 + (double) (id * 37 % 50)}};
        }
        if (cmd == "status_comment") { // what she writes when she has seen it; `about` is what her eyes saw
            auto r = run("SELECT * FROM status WHERE id=? AND mine=1", {q.at("id")}); if (r.empty() || r[0]["said"] == 1) return {{"none", true}};
            const string t = r[0]["text"], about = q.value("about", ""), look = about.empty() ? "" : "صورة فيها: " + cut(about, 240);
            if (!about.empty()) run("UPDATE status SET extra=? WHERE id=?", {json{{"about", about}}.dump(), q["id"]});
            if (r[0]["kind"] == "photo" && about.empty() && t.empty()) return {{"none", true}, {"blind", true}};
            return {{"none", false}, {"extra", {{"status", {{"text", t}, {"kind", r[0]["kind"]}, {"file", r[0]["file"]}, {"mine", true}}}}}, {"system", page()}, {"prompt", now_line() + "هو نزّل حالة قبل شوي: " + look + (look.empty() || t.empty() ? "" : "، وكاتب عليها: ") + (t.empty() ? "" : "«" + cut(t, 200) + "»") + ".\nعلّقي عليها برسالة وحدة قصيرة بالفلسطيني، زي ما بتعلّق وحدة على حالة حبيبها: امسكي إشي محدد منها.\n\nالرسالة:"}};
        }
        if (cmd == "status_said") { run("UPDATE status SET said=1, seen=? WHERE id=?", {now, q.at("id")}); return json::object(); }
        if (cmd == "clean_line") { // one sentence of a call, checked before she says it
            string t = trim(without_emoji(without_notes(own_dialect(q.at("text")))));
            auto last = run("SELECT text FROM message WHERE mine=1 ORDER BY id DESC LIMIT 1");
            const string his = last.empty() ? "" : last[0]["text"].get<string>();
            if (explicit_words(t) || (tune().value("role", false) && !out_of_role(his) && breaks_role(t)) || words(t).empty()) t = "";
            if (q.value("some", false) && (canned(t) || bookish(t) || off_subject(t))) t = "";
            return {{"text", t}};
        }
        if (cmd == "time_line") return {{"text", asks_exactly(last_words()) ? spoken_time(local(now, off)) : human_time(local(now, off))}};
        if (cmd == "call_open") return call_open(!q.value("hers", false));
        if (cmd == "album_task") return album_task();
        if (cmd == "album_add") { if (!run("SELECT id FROM album WHERE file=?", {q.at("file")}).empty()) { run("UPDATE album SET about=? WHERE file=?", {q.at("about"), q["file"]}); return json::object(); } run("INSERT INTO album(file,about,tag,made,wear) VALUES(?,?,?,?,?)", {q.at("file"), q.at("about"), q.at("tag"), now, q.contains("wear") ? q["wear"] : json(nullptr)}); return json::object(); }
        if (cmd == "album_pick") return album_pick(q.value("text", ""), q.value("near", false));
        if (cmd == "album") return {{"ready", run("SELECT count(*) n FROM album WHERE used=0")[0]["n"]}, {"files", run("SELECT id, file, about FROM album WHERE used=0 ORDER BY id DESC")}, {"given", [&] { json o = json::array(); for (auto & r : run("SELECT file FROM album WHERE used>0 AND file LIKE 'home-%' ORDER BY used DESC LIMIT 400")) o.push_back(r["file"]); return o; }()}};
        if (cmd == "album_drop") { run("DELETE FROM album WHERE file=?", {q.at("file")}); return json::object(); }
        if (cmd == "nudge") return nudge_task();
        if (cmd == "own") return own_task();
        if (cmd == "own_done") return own_done(q.value("table", "message"), q.at("id"), q.at("texts"));
        if (cmd == "found") { const string title = q.value("title", ""), more = q.value("text", ""), his = unanswered(); const auto want = stems(world_question(his)); if (!more.empty() && !want.empty() && ((overlap(stems(title), want) >= 0.99 && overlap(want, stems(title + " " + cut(more, 400))) >= 0.6) || overlap(want, stems(title + " " + cut(more, 220))) >= 0.8)) set("found", {{"for", his}, {"title", title}, {"text", more}}); else set("found", {{"for", ""}, {"title", ""}, {"text", ""}}); return json::object(); }
        if (cmd == "look_up") { // the words of his question as he wrote them, for the encyclopedia
            const string his = unanswered(), w = world_question(his); if (w.empty() || setting("internet", "on") != "on" || guard() > 0 || !wish(his).empty() || !sum_of(his).empty()) return {{"query", ""}};
            if (const json f = setting("found", nullptr); f.is_object() && f["for"] == his) return {{"query", ""}};
            const auto want = words(w); string o; for (auto & x : pieces(his)) if (std::find(want.begin(), want.end(), x.p) != want.end()) { string r = x.raw; if (r.rfind("بال", 0) == 0 && decode(r).size() > 5) r = r.substr(strlen("ب")); o += (o.empty() ? "" : " ") + r; } return {{"query", o}};
        }
        if (cmd == "curious") return curious();
        if (cmd == "curious_done") return curious_done(q.at("query"), q.value("found", json::object()));
        if (cmd == "page") return raw_page(q);
        if (cmd == "page_done") return raw_done(q);
        if (cmd == "fresh_page") { run("DELETE FROM setting WHERE key='page_from'"); return json::object(); } // her own brain does not learn its manner from the lines of the one before it; what was said is still found when it fits
        if (cmd == "pic_pick") { // the ready picture that fits the words best, else the oldest one
            const auto want = stems(q.value("text", "")); json best = nullptr; double top = -1;
            for (auto & r : run("SELECT id, file, about FROM album WHERE used=0 ORDER BY made, id")) { const double v = overlap(want, stems(r["about"].is_null() ? string("") : r["about"].get<string>())); if (v > top) { top = v; best = r; } }
            if (best.is_null() || guard() == 2) return {{"none", true}};
            if (!want.empty()) { size_t n = 0; const auto has = stems(best["about"].is_null() ? string("") : best["about"].get<string>()); for (auto & w : want) n += has.count(w); if (2 * n < want.size()) return {{"none", true}}; } // she said which one; another one is not sent in its place
            run("UPDATE album SET used=? WHERE id=?", {now, best["id"]}); return {{"none", false}, {"file", best["file"]}, {"about", best["about"]}, {"fits", top > 0}};
        }
        if (cmd == "own_put") return own_put(q.value("table", "message"), q.at("id"), q.at("text"));
        if (cmd == "limits") { if (q.contains("words")) set("limits", q["words"]); return {{"words", setting("limits", json::object())}, {"fixed", LIMITS_TEXT}, {"held", setting("held", json::array())}}; }
        if (cmd == "passes") return {{"passes", !barred(q.at("text"))}};
        if (cmd == "nerve") { if (q.contains("nerve")) { const json was = setting("nerve", json::object()); if (q["nerve"] != was) { set("nerve", q["nerve"]); new_page(); } } return {{"nerve", setting("nerve", json::object())}}; }
        if (cmd == "world") { json w = setting("world", json::object()); for (auto k : {"his", "hers"}) if (q.contains(k)) { w[k] = q[k]; w[k]["at"] = now; } set("world", w); if (q.contains("news")) set("news", {{"text", q["news"]}, {"at", now}}); return {{"world", w}}; }
        if (cmd == "nerve_near") { set("who_near", q.at("on")); return json::object(); }
        if (cmd == "nerves") return {{"who", nerve_who()}, {"now", nerve_now(q.value("text", ""))}};
        if (cmd == "profile") { for (auto k : {"his", "hers"}) if (q.contains(k)) set((string("profile_") + k).c_str(), q[k]); return {{"his", setting("profile_his", json::object())}, {"hers", setting("profile_hers", json::object())}}; }
        if (cmd == "guard") { if (q.contains("clear")) { guard_clear(); run("DELETE FROM setting WHERE key='doubt'"); set("sure", now); } const json g = setting("guard", nullptr); return {{"guard", guard()}, {"from", g.is_object() ? g["from"] : json(0)}}; }
        if (cmd == "phone_line") { // small words of a call, for what is happening at this moment
            static const std::map<string, string> what = {{"again", "هو حكى إشي بالمكالمة وما سمعتيه منيح. اطلبي منه يعيدها."}, {"back", "انقطعت المكالمة شوي ورجع هسا. رحّبي فيه بكلمة وخليه يكمّل."}, {"quiet", "إنتو بمكالمة وهو ساكت من فترة. كسّري السكوت بإشي خفيف منك، أو اسأليه وين سرح."}, {"quiet2", "إنتو بمكالمة ولسا ساكت. احكيله إنك هون ومبسوطة حتى وإنتو ساكتين."}};
            const auto f = what.find(q.value("what", "again")); if (f == what.end()) throw bad("what"); return {{"system", page()}, {"prompt", f->second + (last_words().empty() ? "" : " آخر كلامه: «" + cut(last_words(), 120) + "».") + " جملة وحدة محكية وقصيرة كثير، بدون إيموجي.\n\nالجملة:"}};
        }
        if (cmd == "leave") return leave();
        if (cmd == "leave_answer") return leave_answer(q.value("texts", json::array()));
        if (cmd == "missed") { // she called and he did not pick up: it leaves a trace, and a word
            if (!q.value("logged", false)) run("INSERT INTO message(mine,text,at,kind,media) VALUES(0,'',?,'first','call')", {now}); set("called", now);
            if (setting("initiative", "some") != "off") say_later(now + 90, "اتصلتي فيه وما رد. اكتبيله كلمة إنك رنّيتي، بخفة وبدون عتاب."); return {{"planned", json::array()}};
        }
        if (cmd == "fresh") return {{"fresh", fresh(q.at("text"))}};
        if (cmd == "photo") return photo_task(q.value("text", ""));
        if (cmd == "photo_ready") return photo_ready(q.at("output"), q.value("text", ""));
        if (cmd == "share") return share_task(q.value("text", ""));
        if (cmd == "shared") return shared_task(q.at("found"), q.value("interest", ""), q.value("asked", false));
        // ---- a month looked over on his computer ----
        if (cmd == "month_list") { // whole months only, never the one still being lived
            run("DELETE FROM bin WHERE gone<?", {now - 30 * 86400});
            return {{"months", run("SELECT strftime('%Y-%m', at+?, 'unixepoch') month, count(*) n FROM message WHERE kind!='later' AND coalesce(note,'')!='other' AND at<=? GROUP BY 1 HAVING month<strftime('%Y-%m', ?, 'unixepoch') ORDER BY 1", {off, now, now + off})},
                    {"bin", run("SELECT month, count(*) n, max(gone) gone FROM bin GROUP BY month ORDER BY month")}, {"recap", run("SELECT id, month, who, text FROM recap ORDER BY month DESC, id")}};
        }
        if (cmd == "month_talk") {
            json o = json::array(); for (auto & r : run("SELECT id, mine, text, at, media, extra FROM message WHERE kind!='later' AND coalesce(note,'')!='other' AND at<=? AND strftime('%Y-%m', at+?, 'unixepoch')=? ORDER BY at, id", {now, off, q.at("month")})) { r["reply_to"] = nullptr; o.push_back({{"id", r["id"]}, {"mine", r["mine"]}, {"at", r["at"]}, {"text", r["media"] == "call" ? string("(مكالمة)") : on_page(r)}}); }
            return {{"messages", o}, {"off", off}};
        }
        if (cmd == "month_apply") return month_apply(q);
        if (cmd == "month_undo") return month_undo(q.at("month"));
        if (cmd == "recap_drop") { run("DELETE FROM recap WHERE id=?", {q.at("id")}); return json::object(); }
        if (cmd == "clear_chat") { run("DELETE FROM message"); run("DELETE FROM bin"); run("UPDATE plan SET src=NULL"); run("DELETE FROM setting WHERE key IN('plan_note','ask_hour','heart','heart_upto','situation','talk_from','call_from','react_note','edit_note','last_search','gone')"); feel("عادي"); return sync_plans(); }
        if (cmd == "plans") return {{"plans", run("SELECT id, what, doing, wake, at, timed, soft FROM plan WHERE state='open' AND hers=0 AND (at IS NULL OR at>?) ORDER BY at IS NULL, at", {now - 43200})}};
        if (cmd == "plan_drop") { const json gone = unplan(q.at("id")); run("DELETE FROM plan WHERE id=?", {q["id"]}); return {{"dropped", gone}}; }
        if (cmd == "plans_sync") return sync_plans();

        if (cmd == "learn") return learn_task();
        if (cmd == "learned") return learned(q.at("upto"), q.at("output"), q.at("said"));
        if (cmd == "memories") {
            json out = json::array();
            const string p = plain(q.value("search", ""));
            for (auto & r : run("SELECT * FROM memory WHERE status!='refused' AND kind!='لحظة' ORDER BY status='ask' DESC, updated DESC, id DESC"))
                if (p.empty() || plain(r["text"].get<string>() + " " + r["subject"].get<string>()).find(p) != string::npos) out.push_back(r);
            return {{"memories", out}};
        }
        if (cmd == "add_memory") {
            const string t = trim(q.at("text"));
            if (t.empty()) throw bad("empty");
            if (forbidden(t)) return {{"result", "forbidden"}};
            return remember(q.value("kind", "شخصي"), trim(q.value("subject", t)), t, true);
        }
        if (cmd == "edit_memory") {
            const string t = trim(q.at("text"));
            if (t.empty()) throw bad("empty");
            if (forbidden(t)) return {{"result", "forbidden"}};
            run("UPDATE memory SET text=?, edited=1, updated=? WHERE id=?", {t, now, q.at("id")});
            return {{"result", "updated"}, {"memory", one(q.at("id"))}};
        }
        if (cmd == "accept_memory") {
            json r = one(q.at("id"));
            if (!r["replaces"].is_null()) run("DELETE FROM memory WHERE id=?", {r["replaces"]});
            run("UPDATE memory SET status='kept', replaces=NULL, updated=? WHERE id=?", {now, r["id"]});
            return {{"memory", one(r["id"])}};
        }
        // Refused facts are blanked but remembered as refused by text, so she does not ask again.
        if (cmd == "refuse_memory") { run("UPDATE memory SET status='refused', replaces=NULL WHERE id=?", {q.at("id")}); return json::object(); }
        if (cmd == "delete_memory") { run("DELETE FROM memory WHERE id=?", {q.at("id")}); return json::object(); }

        if (cmd == "settings") {
            for (auto & k : {"absence", "initiative", "internet", "voice", "photos", "calls", "can_photo", "statuses"}) if (q.contains(k)) set(k, q[k]);
            return {{"absence", setting("absence", "natural")}, {"initiative", setting("initiative", "some")}, {"internet", setting("internet", "on")}, {"voice", setting("voice", "on")},
                    {"photos", setting("photos", "on")}, {"calls", setting("calls", "on")}, {"statuses", setting("statuses", "on")}, {"can_photo", setting("can_photo", "on")}, {"mood", mood()["name"]}, {"taste", favourites(3)}};
        }
        if (cmd == "export")
            return {{"backup", {{"format", app_id}, {"version", 2}, {"made", now},
                                {"messages", run("SELECT id, mine, text, at, kind, note, reply_to, media, file, extra, edited, reaction, seen, learned FROM message WHERE at<=? ORDER BY id", {now})},
                                {"memories", run("SELECT * FROM memory ORDER BY id")}, {"settings", run("SELECT * FROM setting WHERE key NOT IN('page','situation','trial','draft','last_thought')")}, {"tastes", run("SELECT * FROM taste ORDER BY name")}, {"life", run("SELECT subject, text, at FROM life ORDER BY id")}, {"recap", run("SELECT month, who, text, at FROM recap ORDER BY id")}, {"bin", run("SELECT id, month, gone, file, line FROM bin ORDER BY id")}, {"album", run("SELECT file, about, tag, made, used, wear FROM album ORDER BY id")}, {"plans", run("SELECT what,doing,wake,at,timed,soft,hers,made,asked_hour,told,state FROM plan ORDER BY id")}, {"statuses", run("SELECT mine,kind,text,file,extra,why,at,gone,seen,said FROM status ORDER BY id")}}}};
        if (cmd == "import") {
            const json & b = q.at("backup");
            if (b.value("format", "") != app_id || b.value("version", 0) < 1 || b.value("version", 0) > 2) throw bad("unknown backup");
            run("BEGIN IMMEDIATE");
            try {
                for (auto t : {"message", "memory"}) run(string("DELETE FROM ") + t);
                run("DELETE FROM setting WHERE key NOT IN('tune','trial','nerve','world')"); // an old backup does not undo a newer update file
                for (auto & m : b.at("messages"))
                    run("INSERT INTO message(id,mine,text,at,kind,learned,note,reply_to,media,file,extra,edited) VALUES(?,?,?,?,?,?,?,?,?,?,?,?)",
                        {m.at("id"), m.at("mine"), m.at("text"), m.at("at"), m.at("kind"), m.at("learned"), m.at("note"), m.value("reply_to", json(nullptr)), m.value("media", json(nullptr)),
                         m.value("file", json(nullptr)), m.value("extra", json(nullptr)), m.value("edited", 0)});
                for (auto & m : b.at("messages")) run("UPDATE message SET reaction=?, seen=? WHERE id=?", {m.value("reaction", json(nullptr)), m.value("seen", 1), m.at("id")});
                if (b.contains("life")) { run("DELETE FROM life"); for (auto & x : b["life"]) run("INSERT INTO life(subject,text,at) VALUES(?,?,?)", {x.at("subject"), x.at("text"), x.at("at")}); }
                if (b.contains("album")) { run("DELETE FROM album"); for (auto & x : b["album"]) run("INSERT INTO album(file,about,tag,made,used,wear) VALUES(?,?,?,?,?,?)", {x.at("file"), x.at("about"), x.at("tag"), x.at("made"), x.at("used"), x.value("wear", json(nullptr))}); }
                run("DELETE FROM recap"); for (auto & x : b.value("recap", json::array())) run("INSERT INTO recap(month,who,text,at) VALUES(?,?,?,?)", {x.at("month"), x.at("who"), x.at("text"), x.at("at")});
                run("DELETE FROM bin"); for (auto & x : b.value("bin", json::array())) run("INSERT INTO bin(id,month,gone,file,line) VALUES(?,?,?,?,?)", {x.at("id"), x.at("month"), x.at("gone"), x.at("file"), x.at("line")});
                run("DELETE FROM plan"); run("DELETE FROM status");
                for (auto & x : b.value("plans", json::array())) run("INSERT INTO plan(what,doing,wake,at,timed,soft,hers,made,asked_hour,told,state) VALUES(?,?,?,?,?,?,?,?,?,?,?)", {x.at("what"), x.at("doing"), x.at("wake"), x.at("at"), x.at("timed"), x.at("soft"), x.at("hers"), x.at("made"), x.at("asked_hour"), x.at("told"), x.at("state")});
                for (auto & x : b.value("statuses", json::array())) run("INSERT INTO status(mine,kind,text,file,extra,why,at,gone,seen,said) VALUES(?,?,?,?,?,?,?,?,?,?)", {x.at("mine"), x.at("kind"), x.at("text"), x.at("file"), x.at("extra"), x.at("why"), x.at("at"), x.at("gone"), x.at("seen"), x.at("said")});
                if (b.contains("tastes")) for (auto & t : b["tastes"]) run("INSERT INTO taste(name,score,used) VALUES(?,?,?) ON CONFLICT(name) DO UPDATE SET score=excluded.score, used=excluded.used", {t.at("name"), t.at("score"), t.at("used")});
                for (auto & m : b.at("memories"))
                    run("INSERT INTO memory(id,kind,subject,text,status,edited,created,updated,asked,replaces) VALUES(?,?,?,?,?,?,?,?,?,?)",
                        {m.at("id"), m.at("kind"), m.at("subject"), m.at("text"), m.at("status"), m.at("edited"), m.at("created"), m.at("updated"), m.at("asked"), m.at("replaces")});
                for (auto & s : b.at("settings")) if (s.at("key") != "tune" && s.at("key") != "trial") run("INSERT INTO setting VALUES(?,?)", {s.at("key"), s.at("value")});
                if (setting("tune", json::object()).empty()) for (auto & s : b["settings"]) if (s["key"] == "tune") try {
                    json t = json::parse(s.at("value").get<string>()); t["format"] = "character-update"; set_tune(t, false); // checked like a file
                } catch (const std::exception &) {}
                run("COMMIT");
                new_page();
            } catch (...) { run("ROLLBACK"); throw; }
            return {{"messages", b["messages"].size()}, {"memories", b["memories"].size()}};
        }
        if (cmd == "wipe") {
            for (auto t : {"message", "memory", "taste", "life", "album", "plan", "status", "recap", "bin"}) run(string("DELETE FROM ") + t);
            run("DELETE FROM setting WHERE key NOT IN('tune','trial','nerve','world')"); // the update file is about her, not about him
            fill_taste();
            run("PRAGMA wal_checkpoint(TRUNCATE)");
            run("VACUUM");
            return json::object();
        }
        throw bad("unknown command " + cmd);
    }
};

room_mind * room_mind_open(const char * path) {
    auto * m = new room_mind;
    try {
        if (sqlite3_open(path, &m->db) != SQLITE_OK) throw bad("open");
        sqlite3_busy_timeout(m->db, 2000);
        m->create();
        return m;
    } catch (const std::exception &) {
        room_mind_close(m);
        return nullptr;
    }
}
void room_mind_close(room_mind * m) {
    if (!m) return;
    sqlite3_close(m->db);
    delete m;
}
char * room_mind_call(room_mind * m, const char * request) {
    json r;
    if (!m || !request) r = {{"ok", false}, {"error", "closed"}};
    else try {
        std::lock_guard<std::mutex> l(m->mu);
        r = m->call(json::parse(request));
        r["ok"] = true;
    } catch (const std::exception & e) { r = {{"ok", false}, {"error", e.what()}}; }
    const string s = r.dump(-1, ' ', false, json::error_handler_t::replace);
    char * c = (char *) malloc(s.size() + 1);
    memcpy(c, s.c_str(), s.size() + 1);
    return c;
}
void room_mind_free(char * r) { free(r); }
