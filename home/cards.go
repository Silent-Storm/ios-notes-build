package main

import "strings"

// What he wrote freely about himself or about her, cut into small things that each have a name and an owner.
// The same rules stand in core/room_cards.h for the phone; tests/cards.json holds both to one answer.
type Fact struct {
	Key   string `json:"key"`
	Value string `json:"value"`
	From  string `json:"from,omitempty"` // the line it was cut from, when he corrected it by hand
}
type kin struct {
	key  string
	said []string
	many bool
}

var kins = []kin{
	{"أبو", []string{"ابوي", "ابوه", "ابوها", "ابي"}, false},
	{"إم", []string{"امي", "امه", "امها"}, false},
	{"أخو", []string{"اخوي", "اخوه", "اخوها", "اخي"}, false},
	{"أخت", []string{"اختي", "اخته", "اختها"}, false},
	{"صاحبة", []string{"صاحبتي", "صاحبته", "صاحبتها", "صديقتي", "صديقته", "صديقتها"}, false},
	{"صاحب", []string{"صاحبي", "صاحبه", "صاحبها", "صديقي", "صديقه", "صديقها"}, false},
	{"جد", []string{"جدي", "جده", "جدها", "سيدي", "سيده", "سيدها"}, false},
	{"ست", []string{"ستي", "سته", "ستها", "جدتي", "جدته", "جدتها"}, false},
	{"بنت", []string{"بنتي", "بنته", "بنتها"}, false},
	{"ابن", []string{"ابني", "ابنه", "ابنها"}, false},
}
var verbs = []kin{
	{"اسم", []string{"اسمي", "اسمه", "اسمها"}, false},
	{"عمر", []string{"عمري", "عمره", "عمرها"}, false},
	{"شغل", []string{"بشتغل", "بيشتغل", "بتشتغل", "شغلي", "شغله", "شغلها"}, false},
	{"مدينة", []string{"ساكن", "ساكنه", "عايش", "عايشه", "مدينتي", "مدينته", "مدينتها"}, false},
	{"دراسة", []string{"بدرس", "بيدرس", "بتدرس", "درست", "درس", "دراستي", "دراسته", "دراستها"}, false},
	{"كره", []string{"بكره", "بيكره", "بتكره", "ما بحب", "ما بيحب", "ما بتحب"}, true},
	{"حب", []string{"بحب", "بيحب", "بتحب"}, true},
}

// What a code is called where he sees it: of her, and of him.
var calledHers = map[string]string{"اسم": "اسمها", "عمر": "عمرها", "شغل": "شغلها", "مدينة": "مدينتها", "دراسة": "دراستها", "حب": "بتحب", "كره": "بتكره", "أبو": "أبوها", "إم": "إمها", "أخو": "أخوها", "أخت": "أختها", "صاحبة": "صاحبتها", "صاحب": "صاحبها", "جد": "جدها", "ست": "ستها", "بنت": "بنتها", "ابن": "ابنها"}
var calledHis = map[string]string{"اسم": "اسمه", "عمر": "عمره", "شغل": "شغله", "مدينة": "مدينته", "دراسة": "دراسته", "حب": "بيحب", "كره": "بيكره", "أبو": "أبوه", "إم": "إمه", "أخو": "أخوه", "أخت": "أخته", "صاحبة": "صاحبته", "صاحب": "صاحبه", "جد": "جده", "ست": "سته", "بنت": "بنته", "ابن": "ابنه"}

