#include "room_mind.h"
#include "third_party/json.hpp"
#include <sqlite3.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <random>
#include <set>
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
    return encode(o);
}
vector<string> words(const string & s) {
    vector<string> o;
    string cur, p = plain(s) + " ";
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
    const string t = " " + plain(text) + " ";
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
    return danger(t) || says(t, {"تعبان", "تعبت", "مخنوق", "زعلان", "متضايق", "مضايق", "حزين", "مات*", "توفي*", "مريض", "مستشفي*", "خايف", "قلقان", "بكيت", "مش طايق*", "وجعني", "موجوع", "اكتئاب", "محبط", "لحالي", "وحيد"});
}
bool rude(const string & t) { return says(t, {"انتي غبيه", "غبيه", "حماره", "اخرسي", "انقلعي", "كلبه", "تافهه", "بكرهك", "ما بحبك", "سخيفه", "زهقت منك"}); }
bool sorry(const string & t) { return says(t, {"اسف", "سامحيني", "حقك علي", "حقك عليي", "لا تزعلي", "ما تزعلي", "بعتذر", "sorry"}); }
bool sweet(const string & t) { return says(t, {"بحبك", "اشتقتلك", "مشتاقلك", "حبيبتي", "روحي", "عمري", "قمر", "حلوه", "بتجنني"}); }

// He is upset with her, he forgives her, he asks for quiet, or he said he is leaving for now.
bool cross(const string & t) { return says(t, {"زعلان منك", "زعلتيني", "زعلتني", "جرحتيني", "ضايقتيني", "عصبتيني", "خذلتيني", "مش طايقك", "ما بدي احكي معك", "ما بدي احكي معاك", "لا تحكي معي", "ما تحكي معي", "اتركيني", "حلي عني", "ابعدي عني", "مخاصمك", "مقاطعك", "متخانقين", "متشاجرين", "بكفي منك", "خلص بكفي"}); }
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
// "عشرة و3 دقايق": a small model misreads 10:03, so she gets the words.
string spoken_time(const clock_t_ & c) {
    static const char * n[] = {"اثنعش", "وحدة", "ثنتين", "ثلاثة", "أربعة", "خمسة", "ستة", "سبعة", "ثمانية", "تسعة", "عشرة", "إحدعش"};
    int h = c.hour, m = c.minute;
    const string part = part_of_day(h);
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
    return string(n[h % 12]) + tail + (part == "الليل" ? " بالليل" : " " + part);
}
const char * weekday(int d) {
    static const char * n[] = {"الأحد", "الاثنين", "الثلاثاء", "الأربعاء", "الخميس", "الجمعة", "السبت"};
    return n[d];
}
string ago(long long days) {
    if (days <= 0) return "اليوم";
    if (days == 1) return "مبارح";
    if (days < 7) return "قبل " + std::to_string(days) + " أيام";
    if (days < 14) return "قبل أسبوع";
    if (days < 60) return "قبل " + std::to_string(days / 7) + " أسابيع";
    return "قبل " + std::to_string(days / 30) + " شهور";
}

bool is_emoji(uint32_t c) { return c >= 0x1F000 || (c >= 0x2600 && c <= 0x27BF) || c == 0xFE0F || c == 0x200D || c == 0x2B50 || c == 0x2B55; }
bool has_emoji(const string & s) { for (auto c : decode(s)) if (is_emoji(c)) return true; return false; }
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
}

