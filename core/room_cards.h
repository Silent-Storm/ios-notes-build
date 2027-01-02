#pragma once
// What he wrote freely about himself or about her, cut into small things that each have a name and an owner. The same rules stand in home/cards.go, and tests/cards.json holds both to one answer.
#include <string>
#include <vector>
#include <cstring>

namespace cards {
using std::string; using std::vector;
struct card { string key, value; };
struct cut_ { vector<card> cards; string rest; };

inline string fold(const string & s) { // only the letters that people write in two ways
    string o; for (size_t i = 0; i < s.size();) { auto is = [&](const char * x) { return s.compare(i, strlen(x), x) == 0; };
        if (is("أ") || is("إ") || is("آ")) { o += "ا"; i += 2; } else if (is("ى")) { o += "ي"; i += 2; } else if (is("ة")) { o += "ه"; i += 2; } else if ((unsigned char) s[i] == 0xD9 && i + 1 < s.size() && (unsigned char) s[i + 1] >= 0x8B && (unsigned char) s[i + 1] <= 0x92) i += 2; else o += s[i++]; }
    return o;
}
inline string strip(string s) { auto bad = [](char c) { return c == ' ' || c == '.' || c == '\t' || c == '\r' || c == '!' || c == ':'; }; while (!s.empty() && bad(s.back())) s.pop_back(); size_t a = 0; while (a < s.size() && bad(s[a])) ++a; return s.substr(a); }
inline bool starts(const string & s, const string & x) { return s.compare(0, x.size(), x) == 0; }
inline vector<string> split_words(const string & s) { vector<string> o; string w; for (char c : s + " ") if (c == ' ' || c == '\t') { if (!w.empty()) o.push_back(w); w.clear(); } else w += c; return o; }
inline string join(const vector<string> & w, size_t a) { string o; for (size_t i = a; i < w.size(); ++i) o += (o.empty() ? "" : " ") + w[i]; return o; }

struct kin { const char * key; vector<string> said; };
// The relatives and friends: key as the base, then how each side says it (folded).
inline const vector<kin> & kins() {
    static const vector<kin> v = {{"أبو", {"ابوي", "ابوه", "ابوها", "ابي"}}, {"إم", {"امي", "امه", "امها"}}, {"أخو", {"اخوي", "اخوه", "اخوها", "اخي"}}, {"أخت", {"اختي", "اخته", "اختها"}}, {"صاحبة", {"صاحبتي", "صاحبته", "صاحبتها", "صديقتي", "صديقته", "صديقتها"}},
        {"صاحب", {"صاحبي", "صاحبه", "صاحبها", "صديقي", "صديقه", "صديقها"}}, {"جد", {"جدي", "جده", "جدها", "سيدي", "سيده", "سيدها"}}, {"ست", {"ستي", "سته", "ستها", "جدتي", "جدته", "جدتها"}}, {"بنت", {"بنتي", "بنته", "بنتها"}}, {"ابن", {"ابني", "ابنه", "ابنها"}}};
    return v;
}
struct verb { const char * key; vector<string> said; bool many; };
inline const vector<verb> & verbs() {
    static const vector<verb> v = {{"اسم", {"اسمي", "اسمه", "اسمها"}, false}, {"عمر", {"عمري", "عمره", "عمرها"}, false}, {"شغل", {"بشتغل", "بيشتغل", "بتشتغل", "شغلي", "شغله", "شغلها"}, false}, {"مدينة", {"ساكن", "ساكنه", "عايش", "عايشه", "مدينتي", "مدينته", "مدينتها"}, false},
        {"دراسة", {"بدرس", "بيدرس", "بتدرس", "درست", "درس", "دراستي", "دراسته", "دراستها"}, false}, {"كره", {"بكره", "بيكره", "بتكره", "ما بحب", "ما بيحب", "ما بتحب"}, true}, {"حب", {"بحب", "بيحب", "بتحب"}, true}};
    return v;
}
// How a thing is called on her page. Of herself she reads in her own voice; of him, as of him.
inline string shown(const string & key, bool hers) {
    static const vector<vector<string>> t = {{"اسم", "اسمي", "اسمه"}, {"عمر", "عمري", "عمره"}, {"شغل", "شغلي", "شغله"}, {"مدينة", "ساكنة ب", "ساكن ب"}, {"دراسة", "دراستي", "دراسته"}, {"حب", "بحب", "بيحب"}, {"كره", "بكره", "بيكره"},
        {"أبو", "أبوي", "أبوه"}, {"إم", "إمي", "إمه"}, {"أخو", "أخوي", "أخوه"}, {"أخت", "أختي", "أخته"}, {"صاحبة", "صاحبتي", "صاحبته"}, {"صاحب", "صاحبي", "صاحبه"}, {"جد", "جدي", "جده"}, {"ست", "ستي", "سته"}, {"بنت", "بنتي", "بنته"}, {"ابن", "ابني", "ابنه"}};
    for (auto & r : t) if (r[0] == key) return r[hers ? 1 : 2];
    if (!hers) return key; auto w = split_words(key); if (w.empty()) return key; // his own code: «عصفورتها» is «عصفورتي» when she says it
    if (w[0].size() > 4 && w[0].compare(w[0].size() - 4, 4, "ها") == 0) w[0] = w[0].substr(0, w[0].size() - 4) + "ي";
    return join(w, 0);
}
inline string said(const card & c, bool hers) { const string k = shown(c.key, hers); return k + (c.key == "مدينة" ? "" : " ") + c.value; }

inline bool does(const string & w) { return w.size() >= 8 && (starts(w, "أ") || starts(w, "ت")); } // a verb of its own
inline string without_b(const string & v) { // «بمستودع» is a place, «بنّا» is not
    for (auto x : {"بال", "بم", "بش", "بسو", "بور", "بك", "بج", "بد"}) if (starts(v, x)) return v.substr(2); return v;
}
// One clause: its name and its value, or nothing when it is not clearly one of these.
inline bool one(const string & clause, card & c, bool & many) {
    const string s = strip(clause); auto w = split_words(s); if (w.empty()) return false; vector<string> f; for (auto & x : w) f.push_back(fold(x)); many = false; size_t a = 0;
    while (a + 1 < w.size() && (f[a] == "انا" || f[a] == "هو" || f[a] == "هي" || f[a] == "عندي" || f[a] == "عندها" || f[a] == "عنده")) { if (f[a].compare(0, 6, "عند") == 0) { bool rel = false; for (auto & k : kins()) for (auto & x : k.said) rel |= x == f[a + 1]; if (!rel) break; } ++a; }
    auto value = [&](size_t from) { while (from < w.size() && (f[from] == "اسمه" || f[from] == "اسمها" || f[from] == "هو" || f[from] == "هي")) ++from; return strip(join(w, from)); };
    const size_t colon = s.find(':'); if (colon != string::npos && colon > 0 && split_words(s.substr(0, colon)).size() <= 3) { c = {strip(s.substr(0, colon)), strip(s.substr(colon + 1))}; if (c.value.empty()) return false; string k = fold(c.key); for (auto & v : verbs()) for (auto & x : v.said) if (x == k) c.key = v.key; for (auto & v : kins()) for (auto & x : v.said) if (x == k) c.key = v.key; many = true; return true; }
    for (auto & k : kins()) for (auto & x : k.said) if (f[a] == x) { string v = value(a + 1); if (v.empty() || w.size() - a > 7) return false; c = {k.key, v}; return true; }
    for (auto & v : verbs()) for (auto & x : v.said) { const auto p = split_words(x); bool is = a + p.size() < w.size(); for (size_t i = 0; is && i < p.size(); ++i) is = f[a + i] == p[i]; if (!is) continue;
        size_t from = a + p.size(); string r = strip(join(w, from)); if (r.empty() || w.size() - from > 7) return false; const string key = v.key; if (v.many && does(w[from])) return false; // «بحب أفهم»: another's voice would have to change the verb, so it stays his sentence
        if (key == "مدينة") { if (starts(fold(w[from]), "في") && from + 1 < w.size()) r = strip(join(w, from + 1)); else if (starts(r, "ب") && starts(x, "ساكن")) r = r.substr(2); else if (starts(r, "ب") && starts(x, "عايش")) r = r.substr(2); else if (starts(x, "ساكن") || starts(x, "عايش")) return false; }
        if (key == "شغل") r = without_b(r); c = {key, r}; many = v.many; return true; }
    return false;
}
inline void add(vector<card> & all, const card & c) { for (auto & x : all) if (x.key == c.key) { if (x.value.find(c.value) == string::npos) x.value += "، " + c.value; return; } all.push_back(c); }
inline bool head_word(const string & w) { const string f = fold(w); for (auto & k : kins()) for (auto & x : k.said) if (x == f) return true; for (auto & v : verbs()) for (auto & x : v.said) if (split_words(x)[0] == f && f != "ما") return true; return false; }
// The whole of one line he wrote. What is not clearly a thing stays whole, in his words.
inline cut_ split(const string & line) {
    string t; for (char ch : line) t += ch == '\n' || ch == '\r' ? ' ' : ch; for (auto x : {"؛", ". ", "،", ","}) { string o; for (size_t i = 0; i < t.size();) if (t.compare(i, strlen(x), x) == 0) { o += x[0] == '.' ? "\x01" : "\x02"; i += strlen(x); } else o += t[i++]; t = o; }
    { // «أهلها: أبوها، إمها لان» is only a door to what follows
        const size_t c = t.find(':'); if (c != string::npos) { const string h = fold(strip(t.substr(0, c))); if (h == "اهلها" || h == "اهله" || h == "اهلي" || h == "العيله") t = t.substr(c + 1); } }
    vector<string> parts; string cur; bool joined = false; auto flush = [&] { const string s = strip(cur); if (!s.empty()) parts.push_back((joined ? "\x03" : "") + s); cur.clear(); joined = false; };
    { string word; auto put = [&] { if (word.empty()) return; if (starts(word, "و") && word.size() > 2 && head_word(word.substr(2))) { flush(); word = word.substr(2); joined = true; } cur += (cur.empty() ? "" : " ") + word; word.clear(); };
      for (char ch : t + " ") { if (ch == '\x01' || ch == '\x02') { put(); flush(); parts.push_back(string(1, ch)); } else if (ch == ' ') put(); else word += ch; } flush(); }
    cut_ o; string key; bool many = false; for (auto & p0 : parts) { const bool and_ = p0[0] == 3; const string p = and_ ? p0.substr(1) : p0; if (p == "\x01") { key.clear(); continue; } if (p == "\x02") continue; card c; bool m = false; if (one(p, c, m)) { add(o.cards, c); key = c.key; many = m; continue; }
        const auto w = split_words(p); bool kin_alone = w.size() == 1 && head_word(w[0]); if (kin_alone) continue;
        if (!key.empty() && many && w.size() <= 3 && !does(starts(w[0], "و") ? w[0].substr(2) : w[0])) { card x{key, starts(p, "و") && w[0].size() > 4 ? p.substr(2) : p}; add(o.cards, x); continue; }
        o.rest += string(o.rest.empty() ? "" : "، ") + (and_ ? "و" : "") + p; key.clear(); }
    return o;
}
}