func called(key string, hers bool) string {
	m := calledHis
	if hers {
		m = calledHers
	}
	if x := m[key]; x != "" {
		return x
	}
	return key
}
func foldA(s string) string {
	o := []rune{}
	for _, c := range s {
		switch c {
		case 'أ', 'إ', 'آ':
			c = 'ا'
		case 'ى':
			c = 'ي'
		case 'ة':
			c = 'ه'
		}
		if c >= 0x64B && c <= 0x652 {
			continue
		}
		o = append(o, c)
	}
	return string(o)
}
func stripA(s string) string { return strings.Trim(s, " .\t\r!:") }
func in(l []string, s string) bool {
	for _, x := range l {
		if x == s {
			return true
		}
	}
	return false
}
func isKin(f string) bool {
	for _, k := range kins {
		if in(k.said, f) {
			return true
		}
	}
	return false
}
func headWord(w string) bool {
	f := foldA(w)
	if isKin(f) {
		return true
	}
	for _, v := range verbs {
		for _, x := range v.said {
			if h := strings.Fields(x)[0]; h == f && f != "ما" {
				return true
			}
		}
	}
	return false
}
func does(w string) bool { // a verb of its own: «بحب أفهم»
	return len(w) >= 8 && (strings.HasPrefix(w, "أ") || strings.HasPrefix(w, "ت"))
}
func withoutB(v string) string {
	for _, x := range []string{"بال", "بم", "بش", "بسو", "بور", "بك", "بج", "بد"} {
		if strings.HasPrefix(v, x) {
			return v[2:]
		}
	}
	return v
}
func oneFact(clause string) (Fact, bool, bool) {
	s := stripA(clause)
	w := strings.Fields(s)
	no := Fact{}
	if len(w) == 0 {
		return no, false, false
	}
	f := []string{}
	for _, x := range w {
		f = append(f, foldA(x))
	}
	a := 0
	for a+1 < len(w) && in([]string{"انا", "هو", "هي", "عندي", "عندها", "عنده"}, f[a]) {
		if strings.HasPrefix(f[a], "عند") && !isKin(f[a+1]) {
			break
		}
		a++
	}
	if c := strings.Index(s, ":"); c > 0 && len(strings.Fields(s[:c])) <= 3 {
		x := Fact{Key: stripA(s[:c]), Value: stripA(s[c+1:])}
		if x.Value == "" {
			return no, false, false
		}
		k := foldA(x.Key)
		for _, v := range append(append([]kin{}, verbs...), kins...) {
			if in(v.said, k) {
				x.Key = v.key
			}
		}
		return x, true, true
	}
	for _, k := range kins {
		if in(k.said, f[a]) {
			n := a + 1
			for n < len(w) && in([]string{"اسمه", "اسمها", "هو", "هي"}, f[n]) {
				n++
			}
			v := stripA(strings.Join(w[n:], " "))
			if v == "" || len(w)-a > 7 {
				return no, false, false
			}
			return Fact{Key: k.key, Value: v}, false, true
		}
	}
	for _, v := range verbs {
		for _, x := range v.said {
			p := strings.Fields(x)
			is := a+len(p) < len(w)
			for i := 0; is && i < len(p); i++ {
				is = f[a+i] == p[i]
			}
			if !is {
				continue
			}
			n := a + len(p)
			r := stripA(strings.Join(w[n:], " "))
			if r == "" || len(w)-n > 7 {
				return no, false, false
			}
			if v.many && does(w[n]) {
				return no, false, false
			}
			if v.key == "مدينة" {
				lives := strings.HasPrefix(x, "ساكن") || strings.HasPrefix(x, "عايش")
				if strings.HasPrefix(foldA(w[n]), "في") && n+1 < len(w) {
					r = stripA(strings.Join(w[n+1:], " "))
				} else if lives && strings.HasPrefix(r, "ب") {
					r = r[2:]
				} else if lives {
					return no, false, false
				}
			}
			if v.key == "شغل" {
				r = withoutB(r)
			}
			return Fact{Key: v.key, Value: r}, v.many, true
		}
	}
	return no, false, false
}
func addFact(all []Fact, c Fact) []Fact {
	for i := range all {
		if all[i].Key == c.Key {
			if !strings.Contains(all[i].Value, c.Value) {
				all[i].Value += "، " + c.Value
			}
			return all
		}
	}
	return append(all, c)
}

// One line he wrote: the things in it, and what is not clearly a thing, whole and in his words.
func splitLine(line string) ([]Fact, string) {
	t := strings.NewReplacer("\n", " ", "\r", " ", "؛", "\x01", ". ", "\x01", "،", "\x02", ",", "\x02").Replace(line)
	t = strings.ReplaceAll(t, "\x01", "\x02\x01\x02")
	if c := strings.Index(t, ":"); c > 0 {
		if in([]string{"اهلها", "اهله", "اهلي", "العيله"}, foldA(stripA(t[:c]))) {
			t = t[c+1:]
		}
	}
	type part struct {
		s   string
		and bool
	}
	parts := []part{}
	for _, seg := range strings.Split(t, "\x02") {
		if seg == "\x01" {
			parts = append(parts, part{s: seg})
			continue
		}
		cur, and := []string{}, false
		flush := func() {
			if s := stripA(strings.Join(cur, " ")); s != "" {
				parts = append(parts, part{s, and})
			}
			cur, and = nil, false
		}
		for _, w := range strings.Fields(seg) {
			if strings.HasPrefix(w, "و") && len(w) > 2 && headWord(w[2:]) {
				flush()
				w, and = w[2:], true
			}
			cur = append(cur, w)
		}
		flush()
	}
	all, rest, key, many := []Fact{}, []string{}, "", false
	for _, p := range parts {
		if p.s == "\x01" {
			key = ""
			continue
		}
		if c, m, ok := oneFact(p.s); ok {
			all = addFact(all, c)
			key, many = c.Key, m
			continue
		}
		w := strings.Fields(p.s)
		if len(w) == 1 && headWord(w[0]) {
			continue
		}
		if key != "" && many && len(w) <= 3 && !does(strings.TrimPrefix(w[0], "و")) {
			v := p.s
			if strings.HasPrefix(v, "و") && len(w[0]) > 4 {
				v = v[2:]
			}
			all = addFact(all, Fact{Key: key, Value: v})
			continue
		}
		v := p.s
		if p.and {
			v = "و" + v
		}
		rest = append(rest, v)
		key = ""
	}
	return all, strings.Join(rest, "، ")
}

// Everything known of one of them: what he named by hand first, then what stands in his lines and was not corrected.
func (h *Half) all() ([]Fact, []string) {
	o, rest := []Fact{}, []string{}
	mine, done := map[string]bool{}, map[string]bool{}
	for _, c := range h.Cards {
		if c.From != "" {
			done[c.From] = true
		}
		mine[c.Key] = true
		if c.Value != "" {
			o = append(o, c)
		}
	}
	for _, l := range h.Lines {
		if done[l] {
			continue
		}
		c, r := splitLine(l)
		for _, x := range c {
			if !mine[x.Key] {
				o = addFact(o, x)
			}
		}
		if r != "" {
			rest = append(rest, r)
		}
	}
	return o, rest
}