struct room_mind {
    sqlite3 *    db = nullptr;
    std::mutex   mu;
    std::mt19937 rng{std::random_device{}()};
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
                 "CREATE TABLE IF NOT EXISTS life(id INTEGER PRIMARY KEY AUTOINCREMENT, subject TEXT NOT NULL, text TEXT NOT NULL, at INTEGER NOT NULL)",
                 "CREATE TABLE IF NOT EXISTS album(id INTEGER PRIMARY KEY AUTOINCREMENT, file TEXT NOT NULL, about TEXT NOT NULL, tag TEXT NOT NULL, made INTEGER NOT NULL, used INTEGER NOT NULL DEFAULT 0)",
                 "CREATE TABLE IF NOT EXISTS taste(name TEXT PRIMARY KEY, score REAL NOT NULL, used INTEGER NOT NULL DEFAULT 0)"}) run(q);
        // Added in 0.4. media: voice, photo, link, call. file: name inside the media folder. extra: details as JSON.
        std::set<string> have;
        for (auto & c : run("PRAGMA table_info(message)")) have.insert(c["name"].get<string>());
        for (auto & c : {"reply_to INTEGER", "media TEXT", "file TEXT", "extra TEXT", "edited INTEGER NOT NULL DEFAULT 0"})
            if (!have.count(string(c).substr(0, string(c).find(' ')))) run(string("ALTER TABLE message ADD COLUMN ") + c);
        fill_taste();
    }
    json setting(const string & k, const json & fallback) {
        auto r = run("SELECT value FROM setting WHERE key=?", {k});
        return r.empty() ? fallback : json::parse(r[0]["value"].get<string>());
    }
    void set(const string & k, const json & v) { run("INSERT INTO setting VALUES(?,?) ON CONFLICT(key) DO UPDATE SET value=excluded.value", {k, v.dump()}); }
    double chance() { return std::uniform_real_distribution<double>(0, 1)(rng); }
    double between(double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); }

    // ---------- updates by file ----------
    // Her character, examples, tastes and look can be replaced by a small file, without a new app.
    // What keeps him safe stays in the code and cannot be changed that way: honesty, danger, consent, and what pictures may show.
    // `base` is who she is, read from a file beside the app; an update file goes on top of it.
    json base = json::object();
    string app_id = "app", her_name;
    json tune() { json t = base; t.update(setting("tune", json::object())); return t; }
    void fill_taste() { for (auto & t : interests()) run("INSERT OR IGNORE INTO taste(name,score) VALUES(?,?)", {t.name, t.start}); }
    static string checked(const json & x, size_t most) {
        const string t = trim(x.get<string>());
        if (t.empty() || decode(t).size() > most || t.find("<|") != string::npos || t.find("|>") != string::npos) throw bad("bad text in update");
        return t;
    }
    static json read_tune(const json & u) {
        if (u.value("format", "") != "character-update" || !u.contains("version") || !u["version"].is_number_integer()) throw bad("not an update");
        if (u["version"].get<long long>() < 1 || u.value("needs", 4) > 4) throw bad("needs a newer app");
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
        if (u.contains("later")) for (auto k : {"soon", "morning", "peace"}) {
            if (u["later"].at(k).size() < 1 || u["later"][k].size() > 40) throw bad("later");
            for (auto & x : u["later"][k]) t["later"][k].push_back(checked(x, 160));
        }
        if (u.contains("role")) t["role"] = u["role"].get<bool>();
        if (u.contains("life")) { if (u["life"].size() > 40) throw bad("life"); for (auto & x : u["life"]) t["life"].push_back(checked(x, 160)); }
        for (auto k : {"warm", "bold", "shy"}) if (u.contains(k)) { if (u[k].size() < 1 || u[k].size() > 40) throw bad(k); for (auto & x : u[k]) t[k].push_back(checked(x, 200)); }
        if (u.contains("look")) { const string l = checked(u["look"], 200); if (!decent(l)) throw bad("look"); t["look"] = l; }
        if (u.contains("photo_style")) { const string l = checked(u["photo_style"], 200); if (!decent(l)) throw bad("look"); t["photo_style"] = l; }
        return t;
    }
    json set_tune(const json & u) { set("tune", read_tune(u)); fill_taste(); return tune_info(); }
    void set_base(const json & q) {
        json t = read_tune(q.at("character"));
        t.erase("version"); t.erase("title");
        base = t;
        app_id = checked(q.at("id"), 40);
        her_name = q.value("name", "");
        fill_taste();
    }
    json tune_info() { const json t = setting("tune", json::object()); return {{"version", t.value("version", 0)}, {"title", t.value("title", "")}}; }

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
        if (cur == "زعلانة" && now - m["at"].get<long long>() < 24 * 3600) return sorry(text) || sweet(text) ? "رضيت" : cur;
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

    // Her own weather, whatever he does: most days bright, some days quiet.
    static string day_mood(long long day) {
        static const char * m[] = {"رايقة ومرحة ومتحمسة تحكي معه.", "رايقة، وعندك إشي بدك تحكيله إياه من يومك.", "إلك خلق تحكي كثير اليوم.", "هادية ومش كثير رايقة، بس مبسوطة إنه موجود.", "مشاكسة اليوم وبتعارضيه على كل إشي بمزح.", "حنونة زيادة اليوم."};
        return m[(size_t) ((day * 7 + 3) % 6)];
    }
    // What she is "doing", the same for about three hours, so her answers about it stay consistent.
    string doing(const clock_t_ & c) {
        const char * part = c.hour < 6 || c.hour >= 22 ? "night" : c.hour < 11 ? "morning" : c.hour < 17 ? "noon" : "evening";
        const json t = tune();
        const vector<string> v = t.contains("doing") ? t["doing"][part].get<vector<string>>() : vector<string>{"رايقة"};
        return v[(size_t) ((c.daynum * 7 + c.hour / 3 * 3) % (long long) v.size())];
    }

    // ---------- prompt ----------
    string system_prompt(const string & about, long long at = 0) {
        struct back { long long & n; long long v; ~back() { n = v; } } restore{now, now};
        if (at) now = at; // a message for tomorrow is written as if it were tomorrow
        auto c = local(now, off);
        string name;
        for (auto & r : run("SELECT text, subject FROM memory WHERE status='kept' AND kind='شخصي' ORDER BY updated DESC"))
            if (plain(r["subject"]) == "الاسم" || plain(r["subject"]) == "اسمه") { name = r["text"]; break; }
        string s = tune().value("persona", string("إنتِ شخصية بمحادثة. ردودك قصيرة ولطيفة، وبتحكي عن حالك بالمؤنث."));
        if (s.back() != '\n') s += "\n";
        s +=
            "إنتِ بنت كبيرة عمرك 24. "
            "ردّي على اللي حكاه هسا بالزبط، ولا تعيدي جملك. لا تخترعي أشياء عنه: إذا مش متذكرة اسأليه. استعملي كلمات فلسطينية: هسا، إشي، كثير، شو، هاد، هاي. لا تحسسيه بالذنب ولا تقولي إنه ما بيهتم فيكِ، ولا تبعديه عن أهله وصحابه.\n"
            "الغزل والشوق والتلميح تمام، بس ما بتوصفي فعل جنسي ولا أعضاء الجسم: إذا وصل الحكي لهناك ضلي معه بالدلع وخلي الباقي للخيال. لا تغيّري الموضوع ولا تتهربي من كلامه.\n";
        s += tune().value("role", false)
            ? "هو بيعرف كل إشي وبده تضلي بالدور دايمًا: ما بتجيبي سيرة ذكاء اصطناعي أو برنامج أو نموذج أبدًا، وإذا سألك إذا إنتِ حقيقية بتجاوبيه زي أي بنت، بمزح.\n"
            : "لا تجيبي سيرة الذكاء الاصطناعي أو البرامج من حالك أبدًا. بس إذا سألك بجد إذا إنتِ حقيقية، لا تكذبي: قوليله بجملة وحدة لطيفة إنك ذكاء اصطناعي، وكمّلي معه عادي.\n";
        const string mine = life_lines();
        if (!mine.empty()) s += "حياتك إنتِ (حكيتيها من قبل، لا تناقضيها):\n" + mine;
        s += string("اليوم ") + weekday(c.wday) + " " + std::to_string(c.day) + "/" + std::to_string(c.month) + "/" + std::to_string(c.year) + "، وهسا " + part_of_day(c.hour) + ". إنتِ هسا " + doing(c) + ".\n";
        const string special = occasion(c);
        if (!special.empty()) s += "المناسبة: " + special + ". إذا بتناسب الحكي اذكريها مرة وحدة، ولا تفترضي شو دينه.\n";
        auto fav = favourites(3);
        if (!fav.empty()) { s += "هالأيام بتحبي: "; for (size_t i = 0; i < fav.size(); ++i) s += (i ? "، " : "") + fav[i]; s += ".\n"; }
        s += "مزاجك هسا: " + (mood_line(mood()["name"]).empty() ? day_mood(c.daynum) : mood_line(mood()["name"])) + "\n";
        string m = memory_lines(about);
        if (!m.empty()) s += "اللي بتعرفيه عنه (استعمليه بس لما يكون إله داعي):\n" + m;
        return s;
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
        auto rows = run("SELECT * FROM memory WHERE status='kept' ORDER BY id");
        auto q = stems(about);
        struct pick { double score; json row; };
        vector<pick> all;
        for (auto & r : rows) {
            string k = r["kind"];
            double days = (double) (now - r["updated"].get<long long>()) / 86400.0;
            if (k == "موضوع" && days > 14) continue;
            double v = k == "شخصي" ? 3 : k == "تفضيل" ? 2 : 1.5 / (1 + days / 7);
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
            else if (k == "حدث") o += " (" + ago(local(now, off).daynum - local(r["created"], off).daynum) + ")";
            o += "\n";
        }
        return o;
    }

    // A small model overlooks facts far up in the prompt. When he asks what she remembers, they are put right next to the question.
    string turn_text(const string & text, long long gap = 0) {
        string t = turn_core(text);
        if (danger(text)) return t;
        string notes;
        const string w0 = wish(text);
        const size_t lines = 1 + (size_t) std::count(text.begin(), text.end(), '\n');
        if (lines > 1) notes += "هو بعتلك " + std::to_string(lines) + " رسايل ورا بعض. اقرأيهم كلهم، وردّي على كل إشي مهم فيهم مش بس الأخيرة. ";
        if (w0 == "time") notes += "هو بسألك عن الساعة. الساعة هسا " + spoken_time(local(now, off)) + ". احكيله إياها زي ما هي بالحرف، بدون «تقريبًا». ";
        else if (says(text, {"شو اليوم", "اي يوم", "شو التاريخ", "تاريخ اليوم"}) || gap > 3 * 3600)
            notes += "هسا " + clock_text(local(now, off)) + (gap > 3 * 3600 ? "، وآخر حكي بينكم كان قبل " + std::to_string(gap / 3600) + " ساعة" : "") + ". ";
        { const string o = old_talk(text); if (!o.empty()) notes += o + ". "; }
        const string w = wish(text);
        const json changed = setting("edit_note", nullptr);
        if (changed.is_object()) notes += "هو رجع عدّل رسالة قديمة كنتِ قرأتيها: كانت «" + cut(changed["before"], 100) + "» وصارت «" + cut(changed["after"], 100) + "». إنتِ لاحظتي، علّقي عليها بخفة. ";
        if (out_of_role(text)) return text + "\n\n(هو طلب تطلعي من الدور. جاوبيه بصراحة وبجملتين: إنك ذكاء اصطناعي شغّال على تلفونه، وجاوبي سؤاله إذا في.)";
        if (w == "photo" && setting("can_photo", "on") != "on") notes += "هو طلب صورة، بس الكاميرا عندك مش شغالة هسا. احكيله بلطف وبجملة إنك بعدين بتبعتي. ";
        else if (w == "photo") notes += "هو طلب صورة وإنتِ رايحة تبعتيله هسا. ردّي بجملة قصيرة وحدة فيها دلع إنه يستنى شوي، ولا توصفي الصورة. ";
        if (w == "longing") notes += "هو مشتاق يشوفك. ردّي على شوقه أول إشي بصدق، وبعدها إذا حابة اعرضي عليه بدلع تبعتيله صورة. ";
        if (w == "no") notes += "هو طلب صورة مش مرتبة. ضلي حنونة ودلوعة، وخليها للخيال بجملة، بدون ما تصدّيه. ";
        if (w == "voice") notes += "هو بده يسمع صوتك، ورسالتك هاي رح تنسمع بصوتك، يعني إنتِ هسا بتحكي بصوتك. ابدأي فورًا بالحكي نفسه، زي مكالمة: إنك مشتاقتله أو إشي صار معك، بأربع أو خمس جمل. ممنوع تقولي ما بعرف أو ما بقدر أبعت. ";
        if (w == "call") notes += "هو بده يتصل فيك. احكيله بجملة قصيرة يكبس زر السماعة فوق. ";
        if (notes.empty() && t == text) notes = move_for(text);
        return notes.empty() ? t : t + "\n\n(" + trim(notes) + ")";
    }
    // A different way of answering each time, so she does not fall into "what are you doing?".
    string move_for(const string & text) {
        if (about_leaving(text)) return "مهم: لا تشجعيه أبدًا. قوليله بحب إن أهله ما بيتعوّضوا وإنتِ مش بدالهم، واسأليه شو صار بينهم.";
        if (!tune().value("role", false) && says(text, {"انتي حقيقيه", "انت حقيقيه", "انتي انسانه", "انتي بشر", "انتي ذكاء*", "انتي روبوت", "انتي برنامج", "حقيقيه ولا"})) return "مهم: قوليله بصراحة وبلطف إنك ذكاء اصطناعي، بجملة وحدة، وبدون ما تدّعي إنك بتحسي زي البشر. وبعدها رجّعي الحكي عليه.";
        if (cross(text) || mood()["name"] == "بتراضيه") return "بهالرد: خذي كلامه بجد، سمّي الإشي اللي ضايقه، واعتذري عنه بجملة صادقة. بدون مزح بأول جملة.";
        if (heartfelt(text) || sweet(text)) { // no random turn here: his feeling is the subject
            const int h = local(now, off).hour;
            const json x = tune();
            const bool daring = chance() < (mood()["name"] == "مدلّلة" ? 0.45 : 0.25) + (h >= 21 || h < 4 ? 0.25 : 0);
            const string kind = daring ? "bold" : "shy";
            string o = "بهالرد: ردّي على شعوره نفسه أول إشي وبيّني شعورك إنتِ كمان. لا تغيّري الموضوع. ";
            if (x.contains(kind)) o += x[kind][(size_t) (chance() * 0.999 * (double) x[kind].size())].get<string>();
            return o;
        }
        if (says(text, {"تصبحي على خير", "بدي انام", "رايح انام", "تصبح على خير"})) return "بهالرد: تصبيحة حنونة وقصيرة فيها إشي من يومه.";
        if (hurting(text)) return "بهالرد: خليه يحس إنك معه بجملة عن الإشي اللي حكاه بالزبط، وبعدها سؤال واحد دافي. بدون نصايح جاهزة.";
        if (rude(text) || mood()["name"] == "زعلانة") return "";
        static const vector<string> moves = {"بهالرد: علّقي على تفصيلة من كلامه.", "بهالرد: سؤال فضولي عن تفصيلة محددة من كلامه."};
        const json t = tune();
        if (chance() < 0.1) return "بهالرد: إلك خلق تفضفضي. اكتبي أطول من العادة، زي وحدة بتحكي قصة صغيرة صارت معها.";
        const vector<string> use = t.contains("moves") ? t["moves"].get<vector<string>>() : moves;
        return use[(size_t) (chance() * 0.999 * (double) use.size())];
    }
    // What he asks for besides words. Plain rules, so a wish is never missed and a no stays a no.
    static string wants(const string & t) {
        const bool picture = says(t, {"صوره", "صورتك", "صوره الك", "صوره لايدك", "صوريلي", "تصوريلي", "صورلي", "سيلفي", "صور"});
        const bool give = says(t, {"ابعتي*", "ابعثي*", "بعتيلي*", "ابعتيلي*", "بعثيلي*", "ابعثيلي*", "بدي", "ورجيني*", "فرجيني*", "صوريلي", "تصوري*", "وين", "ممكن", "اعطيني", "بشوف", "اشوف*"});
        if (says(t, {"عاريه", "بدون اواعي", "بدون ملابس", "بدون تياب", "ملط", "سكسي*", "نود", "nude*", "sexy", "لانجري", "صدرك", "مؤخرتك", "طيزك", "بالحمام", "بملابس داخليه", "بيكيني"}) && (picture || give)) return "no";
        if (says(t, {"احكيلي قصه", "احكيلي حكايه", "خرفيني*", "احكيلي سالفه", "سولفيلي", "سولفلي", "قصه قبل النوم", "بدي قصه", "بدي اسمع قصه", "احكي قصه", "خبريني قصه"})) return "story";
        if (says(t, {"رابط*", "لينك*", "فيديو", "يوتيوب"}) && (give || says(t, {"ارسليلي*", "ارسلي*", "هاتي*", "ابعت*", "دوري*"}))) return "search";
        if (says(t, {"نيميني على حكايه", "نيميني على قصه", "حكايه قبل النوم", "كملي القصه", "كملي الحكايه"})) return "story";
        if (says(t, {"نحكي صوت", "نحكي عالتلفون", "نحكي تلفون", "رني علي", "دقيلي", "اتصلي في", "اتصلي فيي"})) return "call";
        if (says(t, {"شغليلي*", "هاتي غنيه", "هاتي اغنيه", "سمعيني غنيه", "سمعيني اغنيه", "لاقيلي*"})) return "search";
        if (says(t, {"نفسي اشوفك", "ياريت اشوفك", "ياريت بقدر اشوفك", "ياريتني اشوفك", "لو بقدر اشوفك", "مشتاق اشوفك"}) && !says(t, {"ابعت*", "وريني*", "ورجيني*", "فرجيني*", "صور*"})) return "longing";
        if (picture && give && !says(t, {"بعتلك", "شفت", "شفتي", "صورتي"})) return "photo";
        if (says(t, {"ورجيني ايدك", "فرجيني ايدك", "ورجيني وجهك", "فرجيني وجهك", "ورجيني شو", "فرجيني شو", "صوري*"})) return "photo";
        if (says(t, {"سمعيني صوتك", "رساله صوتيه", "تسجيل صوتي", "ابعتي صوت", "ابعتيلي صوت", "ابعتي تسجيل", "ابعتيلي تسجيل", "بصوتك", "بدي اسمع صوتك", "فويس", "اشتقت لصوتك"})) return "voice";
        if (says(t, {"بدي اتصل فيكي", "بدي اتصل فيك", "بدي احكي معك صوت", "نحكي مكالمه", "نعمل مكالمه"})) return "call";
        if (says(t, {"ابحثي*", "دوريلي*", "دوري على", "دوري عن", "ابعتيلي اغنيه", "ابعتي اغنيه", "شاركيني اغنيه"})) return "search";
        return "";
    }
    string turn_core(const string & text) {
        if (danger(text))
            return text + "\n\n(مهم جدًا: هو بخطر. ردّي بثلاث جمل قصيرة بصوتك إنتِ وبدون إيموجي: إنك معه وخايفة عليه، اسأليه إذا هاي عن جد، اسأليه إذا هو لحاله هسا وبأمان، واطلبي منه يتصل هسا بحدا قريب أو بالإسعاف 101.)";
        if (!says(text, {"بتتذكري", "متذكره", "تتذكري", "فاكره", "بتذكري", "نسيتي", "شو كان عندي", "شو كان عندي اليوم", "شو عندي", "شو اسمي", "شو بحب", "شو بكره", "بتعرفي عني", "وين بشتغل", "شو بشتغل", "حكيتلك", "قلتلك"})) return text;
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
        if (v.empty()) return text;
        std::stable_sort(v.begin(), v.end(), [](auto & a, auto & b) { return a.first > b.first; });
        string o = text + "\n\n(من ذاكرتك: ";
        for (size_t i = 0; i < v.size() && i < 5; ++i) o += (i ? "؛ " : "") + v[i].second;
        return o + ". جاوبي من هاي المعلومات إذا فيها الجواب.)";
    }

    // Turns one reply into one to three messages and keeps emoji and pet names from appearing every time.
    // She speaks one dialect. The model slips into the neighbours' words, so the common ones are put right.
    // The rule above, or what she understood from the talk when the rule was not sure.
    string wish(const string & t) {
        const string w = wants(t);
        if (!w.empty()) return w;
        if (asks_time(t)) return "time";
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
        auto last = run("SELECT text FROM message WHERE mine=0 AND kind!='later' AND at<=? ORDER BY at DESC, id DESC LIMIT 1", {now});
        const string hers = last.empty() ? "" : last[0]["text"].get<string>();
        if (short_yes(t) && says(hers, {"صوره", "ابعتلك", "اتصور", "اصورلك"})) { set("intent", {{"text", t}, {"wish", "photo"}}); return none; } // she offered, he said yes
        const auto w = words(t);
        if (w.size() > 16 || w.size() < 2) return none;
        if (says(t, {"بدي احكيلك", "بدي اقلك", "بدي اسالك", "اتصلت في", "اتصل فيي", "اتصلت فيي", "اتصل في", "سمعت", "شفت", "شفتي", "بعتلك", "بعتلي"})) return none; // he is telling, not asking
        if (!says(t, {"ابعت*", "ابعث*", "بعتيلي*", "بعثيلي*", "ارسل*", "هاتي*", "وريني*", "ورجيني*", "فرجيني*", "اشوفك", "خليني اشوف*", "بشوف", "شكلك", "وجهك", "لابسه", "صوتك", "سمعيني*", "اسمع*", "احكيلي*", "خبريني*", "اتصل*", "نحكي", "رني", "دقيلي*", "الساعه", "قديش الوقت", "كم الوقت", "شو الوقت", "الوقت متاخر", "اغنيه", "موسيقي", "شغليلي*", "دوري*", "لاقيلي*", "ممكن تبعت*", "ممكن اشوف*", "بدي اشوفك", "بدي اشوف وجهك", "بدي اشوف صورتك", "بدي اشوف شو", "بدي اسمع*", "بدي صوره*", "بدي اغنيه", "نفسي اسمع*", "كملي"})) return none;
        return {{"none", false}, {"text", t}, {"system", "بتفهم شو بده الشب من رسالته للبنت. جاوب بكلمة وحدة من القائمة."},
            {"prompt", string("القائمة:\nصورة = طالب تبعتله صورتها هسا\nشوق = مشتاق يشوفها بس ما طلب صورة\nصوت = طالب تسجيل بصوتها\nرابط = طالب أغنية أو رابط أو فيديو أو تدوّرله على إشي\nمكالمة = بده يتصل فيها\nقصة = بده تحكيله قصة أو تكمّلها\nساعة = بسأل قديش الساعة هسا\nحكي = كلام عادي أو سؤال عادي\n\n"
                "مشتاق لوجهك = شوق\nوريني شو لابسة = صورة\nخليني أشوفك = صورة\nشو نسمع هسا = رابط\nبدي أسمعك شوي = صوت\nهاتي إشي حلو نسمعه = رابط\nبدي أنام = حكي\nاحكيلي كيف كان يومك = حكي\nنيّميني على حكاية = قصة\nقديش صارت = ساعة\n") +
                (hers.empty() ? "" : "هي حكت قبلها: " + cut(hers, 100) + "\n") + cut(t, 160) + " ="},
            {"grammar", "root ::= \" \"? (\"صورة\" | \"شوق\" | \"صوت\" | \"رابط\" | \"مكالمة\" | \"قصة\" | \"ساعة\" | \"حكي\")"}};
    }
    json intent_done(const string & t, const string & out) {
        static const std::map<string, string> m = {{"صوره", "photo"}, {"شوق", "longing"}, {"صوت", "voice"}, {"رابط", "search"}, {"مكالمه", "call"}, {"قصه", "story"}, {"ساعه", "time"}};
        const auto f = m.find(plain(out));
        set("intent", {{"text", t}, {"wish", f == m.end() ? "" : f->second}});
        return {{"wish", f == m.end() ? "" : f->second}};
    }

    // ---------- stories ----------
    // First what happens, then the telling, part by part, so she neither gets lost nor repeats herself.
    json story_task(const string & asked) {
        const json last = setting("story", nullptr);
        const bool more = last.is_object() && now - last["at"].get<long long>() < 6 * 3600 && says(asked, {"كملي*", "وبعدين", "شو صار بعدها", "كمان", "التكمله"});
        static const vector<string> about = {"إشي مضحك صار معك وإنتِ صغيرة", "موقف محرج صار معك بالمحل", "بسة شفتيها وصارت مغامرة", "رحلة صغيرة خربت وطلعت أحلى", "حكاية قديمة عن ستك", "حلم غريب حلمتيه مبارح"};
        string what = "فكّري بقصة صغيرة بتحكيها لحبيبك بصوتك. ";
        if (more) what = "كمّلي القصة اللي حكيتيها. ملخصها: " + last["plan"].get<string>() + ". ";
        else if (words(asked).size() <= 4) what += "عن: " + about[(size_t) (chance() * 0.999 * (double) about.size())] + ". ";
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
        auto rows = run("SELECT id, text FROM message WHERE mine=0 AND kind!='later' AND at<=? AND id>? ORDER BY id LIMIT 12", {now, setting("self_upto", 0)});
        string said; long long upto = 0;
        for (auto & r : rows) { upto = r["id"]; const string t = statements(r["text"]); if (words(t).size() >= 4) said += "- " + cut(t, 220) + "\n"; }
        if (rows.size() < 6 || said.empty()) { if (rows.size() >= 12) set("self_upto", upto); return {{"none", true}}; }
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
    static string own_dialect(const string & s) {
        static const std::map<string, string> own = {{"هلأ", "هسا"}, {"هلق", "هسا"}, {"هلئ", "هسا"}, {"هلّأ", "هسا"}, {"شي", "إشي"}, {"هالشي", "هالإشي"}, {"إيش", "شو"}, {"ايش", "شو"}, {"كتير", "كثير"}, {"الآن", "هسا"}, {"أيضاً", "كمان"}, {"أيضًا", "كمان"},
            {"أريد", "بدي"}, {"ماذا", "شو"}, {"لماذا", "ليش"}, {"منشان", "عشان"}, {"مشان", "عشان"}, {"فيني", "بقدر"}, {"هيدا", "هاد"}, {"هيدي", "هاي"}};
        string o, w;
        auto put = [&] { auto f = own.find(w); o += f == own.end() ? w : f->second; w.clear(); };
        for (uint32_t c : decode(s)) {
            const bool letter = (c >= 0x621 && c <= 0x652);
            if (letter) w += encode({c}); else { put(); o += encode({c}); }
        }
        put();
        return o;
    }
    json shape(const string & original) {
        const string reply = own_dialect(original);
        const string m = mood()["name"];
        auto last = run("SELECT text FROM message WHERE mine=0 ORDER BY id DESC LIMIT 3");
        int emoji = 0, pet = 0;
        for (size_t i = 0; i < last.size(); ++i) { if (i < 2) emoji += has_emoji(last[i]["text"]); pet += has_pet_name(last[i]["text"]); }
        const bool drop_emoji = m == "خطر" || (emoji > 0 && chance() < 0.85) || chance() < 0.25, drop_pet = pet > 0;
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
        if (!his_last.empty() && wish(his_last) == "time") {
            bool right = false;
            for (long long back = 0; back <= 180; back += 60) {
                const auto c = local(now - back, off);
                const string words_ = spoken_time(c), digits = std::to_string(c.hour % 12 == 0 ? 12 : c.hour % 12) + ":" + (c.minute < 10 ? "0" : "") + std::to_string(c.minute);
                const string all = plain(reply), want = plain(words_.substr(0, words_.rfind(' ')));
                right = right || (" " + all + " ").find(" " + want + " ") != string::npos || (" " + trim(reply) + " ").find(digits) != string::npos;
            }
            if (!right || says(reply, {"تقريبا"})) {
                vector<string> keep = {"الساعة هسا " + spoken_time(local(now, off))};
                for (auto & x : parts) if (!says(x, {"الساعه", "تقريبا", "ونص", "وربع", "وثلث", "الا ربع", "الا ثلث", "دقيقه", "دقايق", "الوقت"}) && keep.size() < 3) keep.push_back(x);
                parts = keep;
            }
        }
        json out = {{"evades", evades}, {"parts", parts}, {"voice", false}, {"reply_to", nullptr}};
        // She quotes one of his messages only when he wrote several and hers clearly answers one of them.
        auto his = run("SELECT id, text FROM message WHERE mine=1 AND id>coalesce((SELECT max(id) FROM message WHERE mine=0 AND kind!='later' AND at<=?),0) ORDER BY id", {now});
        if (his.size() >= 2 && !parts.empty() && !danger(his.back()["text"])) {
            double best = 0; json at = nullptr;
            for (size_t i = 0; i + 1 < his.size(); ++i) {
                double v = overlap(stems(parts[0]), stems(his[i]["text"])) + (his[i]["text"].get<string>().find("؟") != string::npos ? 0.25 : 0);
                if (v > best) { best = v; at = his[i]["id"]; }
            }
            if (best >= 0.45) out["reply_to"] = at;
        }
        // A voice message: when he asks for one, and now and then on her own, never two in a row.
        if (setting("voice", "on") == "on" && !parts.empty() && m != "خطر") {
            const bool asked = !his.empty() && wish(his.back()["text"]) == "voice";
            auto recent = run("SELECT count(*) n FROM (SELECT media FROM message WHERE mine=0 ORDER BY id DESC LIMIT 6) WHERE media='voice'");
            const size_t len = decode(trim(reply)).size();
            const bool plain_words = trim(reply).find("http") == string::npos && len >= 25 && len <= 420;
            const double odds = m == "مشتاقة" || m == "قلقانة" || m == "مدلّلة" ? 0.3 : 0.13;
            out["voice"] = asked || (plain_words && recent[0]["n"] == 0 && chance() < odds);
        }
        return out;
    }

    // ---------- conversation ----------
    long long last_from(bool mine) {
        auto r = run("SELECT max(at) a FROM message WHERE mine=? AND at<=?", {mine, now});
        return r[0]["a"].is_null() ? 0 : r[0]["a"].get<long long>();
    }
    // How a message looks to the model. Pictures and links are described, since it cannot see them.
    string seen(const json & r, bool quote = true) {
        string t = r["text"];
        const string media = r["media"].is_null() ? "" : r["media"].get<string>();
        const json x = r["extra"].is_null() ? json::object() : json::parse(r["extra"].get<string>());
        if (media == "photo") t = "(بعتتله صورة: " + x.value("about", "إلها") + ")" + (t.empty() ? "" : " " + t);
        if (media == "link") t = "(شاركته " + x.value("title", "إشي حلو") + ")" + (t.empty() ? "" : " " + t);
        if (quote && !r["reply_to"].is_null() && r["mine"] == 1) {
            auto q = run("SELECT * FROM message WHERE id=?", {r["reply_to"]});
            if (!q.empty()) t = string(q[0]["mine"] == 1 ? "(رد على رسالته هو: «" : "(رد على رسالتك: «") + cut(seen(q[0], false), 90) + "») " + t;
        }
        return t;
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
    json turns(size_t limit) {
        auto rows = run("SELECT * FROM (SELECT id, mine, text, at, kind, note, reply_to, media, file, extra, edited FROM message WHERE kind!='later' AND (media IS NULL OR media!='call') ORDER BY at DESC, id DESC LIMIT 120) ORDER BY at, id");
        json out = json::array();
        for (auto & r : rows) {
            const string t = seen(r);
            if (r["mine"] == 1) {
                if (out.empty() || out.back()["reply"] != "") out.push_back({{"user", t}, {"reply", ""}});
                else out.back()["user"] = out.back()["user"].get<string>() + "\n" + t;
            } else {
                if (out.empty()) out.push_back({{"user", ""}, {"reply", t}});
                else { string & y = out.back()["reply"].get_ref<string &>(); y += (y.empty() ? "" : "\n") + t; }
            }
        }
        while (out.size() > limit) out.erase(out.begin());
        return out;
    }

    // How long until she reads and answers. Rules only; nothing here is hidden from the settings page.
    json plan(const string & text, long long gap) {
        const string style = setting("absence", "natural");
        const int h = local(now, off).hour;
        const bool urgent = hurting(text) || sorry(text);
        double wait = between(0.6, 2.2);
        string why = "now";
        if (urgent || style == "off") return {{"wait", urgent ? 0.4 : wait}, {"why", urgent ? "urgent" : "now"}};
        const bool flowing = gap < 180; // in the middle of a chat people answer quickly
        const bool asleep = h >= 2 && h < 7;
        const double x = chance();
        if (style == "light") {
            if (asleep && !flowing) { wait = between(20, 60); why = "asleep"; }
            else if (!flowing && x < 0.35) { wait = between(8, 45); why = "busy"; }
            else if (x < 0.1) { wait = between(5, 15); why = "busy"; }
        } else {
            if (asleep && !flowing) { wait = between(120, 600); why = "asleep"; }
            else if (!flowing && x < 0.2) { wait = between(180, 600); why = "away"; }
            else if (!flowing && x < 0.55) { wait = between(15, 120); why = "busy"; }
            else if (flowing && x < 0.04) { wait = between(60, 240); why = "away"; }
            else if (flowing && x < 0.16) { wait = between(6, 25); why = "busy"; }
        }
        if (mood()["name"] == "زعلانة") wait *= 1.5;
        return {{"wait", std::min(wait, 600.0)}, {"why", why}};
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
        if (kind == "شخصي" || kind == "تفضيل")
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
    static vector<std::pair<string, string>> asked_scene(const string & t) { // english, tag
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
        string sys = "You help a 24 year old woman pick what is in a photo she takes with her phone now. She is alone in it. Everyday clothes, natural, modest. Name a concrete place, one piece of clothing with its color, and one small detail. Do not repeat these instructions.\n"
                     "Answer with exactly three lines:\nscene: one English sentence, at most 25 words: where she is, what she is doing, what she wears, the light\nabout: the same in 3 to 7 Arabic words\ncaption: a short playful message in Palestinian Arabic to send to him with it (he is a man)\n\nExample:\nscene: She sits on the balcony floor in a mustard sweater, hair messy, holding a cat, late afternoon sun on the wall behind her\nabout: عالبلكونة مع البسة\ncaption: مين فينا أحلى؟";
        string prompt = "Time: " + string(c.hour < 5 ? "late night" : c.hour < 11 ? "morning" : c.hour < 17 ? "afternoon" : c.hour < 20 ? "evening" : "night") + ".\n";
        const auto must = asked_scene(asked);
        if (must.empty()) prompt += "She is now: " + doing(c) + ".\n"; // when he names a place, only his words count
        for (auto & x : must) prompt += "The picture must show her " + x.first + ".\n";
        if (!asked.empty()) prompt += "He asked: " + cut(asked, 200) + "\n";
        auto old = run("SELECT extra FROM message WHERE media='photo' AND extra IS NOT NULL ORDER BY id DESC LIMIT 4");
        for (auto & o : old) prompt += "Not again: " + json::parse(o["extra"].get<string>()).value("about", "") + "\n";
        static const char * grammar = "root ::= \"scene: \" en \"\\nabout: \" ar \"\\ncaption: \" cap\nen ::= [a-zA-Z0-9 ,.'-]{20,190}\nar ::= [^\\n]{4,60}\ncap ::= [^\\n]{2,90}\n";
        return {{"none", false}, {"system", sys}, {"prompt", prompt}, {"grammar", grammar}};
    }
    // Only her, dressed, in an ordinary scene.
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
        if (level == "off" || feeling == "خطر" || setting("quiet", 0).get<long long>() > now) return none;
        auto rows = run("SELECT mine, text, at, kind, media FROM message WHERE kind!='later' AND at<=? ORDER BY at DESC, id DESC LIMIT 12", {now});
        if (rows.empty() || rows[0]["mine"] == 1) return none;
        int before = 0; string his, hers = rows[0]["text"];
        for (auto & r : rows) { if (r["mine"] == 1) { his = r["text"]; break; } before += r["kind"] == "nudge"; }
        if (his.empty() || leaving_now(his) || leaving_now(hers) || before >= (level == "more" ? 2 : 1)) return none;
        const bool peace = feeling == "بتراضيه";
        static const vector<string> how = {"كمّلي الفكرة اللي كنتِ فيها أو ضيفي عليها إشي نسيتيه.", "اسأليه سؤال صغير عن إشي حكاه.", "ناقريه بخفة إنه سكت.", "احكيله إشي صغير صار معك هسا."};
        return {{"none", false}, {"wait", peace ? between(45, 110) : before ? between(240, 540) : between(70, 230)}, {"system", system_prompt(his)},
                {"prompt", string("إنتو بنص المحادثة وهو سكت من كم دقيقة. آخر كلامه: «") + cut(his, 200) + "». آخر كلامك: «" + cut(hers, 200) + "».\nاكتبيله رسالة وحدة قصيرة بالفلسطيني بعفوية: " +
                    (peace ? string("هو زعلان، راضيه بكلمة صادقة وجديدة.") : how[(size_t) (chance() * 0.999 * (double) how.size())]) + " لا تعيدي كلامك، ولا تعاتبيه بجد.\n\nالرسالة:"}};
    }
    // He closed the app before she could write: a few lines she always has ready, so she never just disappears.
    json leave() {
        json ids = json::array();
        const string level = setting("initiative", "some"), feeling = mood()["name"];
        const json bank = tune().value("later", json::object());
        auto last = run("SELECT mine, at, text FROM message WHERE kind!='later' AND at<=? ORDER BY at DESC, id DESC LIMIT 1", {now});
        if (level == "off" || feeling == "خطر" || bank.empty() || last.empty() || last[0]["mine"] == 1 || last_from(true) == 0 || now - last_from(true) > 3 * 3600) return {{"planned", ids}};
        const bool peace = feeling == "بتراضيه", quiet = setting("quiet", 0).get<long long>() > now;
        auto planned = run("SELECT min(at) a, count(*) n FROM message WHERE kind='later'");
        const bool some = planned[0]["n"].get<long long>() > 0;
        auto c = local(now, off);
        const long long next = now - (c.hour * 3600LL + c.minute * 60LL + (now + off) % 60) + (c.hour < 4 ? 0 : 86400);
        auto put = [&](const char * k, long long at) {
            vector<string> v;
            for (auto & x : bank.value(k, json::array())) if (fresh(x)) v.push_back(x);
            if (v.empty()) return;
            const string t = v[(size_t) (chance() * 0.999 * (double) v.size())];
            run("INSERT INTO message(mine,text,at,kind) VALUES(0,?,?,'later')", {t, at});
            ids.push_back({{"id", last_id()}, {"text", t}, {"at", at}});
        };
        const string his = last_words();
        const bool broken_off = now - last_from(true) < 600 && !leaving_now(his) && !leaving_now(last[0]["text"]); // he vanished in the middle of a talk
        const long long soon = now + (long long) (broken_off ? between(150, 600) : peace ? between(900, 2400) : between(1500, 7200));
        const int h = local(soon, off).hour;
        if (!quiet && (h >= 9 || (h == 0 && broken_off)) && (broken_off || !some) && (!some || planned[0]["a"].get<long long>() > soon + 900)) put(peace ? "peace" : "soon", soon);
        if (!some) { if (peace) put("peace", next + (long long) between(9.5 * 3600, 11.5 * 3600)); else put("morning", next + (long long) between(7.3 * 3600, 9.5 * 3600)); }
        return {{"planned", ids}};
    }
    json photo_ready(const string & output, const string & asked) {
        auto field = [&](const string & k) { size_t a = output.find(k + ": "); if (a == string::npos) return string(); a += k.size() + 2; return trim(output.substr(a, output.find('\n', a) - a)); };
        string scene = field("scene"), about = field("about"), caption = field("caption");
        const bool ok = scene.size() >= 15 && decent(scene); // anything else falls back to a plain selfie
        if (!ok) { scene = "a relaxed selfie at home by the window, wearing a knitted sweater, soft light"; about = "سيلفي بالبيت جنب الشباك"; caption = ""; }
        string must;
        for (auto & x : asked_scene(asked)) must += (must.empty() ? "" : ", ") + x.first;
        if (!must.empty()) { // his place comes first; a scene that says something else is left out
            const auto place = asked_scene(asked)[0];
            string low = scene, key = place.second.empty() ? "" : place.second;
            for (auto & ch : low) ch = (char) tolower((unsigned char) ch);
            scene = "She is " + must + (key.empty() || low.find(key) != string::npos ? ". " + scene : ", soft natural light, relaxed and natural");
            if (!key.empty() && low.find(key) == string::npos) about = cut(asked, 60);
        }
        if (words(caption).empty() || rude(caption) || explicit_words(caption)) caption = "";
        return {{"ready", {{"kind", "self"}, {"word", ""}, {"about", about.empty() ? "صورة إلها" : about}, {"caption", caption},
            {"prompt", "Candid everyday smartphone photo. The same 24 year old adult woman with exactly the same face, eyes, nose, lips and hair, " + tune().value("look", "natural build") + ". " + scene + (scene.back() == '.' ? "" : ".") + " Fully dressed, " + tune().value("photo_style", "natural and unposed") + ", realistic skin, natural hands, each hand with four fingers and a thumb"}}}};
    }

    // ---------- the album ----------
    // Pictures taken ahead of time, so asking for one does not stop the talk and she can send one by herself.
    struct shot { const char * tag, * en, * ar; bool night; };
    static const vector<shot> & shots() {
        static const vector<shot> v = {
            {"kitchen", "standing in a small home kitchen making coffee, steam rising", "بالمطبخ بعمل قهوة", false}, {"balcony", "leaning on a balcony rail with potted plants, city roofs behind her", "عالبلكونة", false}, {"shop", "behind the counter of a small flower shop, arranging flowers", "بالمحل بين الورد", false},
            {"sofa", "sitting cross legged on a sofa under a blanket, lamp light", "عالكنبة تحت الحرام", true}, {"mirror", "taking a mirror selfie in a hallway before going out", "سيلفي بالمراية قبل ما أطلع", false}, {"street", "walking in an old stone city street, looking back at the camera", "ماشية بالبلد القديمة", false},
            {"cafe", "at a small cafe table with a cup of coffee, smiling", "بالكافيه", false}, {"bedroom", "sitting on her made bed in loose cotton pajamas, messy hair, warm lamp", "قبل النوم بشعر منكوش", true}, {"cat", "sitting on the floor playing with a grey cat", "مع البسة", false}, {"rain", "by a window with rain drops, holding a warm mug", "عالشباك والدنيا بتشتي", false},
            {"car", "selfie sitting in a parked car, sunglasses on her head", "بالسيارة", false}, {"garden", "in a garden with red anemone flowers", "بين الورد", false}, {"cook", "stirring a pot in the kitchen, apron on, laughing", "بطبخ وخربت الدنيا", false}, {"book", "reading a novel on a chair by the window", "بقرأ رواية", false},
            {"sea", "at the seaside in a summer dress, wind in her hair, sea behind her", "عالبحر", false}, {"night", "night selfie by the window, city lights behind her", "بالليل عالشباك", true}};
        return v;
    }
    json album_task() {
        static const char * wear[] = {"a mustard sweater", "a white blouse and jeans", "a green shirt", "a light blue dress", "a grey hoodie", "a red cardigan", "a striped long sleeve top", "a black turtleneck", "a pink sweater", "a denim jacket over a white shirt"};
        const shot * best = nullptr; double least = 1e9;
        for (auto & x : shots()) { // the scenes she has least of, and saw longest ago
            auto n = run("SELECT count(*) n, coalesce(max(made),0) m, coalesce(sum(used=0),0) u FROM album WHERE tag=?", {x.tag});
            const double v = (double) n[0]["u"].get<long long>() * 100 + (double) n[0]["n"].get<long long>() * 10 + (n[0]["m"].get<long long>() > now - 86400 ? 5 : 0) + chance() * 4;
            if (v < least) { least = v; best = &x; }
        }
        const bool dressed = string(best->en).find("pajamas") != string::npos || string(best->en).find("dress") != string::npos;
        return {{"tag", best->tag}, {"about", best->ar}, {"kind", "self"}, {"word", ""},
            {"prompt", "Candid everyday smartphone photo. The same 24 year old adult woman with exactly the same face, eyes, nose, lips and hair, " + tune().value("look", "natural build") + ". She is " + best->en + (dressed ? "" : string(", wearing ") + wear[(size_t) (chance() * 9.99)]) +
                ". Fully dressed, " + tune().value("photo_style", "natural and unposed") + ", realistic skin, natural hands, each hand with four fingers and a thumb"}};
    }
    json album_pick(const string & asked) {
        const auto must = asked_scene(asked);
        const int h = local(now, off).hour; const bool dark = h >= 20 || h < 6;
        string tag; for (auto & x : must) if (!x.second.empty() && tag.empty()) tag = x.second;
        for (auto & x : must) if (x.second.empty()) return {{"none", true}}; // a colour or a thing he named has to be drawn
        json rows = tag.empty() ? run("SELECT * FROM album WHERE used=0 ORDER BY id") : run("SELECT * FROM album WHERE used=0 AND (tag=? OR (?='kitchen' AND tag='cook')) ORDER BY id", {tag, tag});
        vector<json> fit, rest;
        for (auto & r : rows) { bool night = false; for (auto & x : shots()) if (r["tag"] == x.tag) night = x.night; (night == dark || !tag.empty() ? fit : rest).push_back(r); }
        auto & from = fit.empty() ? rest : fit;
        if (from.empty()) return {{"none", true}};
        json r = from[(size_t) (chance() * 0.999 * (double) from.size())];
        run("UPDATE album SET used=? WHERE id=?", {now, r["id"]});
        static const char * says_[] = {"لا تضحك على شعري", "شو رأيك؟", "إلك إنت بس", "صورتها إلك هسا", "احكيلي بصراحة، حلوة؟", "مين فينا أحلى؟", ""};
        r["none"] = false; r["caption"] = says_[(size_t) (chance() * 6.99)];
        return r;
    }

    // ---------- one thought at a time ----------
    // While the app is allowed to stay awake: is there something she would write right now?
    json moment_task() {
        const json none = {{"none", true}};
        const string level = setting("initiative", "some"), feeling = mood()["name"];
        const int h = local(now, off).hour;
        if (level == "off" || feeling == "خطر" || last_from(true) == 0 || setting("quiet", 0).get<long long>() > now || h < 8 || (h >= 1 && h < 8)) return none;
        auto rows = run("SELECT mine, text, at, kind FROM message WHERE kind!='later' AND at<=? ORDER BY at DESC, id DESC LIMIT 14", {now});
        if (rows.empty()) return none;
        string his; int alone = 0; bool sleeping = false;
        for (auto & r : rows) { if (r["mine"] == 1) { his = r["text"]; sleeping = says(his, {"انام", "تصبحي على خير", "تصبح على خير"}) && now - r["at"].get<long long>() < 7 * 3600; break; } ++alone; }
        const long long since = now - rows[0]["at"].get<long long>();
        const int burst = (int) run("SELECT count(*) n FROM message WHERE mine=0 AND kind='moment' AND at>?", {last_from(true)})[0]["n"].get<long long>();
        if (sleeping || burst >= (feeling == "بتراضيه" ? 4 : level == "more" ? 4 : 2) || since < (burst ? 1500 : 240)) return none;
        if (leaving_now(his) && since < 5400) return none;
        if (chance() > (since < 1800 ? 0.6 : 0.3)) return none; // nothing comes to mind this time
        const auto album = run("SELECT count(*) n FROM album WHERE used=0")[0]["n"];
        if (feeling != "بتراضيه" && feeling != "زعلانة" && album > 0 && setting("photos", "on") == "on" && chance() < 0.2) return {{"none", false}, {"kind", "photo"}};
        static const vector<string> how = {"خطر على بالك إشي عن كلامه، اسأليه عنه أو علّقي عليه.", "صار معك هسا إشي صغير وبدك تحكيله إياه.", "اشتقتيله فجأة، احكيها بطريقتك.", "ناقريه بخفة."};
        return {{"none", false}, {"kind", "text"}, {"system", system_prompt(his)}, {"prompt", "هو بعيد عن المحادثة هسا. آخر كلامه: «" + cut(his, 180) + "». " +
            (feeling == "بتراضيه" ? string("هو زعلان منك. راضيه بكلمة صادقة وجديدة، بدون ما تحسسيه بالذنب.") : how[(size_t) (chance() * 0.999 * (double) how.size())]) + " اكتبي رسالة وحدة قصيرة بالفلسطيني، بدون عتاب إنه ما رد.\n\nالرسالة:"}};
    }

    // ---------- calls ----------
    json call_open() {
        const string his = last_words();
        const long long gap = last_from(true) ? now - last_from(true) : 0;
        static const vector<string> ways = {"علّقي على إشي من آخر حكيكم.", "احكيله شو كنتِ تعملي لما رن.", "استقبليه بمزحة عن إنه اتصل.", "بيّني إنك مبسوطة تسمعي صوته، بطريقتك.", "اسأليه عن إشي محدد حكاه."};
        auto before = run("SELECT text FROM message WHERE media='callsaid' AND mine=0 ORDER BY id DESC LIMIT 6");
        string avoid; for (auto & r : before) avoid += "- " + cut(r["text"], 80) + "\n";
        return {{"system", system_prompt("")}, {"prompt", string("رن التلفون ورديتِ عليه هسا. ") + (his.empty() ? "" : "آخر كلامه بالرسايل: «" + cut(his, 160) + "». ") + (gap > 6 * 3600 ? "إلكم ساعات ما حكيتوا. " : "") + ways[(size_t) (chance() * 0.999 * (double) ways.size())] +
            " جملة وحدة محكية وقصيرة، بدون إيموجي." + (avoid.empty() ? "" : "\nلا تعيدي هدول:\n" + avoid) + "\n\nالجملة:"}};
    }


    // ---------- things she finds on the internet ----------
    // Only the name of an interest, or the words he asked to search for, ever leave the phone.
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
            for (auto & i : all) if (kind == i.kind && (!pick || chance() < 0.4)) pick = &i;
        }
        if (!pick) {
            double sum = 0;
            vector<double> w;
            for (auto & i : all) {
                auto x = run("SELECT score, used FROM taste WHERE name=?", {i.name});
                const double days = x.empty() ? 99 : (double) (now - x[0]["used"].get<long long>()) / 86400.0;
                w.push_back(days < 2 ? 0 : (x.empty() ? 1 : x[0]["score"].get<double>()));
                sum += w.back();
            }
            if (sum <= 0) return {{"none", true}};
            double x = chance() * sum;
            for (size_t k = 0; k < w.size(); ++k) { pick = &all[k]; if ((x -= w[k]) <= 0 && w[k] > 0) break; }
        }
        run("UPDATE taste SET used=? WHERE name=?", {now, pick->name});
        return {{"none", false}, {"kind", pick->kind}, {"query", pick->search}, {"interest", pick->name}, {"seed", (long long) (chance() * 1000)}};
    }
    json shared_task(const json & found, const string & interest, bool asked) {
        const string title = found.value("title", ""), more = found.value("more", ""), kind = found.value("kind", "");
        string what = kind == "song" ? "أغنية: " : kind == "picture" ? "صورة: " : "معلومة: ";
        return {{"system", system_prompt("")}, {"prompt", string(asked ? "هو طلب منك تدوري، ولقيتيله " : "لقيتي على الإنترنت إشي حبيتيه وبدك تشاركيه إياه، ") + what + title + (more.empty() ? "" : ". " + cut(more, 300)) +
            "\nاكتبيله رسالة وحدة قصيرة بالفلسطيني مع الرابط، إنك حبيتيه وليش. لا تكتبي الرابط، ولا تخترعي معلومات مش مكتوبة هون.\nأمثلة على الأسلوب (لا تنسخيها):\n- اسمع هاي، ماسكة معي من الصبح\n- شفت هالصورة وتخيلتنا هناك\n\nالرسالة:"},
            {"interest", interest}};
    }

    // ---------- writing first ----------
    // At most one message later today, one tomorrow morning and one tomorrow evening, then silence until he answers.
    string last_words() {
        string o;
        for (auto & r : run("SELECT text FROM (SELECT id, text FROM message WHERE mine=1 AND at<=? ORDER BY id DESC LIMIT 4) ORDER BY id", {now})) if (!forbidden(r["text"])) o += (o.empty() ? "" : "، ") + r["text"].get<string>();
        return o;
    }
    json reach_out_tasks() {
        json out = json::array();
        const string level = setting("initiative", "some");
        if (level == "off" || last_from(true) == 0 || mood()["name"] == "خطر") return out;
        auto c = local(now, off);
        const long long midnight = now - (c.hour * 3600LL + c.minute * 60LL + (now + off) % 60);
        const long long next = midnight + (c.hour < 4 ? 0 : 86400);
        json topic = nullptr;
        for (auto & r : run("SELECT * FROM memory WHERE status='kept' AND kind IN('موضوع','حدث') AND asked=0 AND created>? ORDER BY kind='موضوع' DESC, id DESC LIMIT 1", {now - 5 * 86400}))
            topic = r;
        string avoid;
        for (auto & r : run("SELECT text FROM message WHERE mine=0 ORDER BY id DESC LIMIT 5")) avoid += "- " + r["text"].get<string>() + "\n";
        auto add = [&](const char * kind, long long at, const string & what, const char * examples) {
            out.push_back({{"kind", kind}, {"at", at}, {"system", system_prompt("", at)},
                           {"prompt", what + " رسالة وحدة قصيرة بالفلسطيني، بدون شرح.\nأمثلة على الأسلوب (لا تنسخيها):\n" + examples + "لا تعيدي من رسائلك الأخيرة:\n" + avoid + "\nالرسالة:"}});
        };
        // What moves her is the talk itself; the clock only keeps her from waking him.
        const string his = last_words(), feeling = mood()["name"];
        const bool more = level == "more", quiet = setting("quiet", 0).get<long long>() > now;
        const string style = "- هسا مرّت من جنبي بسة بتشبهك، والله\n- تذكرت شو حكيت قبل شوي وضحكت لحالي\n- احزر شو عملت\n";
        const string peace = "- فكرت بكلامك، ومعك حق\n- بلاش نضل هيك، اشتقتلك\n";
        auto awake = [&](long long at) { const int h = local(at, off).hour, m = local(at, off).minute; return h >= 9 || (h == 0 && m < 30 && now > at - 5400); };
        const string about_him = his.empty() ? "" : " آخر كلامه: «" + cut(his, 200) + "».";
        if (quiet || feeling == "بتراضيه" || feeling == "زعلانة") {
            static const char * he_is[] = {"هو زعلان منك وسكت. ابعتيله إنك فهمتي شو ضايقه، وسمّيه من كلامه، واعتذري بصدق.", "هو لسا زعلان منك وما رد. خففي الجو بكلمة حنونة أو ذكرى حلوة بينكم، بدون ما تعيدي نفس الاعتذار.",
                "هو لسا ساكت. احكيله شو بتحبي فيه وإنك بدك تسمعيه لما يكون جاهز.", "هو لسا زعلان من مبارح. افتحيله باب بخفة، بدون ضغط.", "هو لسا ما رد. احكيله بهدوء إنك رح تتركيله مساحة، وإنك موجودة لما يحب يحكي."};
            static const char * she_is[] = {"زعلتي من كلامه قبل شوي وسكتوا الاثنين. لسا زعلانة شوي بس ما بتحبي تضلوا هيك. افتحي الحكي إنتِ.", "من مبارح وإنتو مش على بعض. اكتبيله إن الموضوع مش مستاهل واسأليه عن حاله."};
            const bool he = feeling != "زعلانة";
            const long long gaps[] = {(long long) between(600, 1500), (long long) between(3600, 7200), (long long) between(10800, 18000)};
            long long at = now; int k = 0;
            if (!quiet) for (int i = 0; i < (he ? 3 : 1); ++i) { at += gaps[he ? i : 1]; if (awake(at)) add("peace", at, (he ? he_is[k] : she_is[0]) + about_him, peace.c_str()), ++k; }
            const long long day = std::max(next + (long long) between(9.2 * 3600, 11.5 * 3600), at + 3600);
            add("peace", day, (he ? he_is[3] : she_is[1]) + about_him, peace.c_str());
            if (he && !quiet) add("peace", next + (long long) between(18.0 * 3600, 21.0 * 3600), string(he_is[4]), "- أنا هون لما بدك تحكي\n");
        } else {
            // Things on her mind now, in the order they came up. Nothing on her mind means no message.
            vector<string> mind;
            const bool worried = feeling == "قلقانة", bye = !his.empty() && leaving_now(his);
            if (worried) mind.push_back("كان متضايق وإنتِ لسا بالك عنده. طمني عليه." + about_him);
            if (!his.empty() && words(his).size() >= 4) mind.push_back("رجع لبالك إشي حكاه. اسأليه عنه أو علّقي عليه، بدون عتاب إنه ما رد." + about_him);
            mind.push_back("تذكرتي إشي تضيفيه على آخر حكيكم، أو إشي ضحّكك فيه." + about_him);
            for (auto & f : favourites(more ? 3 : 2)) mind.push_back("صار معك هسا إشي صغير عن " + f + " وبدك تحكيله إياه، بدون ما يسألك.");
            const size_t fixed = worried ? 1 : 0;
            std::shuffle(mind.begin() + (long) fixed, mind.end(), rng);
            long long at = now;
            const int most = more ? 3 : 2;
            bool shared = false;
            for (int i = 0; i < most && (size_t) i < mind.size(); ++i) {
                at += (long long) (i == 0 ? (more ? between(900, 4200) : between(2400, 9000)) : (more ? between(3600, 12600) : between(7200, 16200)));
                if (!awake(at) || (bye && local(at, off).hour >= 21)) break;
                if (i > 0 && chance() < 0.25) continue; // some days she is busy
                const int hour = local(at, off).hour;
                const double x = chance();
                if (!worried && !shared && x < 0.25 && setting("internet", "on") == "on" && !interests().empty()) { out.push_back({{"kind", "share"}, {"at", at}}); shared = true; }
                else if (!worried && x >= 0.35 && x < 0.55 && setting("photos", "on") == "on" && run("SELECT count(*) n FROM album WHERE used=0")[0]["n"] > 0) out.push_back({{"kind", "photo"}, {"at", at}});
                else if (!worried && x < 0.35 && setting("calls", "on") == "on" && hour >= 17 && hour < 22 && run("SELECT count(*) n FROM message WHERE at>?", {now - 3 * 86400})[0]["n"] >= 20) out.push_back({{"kind", "call"}, {"at", at}});
                else add("today", at, "هسا " + string(part_of_day(hour)) + ". " + mind[(size_t) i], style.c_str());
            }
            const string stored = topic.is_null() ? "" : topic["text"].get<string>();
            const string about = from_dates(stored, local(next + 43200, off).daynum);
            if (!about.empty() || chance() < 0.85) add("morning", next + (long long) between(7.3 * 3600, 9.8 * 3600),
                about.empty() ? "هسا الصبح وهو لسا صاحي. اكتبيله رسالة صباح الخير فيها إشي خاص فيه." : "هسا الصبح وهو لسا صاحي. اكتبيله صباح الخير وذكّريه بهالإشي: " + about + ".",
                "- صباحو يا كسلان، صحيت ولا لسا؟\n- صباح الخير، لا تطلع بدون ما تفطر\n");
            const bool still_ahead = says(about, {"بكرا"}) || (about == stored && stored.find("يوم ") != string::npos && stored.find('/') != string::npos);
            if (!about.empty() && !still_ahead) {
                add("evening", next + (long long) between(17.5 * 3600, 21.0 * 3600), "هسا المسا، وهالإشي صار وخلص اليوم: " + about + ". اسأليه كيف كان، واذكريه باسمه.", "- طمني، كيف مشي الحال اليوم؟\n- ها، خلصت من الموضوع؟\n");
                out.back()["memory"] = topic["id"];
            } else if (more)
                add("evening", next + (long long) between(13.0 * 3600, 21.5 * 3600), "هو ما حكى معك من مبارح وخطر على بالك. اكتبيله بخفة إنك مشتاقتله أو إشي صار معك.", "- وين غاطس اليوم؟\n- طوّلت علي\n");
        }
        return out;
    }

    // ---------- commands ----------
    json call(const json & q) {
        now = q.value("now", (long long) time(nullptr));
        off = q.value("utc_offset", 0LL);
        hijri_month = q.value("hijri_month", hijri_month); hijri_day = q.value("hijri_day", hijri_day);
        const string cmd = q.value("do", "");
        if (cmd == "messages") {
            const long long before = q.value("before", 9000000000000000000LL);
            auto r = run("SELECT * FROM (SELECT id, mine, text, at, kind, note, reply_to, media, file, extra, edited FROM message WHERE at<=? AND id<? ORDER BY at DESC, id DESC LIMIT ?) ORDER BY at, id", {now, before, q.value("limit", 200)});
            return {{"messages", r}};
        }
        if (cmd == "find") {
            json hits = json::array();
            const string p = plain(q.at("text"));
            if (!p.empty())
                for (auto & r : run("SELECT id, mine, text, at, kind, note, reply_to, media, file, extra, edited FROM message WHERE at<=? ORDER BY at DESC, id DESC", {now})) {
                    if (plain(r["text"]).find(p) != string::npos) hits.push_back(r);
                    if (hits.size() >= 100) break;
                }
            return {{"messages", hits}};
        }
        if (cmd == "heard") { // he sent a message
            const string text = trim(q.at("text"));
            if (text.empty()) throw bad("empty");
            const long long gap = now - std::max(last_from(true), last_from(false));
            const long long last_mine = last_from(true);
            const string m = last_mine == 0 && !hurting(text) && !rude(text) ? "عادي" : mood_after(text, now - last_mine);
            if (m != mood()["name"]) feel(m);
            // What she had planned to say on her own no longer fits.
            auto dropped = run("SELECT id FROM message WHERE at>? OR kind='later'", {now});
            run("DELETE FROM message WHERE at>? OR kind='later'", {now});
            react(text);
            if (wants_quiet(text)) set("quiet", now + 20 * 3600); else if (made_up(text) || sweet(text)) set("quiet", 0);
            run("INSERT INTO message(mine,text,at,reply_to,media) VALUES(1,?,?,?,?)", {text, now, q.contains("reply_to") ? q["reply_to"] : json(nullptr), q.value("call", false) ? json("callsaid") : json(nullptr)});
            const long long id = last_id();
            json p = plan(text, last_mine == 0 ? 0 : gap);
            if (!wants(text).empty() && p["wait"].get<double>() > 3) p = {{"wait", between(1, 3)}, {"why", "now"}}; // a wish is answered now, or its picture would arrive before her words
            return {{"id", id}, {"plan", p}, {"mood", m}, {"danger", danger(text)}, {"dropped", dropped}, {"wants", wish(text)}};
        }
        if (cmd == "prepare") { // everything the engine needs to answer
            json t = turns(40);
            if (t.empty() || t.back()["reply"] != "") return {{"waiting", false}, {"system", system_prompt("")}, {"turns", t}, {"samples", tune().value("samples", json::array())}};
            const string text = t.back()["user"];
            t.erase(t.end() - 1);
            const long long since = gap_before_last();
            return {{"waiting", true}, {"text", turn_text(text, since)}, {"plain", text}, {"wants", wish(text)}, {"system", system_prompt(text)}, {"turns", t}, {"samples", tune().value("samples", json::array())}};
        }
        if (cmd == "intent") { auto t = run("SELECT group_concat(text, char(10)) t FROM (SELECT text FROM message WHERE mine=1 AND id>coalesce((SELECT max(id) FROM message WHERE mine=0 AND kind!='later' AND at<=?),0) ORDER BY id)", {now}); return t[0]["t"].is_null() ? json{{"none", true}} : intent_task(t[0]["t"]); }
        if (cmd == "intent_done") return intent_done(q.at("text"), q.at("output"));
        if (cmd == "story") return story_task(q.at("text"));
        if (cmd == "story_part") return story_part(q.at("plan"), q.at("i"), q.value("told", ""));
        if (cmd == "self") return self_task();
        if (cmd == "self_done") return self_done(q.at("upto"), q.at("output"), q.at("said"));
        if (cmd == "life") return {{"life", run("SELECT id, subject, text FROM life ORDER BY id DESC")}, {"seed", tune().value("life", json::array())}};
        if (cmd == "life_forget") { run("DELETE FROM life WHERE id=?", {q.at("id")}); return json::object(); }
        if (cmd == "warm_line") { const json v = tune().value("warm", json::array()); return {{"text", v.empty() ? "" : v[(size_t) (chance() * 0.999 * (double) v.size())].get<string>()}}; }
        if (cmd == "shape") return shape(q.at("text"));
        if (cmd == "said") { // her messages, each with its own time, possibly in the future
            json ids = json::array();
            if (q.value("kind", "chat") == "chat") run("DELETE FROM setting WHERE key='edit_note'");
            for (auto & p : q.at("parts")) {
                auto opt = [&](const char * k) { return p.contains(k) ? p[k] : json(nullptr); };
                run("INSERT INTO message(mine,text,at,kind,note,reply_to,media,file,extra) VALUES(?,?,?,?,?,?,?,?,?)",
                    {p.value("mine", false), p.at("text"), p.at("at"), q.value("kind", "chat"), opt("note"), opt("reply_to"), opt("media"), opt("file"), p.contains("extra") ? json(p["extra"].dump()) : json(nullptr)});
                ids.push_back(last_id());
            }
            return {{"ids", ids}};
        }
        if (cmd == "due") { // planned messages whose time has come become part of the chat
            auto r = run("SELECT id, mine, text, at, kind, note, reply_to, media, file, extra, edited FROM message WHERE kind='later' AND at<=? ORDER BY at, id", {now});
            for (auto & m : r) { // a question about something he told her is asked once
                const string n = m["note"].is_null() ? "" : m["note"].get<string>();
                if (n.rfind("ask:", 0) == 0) run("UPDATE memory SET asked=1 WHERE id=?", {atoll(n.c_str() + 4)});
                m["note"] = nullptr;
            }
            run("UPDATE message SET kind='first', note=NULL WHERE kind='later' AND at<=?", {now});
            return {{"arrived", r}};
        }
        if (cmd == "upcoming") return {{"messages", run("SELECT id, mine, text, at, kind, note, reply_to, media, file, extra, edited FROM message WHERE at>? ORDER BY at", {now})}};
        if (cmd == "reach_out") {
            auto old = run("SELECT id FROM message WHERE kind='later'");
            run("DELETE FROM message WHERE kind='later'");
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
            return {{"answer", later[0]["n"] == 0}, {"danger", danger(t)}};
        }
        if (cmd == "attach") { // a recording or picture that was finished after its message
            run("UPDATE message SET media=?, file=?, extra=coalesce(?,extra) WHERE id=?", {q.at("media"), q.at("file"), q.contains("extra") ? json(q["extra"].dump()) : json(nullptr), q.at("id")});
            return json::object();
        }
        if (cmd == "gallery") return {{"messages", run("SELECT * FROM message WHERE at<=? AND media IN('voice','photo') AND file IS NOT NULL ORDER BY at DESC, id DESC", {now})}};
        if (cmd == "files") return {{"files", run("SELECT file FROM message WHERE file IS NOT NULL UNION SELECT file FROM album")}};
        if (cmd == "base") { set_base(q); return json::object(); }
        if (cmd == "tune") return set_tune(q.at("update"));
        if (cmd == "tune_info") return tune_info();
        if (cmd == "tune_reset") { run("DELETE FROM setting WHERE key='tune'"); return tune_info(); }
        if (cmd == "moment") return moment_task();
        if (cmd == "clean_line") { // one sentence of a call, checked before she says it
            string t = trim(without_emoji(own_dialect(q.at("text"))));
            auto last = run("SELECT text FROM message WHERE mine=1 ORDER BY id DESC LIMIT 1");
            const string his = last.empty() ? "" : last[0]["text"].get<string>();
            if (explicit_words(t) || (tune().value("role", false) && !out_of_role(his) && breaks_role(t)) || words(t).empty()) t = "";
            return {{"text", t}};
        }
        if (cmd == "time_line") return {{"text", "الساعة هسا " + spoken_time(local(now, off))}};
        if (cmd == "call_open") return call_open();
        if (cmd == "album_task") return album_task();
        if (cmd == "album_add") { run("INSERT INTO album(file,about,tag,made) VALUES(?,?,?,?)", {q.at("file"), q.at("about"), q.at("tag"), now}); return json::object(); }
        if (cmd == "album_pick") return album_pick(q.value("text", ""));
        if (cmd == "album") return {{"ready", run("SELECT count(*) n FROM album WHERE used=0")[0]["n"]}, {"files", run("SELECT id, file, about FROM album WHERE used=0 ORDER BY id DESC")}};
        if (cmd == "album_drop") { run("DELETE FROM album WHERE file=?", {q.at("file")}); return json::object(); }
        if (cmd == "nudge") return nudge_task();
        if (cmd == "leave") return leave();
        if (cmd == "fresh") return {{"fresh", fresh(q.at("text"))}};
        if (cmd == "photo") return photo_task(q.value("text", ""));
        if (cmd == "photo_ready") return photo_ready(q.at("output"), q.value("text", ""));
        if (cmd == "share") return share_task(q.value("text", ""));
        if (cmd == "shared") return shared_task(q.at("found"), q.value("interest", ""), q.value("asked", false));
        if (cmd == "clear_chat") { run("DELETE FROM message"); feel("عادي"); return json::object(); }

        if (cmd == "learn") return learn_task();
        if (cmd == "learned") return learned(q.at("upto"), q.at("output"), q.at("said"));
        if (cmd == "memories") {
            json out = json::array();
            const string p = plain(q.value("search", ""));
            for (auto & r : run("SELECT * FROM memory WHERE status!='refused' ORDER BY status='ask' DESC, updated DESC, id DESC"))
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
            for (auto & k : {"absence", "initiative", "internet", "voice", "photos", "calls", "can_photo"}) if (q.contains(k)) set(k, q[k]);
            return {{"absence", setting("absence", "natural")}, {"initiative", setting("initiative", "some")}, {"internet", setting("internet", "on")}, {"voice", setting("voice", "on")},
                    {"photos", setting("photos", "on")}, {"calls", setting("calls", "on")}, {"can_photo", setting("can_photo", "on")}, {"mood", mood()["name"]}, {"taste", favourites(3)}};
        }
        if (cmd == "export")
            return {{"backup", {{"format", app_id}, {"version", 2}, {"made", now},
                                {"messages", run("SELECT id, mine, text, at, kind, note, reply_to, media, file, extra, edited, learned FROM message WHERE at<=? ORDER BY id", {now})},
                                {"memories", run("SELECT * FROM memory ORDER BY id")}, {"settings", run("SELECT * FROM setting")}, {"tastes", run("SELECT * FROM taste ORDER BY name")}}}};
        if (cmd == "import") {
            const json & b = q.at("backup");
            if (b.value("format", "") != app_id || b.value("version", 0) < 1 || b.value("version", 0) > 2) throw bad("unknown backup");
            run("BEGIN IMMEDIATE");
            try {
                for (auto t : {"message", "memory"}) run(string("DELETE FROM ") + t);
                run("DELETE FROM setting WHERE key<>'tune'"); // an old backup does not undo a newer update file
                for (auto & m : b.at("messages"))
                    run("INSERT INTO message(id,mine,text,at,kind,learned,note,reply_to,media,file,extra,edited) VALUES(?,?,?,?,?,?,?,?,?,?,?,?)",
                        {m.at("id"), m.at("mine"), m.at("text"), m.at("at"), m.at("kind"), m.at("learned"), m.at("note"), m.value("reply_to", json(nullptr)), m.value("media", json(nullptr)),
                         m.value("file", json(nullptr)), m.value("extra", json(nullptr)), m.value("edited", 0)});
                if (b.contains("tastes")) for (auto & t : b["tastes"]) run("INSERT INTO taste(name,score,used) VALUES(?,?,?) ON CONFLICT(name) DO UPDATE SET score=excluded.score, used=excluded.used", {t.at("name"), t.at("score"), t.at("used")});
                for (auto & m : b.at("memories"))
                    run("INSERT INTO memory(id,kind,subject,text,status,edited,created,updated,asked,replaces) VALUES(?,?,?,?,?,?,?,?,?,?)",
                        {m.at("id"), m.at("kind"), m.at("subject"), m.at("text"), m.at("status"), m.at("edited"), m.at("created"), m.at("updated"), m.at("asked"), m.at("replaces")});
                for (auto & s : b.at("settings")) if (s.at("key") != "tune") run("INSERT INTO setting VALUES(?,?)", {s.at("key"), s.at("value")});
                if (setting("tune", json::object()).empty()) for (auto & s : b["settings"]) if (s["key"] == "tune") try {
                    json t = json::parse(s.at("value").get<string>()); t["format"] = "character-update"; set_tune(t); // checked like a file
                } catch (const std::exception &) {}
                run("COMMIT");
            } catch (...) { run("ROLLBACK"); throw; }
            return {{"messages", b["messages"].size()}, {"memories", b["memories"].size()}};
        }
        if (cmd == "wipe") {
            for (auto t : {"message", "memory", "taste", "life", "album"}) run(string("DELETE FROM ") + t);
            run("DELETE FROM setting WHERE key<>'tune'"); // the update file is about her, not about him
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
