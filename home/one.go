package main

import (
	"fmt"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strings"
	"time"
)

// One book, with codes in it instead of his things and hers. What stands behind a code is never written in the book.
var codeRx = regexp.MustCompile(`\{([^{}\n]{1,40})\}`)

func codesIn(text string) []string {
	o, had := []string{}, map[string]bool{nameHere: true}
	for _, m := range codeRx.FindAllString(text, -1) {
		if !had[m] {
			had[m] = true
			o = append(o, m)
		}
	}
	return o
}

var firstCodes = []string{"اسمه", "عمره", "شغله", "مدينته", "اسمها", "عمرها", "شغلها", "مدينتها", "أبوها", "إمها", "أخوها", "أختها", "صاحبتها", "بتحب", "بتكره"}

func codesView() []M {
	n := nerveForPhone()
	o, had := []M{}, map[string]bool{}
	add := func(name string, hers bool) {
		name = stripA(strings.Trim(name, "{}"))
		if name != "" && !had[name] {
			had[name] = true
			o = append(o, M{"name": name, "hers": hers})
		}
	}
	for _, x := range firstCodes {
		add(x, !strings.HasSuffix(x, "ه"))
	}
	for i, h := range []*Half{&n.Hers, &n.His} {
		c, _ := h.all()
		for _, x := range c {
			add(called(x.Key, i == 0), i == 0)
		}
	}
	for _, x := range st.CodeIdeas {
		add(x, true)
	}
	return o
}
func strangeCodes(text string) []M {
	o := []M{}
	if !strings.Contains(text, "{") {
		return o
	}
	known := map[string]bool{}
	for _, c := range codesView() {
		known[c["name"].(string)] = true
	}
	for i, l := range strings.Split(text, "\n") {
		for _, m := range codeRx.FindAllStringSubmatch(l, -1) {
			if !known[strings.TrimSpace(m[1])] {
				o = append(o, M{"line": i + 1, "text": "الكود {" + m[1] + "} مش معروف. ضيفه من «كود جديد»، أو صلّح اسمه."})
			}
		}
	}
	return o
}

// How his lines are understood: each with the name it goes by.
func factsView(h *Half, hers bool) M {
	c, rest := h.all()
	own := map[string]bool{}
	for _, x := range h.Cards {
		own[x.Key] = true
	}
	f, have := []M{}, map[string]bool{}
	for _, x := range c {
		have[x.Key] = true
		f = append(f, M{"key": x.Key, "name": called(x.Key, hers), "value": x.Value, "own": own[x.Key]})
	}
	empty := []M{}
	for _, k := range []string{"شغل", "دراسة", "حب", "كره", "أبو", "إم", "أخو", "أخت", "صاحبة"} {
		if !hers && k == "صاحبة" {
			k = "صاحب"
		}
		if !have[k] {
			empty = append(empty, M{"key": k, "name": called(k, hers)})
		}
	}
	return M{"facts": f, "rest": rest, "empty": empty}
}
func cleanFacts(l []Fact) []Fact {
	o, at := []Fact{}, map[string]int{}
	for _, x := range l {
		x.Key, x.Value = stripA(strings.Trim(strings.ReplaceAll(x.Key, "\n", " "), "{}")), stripA(strings.NewReplacer("\n", "، ", ",", "،").Replace(x.Value))
		for _, k := range append(append([]kin{}, verbs...), kins...) { // «اسمها» and «اسم» are one thing
			if called(k.key, true) == x.Key || called(k.key, false) == x.Key {
				x.Key = k.key
			}
		}
		if x.Key == "" {
			continue
		}
		if i, ok := at[x.Key]; ok {
			o[i] = x
			continue
		}
		at[x.Key] = len(o)
		o = append(o, x)
	}
	return o
}

func theOne() *Book {
	if b := st.Books[st.One]; b != nil {
		return b
	}
	b := newBook("الكتاب", "")
	st.One = b.ID
	save()
	return b
}
func rawTalk(ls []string) string { // the same talk whatever its heading says
	o := []string{}
	for _, l := range ls {
		if l = strings.TrimSpace(l); l != "" && l[0] != '#' {
			o = append(o, plain(l))
		}
	}
	return strings.Join(o, "|")
}
func blocks(t string) []string {
	return regexp.MustCompile(`\n\s*\n`).Split(strings.TrimSpace(strings.ReplaceAll(t, "\r", "")), -1)
}
func intoOne(t string) (*Book, int, error) {
	b := theOne()
	old, err := os.ReadFile(b.file())
	if err != nil && !os.IsNotExist(err) {
		return nil, 0, say("الكتاب ما انفتح. سكّره إذا مفتوح بـWord.")
	}
	had := map[string]bool{}
	for _, x := range blocks(string(old)) {
		had[rawTalk(strings.Split(x, "\n"))] = true
	}
	o, n := strings.TrimSpace(string(old)), 0
	for _, x := range blocks(t) {
		k := rawTalk(strings.Split(x, "\n"))
		if k == "" || had[k] {
			continue
		}
		had[k] = true
		o += "\n\n" + strings.TrimSpace(x)
		n++
	}
	if n == 0 {
		return b, 0, nil
	}
	o = strings.TrimSpace(o) + "\n"
	if err := writeSafe(b.file(), []byte(o)); err != nil {
		return nil, 0, say("ما انحفظ. تأكد إن في مساحة وإن الملف مش مفتوح بـWord.")
	}
	b.At = time.Now().Unix()
	b.count(o)
	save()
	return b, n, nil
}

// Lines of hers that say nearly the same thing: she would learn that one sentence and bring it back.
func alike(text string) []M {
	type l_ struct {
		t    string
		at   int
		w    map[string]bool
		seen bool
	}
	ls, by := []*l_{}, map[string][]int{}
	for _, c := range parse(text) {
		for _, l := range c {
			if l.who != "she" {
				continue
			}
			w := map[string]bool{}
			for _, x := range strings.Fields(plain(regexp.MustCompile(`\([^)]*\)`).ReplaceAllString(l.text, " "))) {
				w[x] = true
			}
			if len(w) < 3 {
				continue
			}
			for x := range w {
				by[x] = append(by[x], len(ls))
			}
			ls = append(ls, &l_{t: l.text, at: l.at, w: w})
		}
	}
	o := []M{}
	for i, a := range ls {
		if a.seen {
			continue
		}
		n := map[int]int{}
		for x := range a.w {
			for _, j := range by[x] {
				if j > i {
					n[j]++
				}
			}
		}
		g := []M{}
		for j, k := range n {
			if b := ls[j]; !b.seen && float64(k)/float64(len(a.w)+len(b.w)-k) >= 0.7 {
				b.seen = true
				g = append(g, M{"line": b.at, "text": b.t})
			}
		}
		if len(g) > 0 {
			sort.Slice(g, func(x, y int) bool { return g[x]["line"].(int) < g[y]["line"].(int) })
			o = append(o, M{"list": append([]M{{"line": a.at, "text": a.t}}, g...)})
		}
	}
	sort.SliceStable(o, func(i, j int) bool { return len(o[i]["list"].([]M)) > len(o[j]["list"].([]M)) })
	if len(o) > 60 {
		o = o[:60]
	}
	return o
}

// The words of his own talk. The list is a file he can read; a word outside it is only coloured.
var notOurs = map[string]string{"اخويا": "أخوي", "ابويا": "أبوي", "عايز": "بدي", "عايزه": "بدي", "عاوز": "بدي", "عاوزه": "بدي", "دلوقتي": "هسا", "ازيك": "كيفك", "ازاي": "كيف", "كده": "هيك", "كدا": "هيك", "ليه": "ليش", "فين": "وين", "ايه": "شو", "اوي": "كتير", "بتاع": "تبع", "بتاعي": "تبعي", "بتاعك": "تبعك", "بتاعتي": "تبعتي", "النهارده": "اليوم", "امبارح": "مبارح", "ابغي": "بدي", "وايد": "كتير", "شنو": "شو", "شلونك": "كيفك", "زين": "منيح", "منشان": "عشان", "هلق": "هسا", "سوف": "رح", "لماذا": "ليش", "ماذا": "شو", "الان": "هسا", "اريد": "بدي", "جدا": "كتير", "ايضا": "كمان", "لكن": "بس", "حسنا": "ماشي"}

func dialectFile() string { return path("كتاب اللهجة.txt") }
func beginless(w string) []string { // the word, and the word without what sticks to its beginning
	w = plain(w)
	o := []string{w}
	for _, p := range []string{"وال", "بال", "عال", "هال", "فال", "لل", "ال", "و", "ف", "ب", "ل", "ع", "ه"} {
		if x, ok := strings.CutPrefix(w, p); ok && len([]rune(x)) > 2 {
			o = append(o, x)
		}
	}
	return o
}

var anyWord = regexp.MustCompile(`[\p{L}\p{M}]+`)

func talkWords(text string, f func(w string, at int)) {
	for _, c := range parse(text) {
		for _, l := range c {
			if l.who != "she" && l.who != "he" {
				continue
			}
			t := regexp.MustCompile(`\([^)]*\)`).ReplaceAllString(codeRx.ReplaceAllString(l.text, " "), " ")
			for _, w := range anyWord.FindAllString(t, -1) {
				if r := []rune(plain(w)); len(r) > 1 && r[0] >= 0x600 && r[0] < 0x700 {
					f(w, l.at)
				}
			}
		}
	}
}
func ourWords() map[string]bool {
	m := map[string]bool{}
	b, _ := os.ReadFile(dialectFile())
	for _, w := range strings.Fields(string(b)) {
		for _, x := range beginless(w) {
			m[x] = true
		}
	}
	return m
}

type design struct {
	at int64
	v  M
}

func designFolder(q M) (string, error) {
	n := str(q, "name")
	if n == "" || n != filepath.Base(n) || strings.HasPrefix(n, ".") {
		return "", say("ما لقيت هالتصميم.")
	}
	d := path("المصمم", n)
	if i, err := os.Stat(d); err != nil || !i.IsDir() {
		return "", say("مجلد هالتصميم مش بمكانه.")
	}
	return d, nil
}

func init() {
	acts["one"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		return theOne(), nil
	}
	acts["one_move"] = func(q M, r *http.Request) (any, error) { // an old book's talks go in; its file stays where he can find it
		mu.Lock()
		defer mu.Unlock()
		b := st.Books[str(q, "id")]
		if b == nil || b.ID == st.One {
			return nil, say("ما لقيت هالكتاب.")
		}
		t, err := os.ReadFile(b.file())
		if err != nil {
			return nil, say("ملف الكتاب مش بمكانه.")
		}
		_, n, err := intoOne(string(t))
		if err != nil {
			return nil, err
		}
		old := b.file()
		was := b.Ready
		b.Ready, b.Moved = false, true
		if b.file() != old {
			os.MkdirAll(filepath.Dir(b.file()), 0o755)
			if os.Rename(old, b.file()) != nil {
				b.Ready = was
			}
		}
		save()
		return M{"added": n}, nil
	}
	acts["one_alike"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		t, _ := os.ReadFile(theOne().file())
		return M{"groups": alike(string(t))}, nil
	}
	acts["code"] = func(q M, r *http.Request) (any, error) { // a code of his own, for the book; its value is written in her nerves
		mu.Lock()
		defer mu.Unlock()
		n := stripA(strings.Trim(str(q, "name"), "{}"))
		if n == "" {
			return nil, say("اكتب اسم الكود، مثل: عصفورتها.")
		}
		if v := strings.TrimSpace(str(q, "value")); v != "" {
			x := *nerveForPhone()
			h := &x.Hers
			if yes(q, "his") {
				h = &x.His
			}
			h.Cards = cleanFacts(append(append([]Fact{}, h.Cards...), Fact{Key: n, Value: v}))
			keepNerve(&x)
		} else {
			st.CodeIdeas = append(st.CodeIdeas, n)
			save()
		}
		return M{"codes": codesView()}, nil
	}
	acts["dialect"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if t, ok := q["text"].(string); ok {
			if err := writeSafe(dialectFile(), []byte(t)); err != nil {
				return nil, say("ما انحفظ.")
			}
		}
		if w := strings.TrimSpace(str(q, "word")); w != "" {
			b, _ := os.ReadFile(dialectFile())
			if err := writeSafe(dialectFile(), []byte(strings.TrimSpace(string(b))+"\n"+w+"\n")); err != nil {
				return nil, say("ما انحفظ.")
			}
		}
		if v, ok := q["on"].(bool); ok {
			st.Dialect = v
			save()
		}
		if yes(q, "gather") { // from everything he wrote; the strange ones stay out until he says
			have, had := ourWords(), map[string]string{}
			for _, b := range bookList() {
				t, _ := os.ReadFile(b.file())
				talkWords(string(t), func(w string, _ int) {
					p := plain(w)
					if notOurs[p] == "" && !have[p] && had[p] == "" {
						had[p] = w
					}
				})
			}
			l := []string{}
			for _, w := range had {
				l = append(l, w)
			}
			sort.Strings(l)
			b, _ := os.ReadFile(dialectFile())
			if err := writeSafe(dialectFile(), []byte(strings.TrimSpace(strings.TrimSpace(string(b))+"\n"+strings.Join(l, "\n"))+"\n")); err != nil {
				return nil, say("ما انحفظ.")
			}
			st.Dialect = true
			save()
		}
		b, _ := os.ReadFile(dialectFile())
		odd, seen := []M{}, map[string]int{}
		for _, k := range bookList() {
			if k.Moved {
				continue
			}
			t, _ := os.ReadFile(k.file())
			talkWords(string(t), func(w string, _ int) {
				if p := plain(w); notOurs[p] != "" {
					seen[w]++
				}
			})
		}
		for w, n := range seen {
			odd = append(odd, M{"word": w, "ours": notOurs[plain(w)], "count": n})
		}
		sort.Slice(odd, func(i, j int) bool { return odd[i]["count"].(int) > odd[j]["count"].(int) })
		return M{"text": string(b), "on": st.Dialect, "odd": odd}, nil
	}
	acts["dialect_see"] = func(q M, r *http.Request) (any, error) { // which words of these lines are not in the list
		mu.Lock()
		defer mu.Unlock()
		o := map[string]string{}
		if !st.Dialect {
			return M{"out": o}, nil
		}
		m := ourWords()
		talkWords(str(q, "text"), func(w string, _ int) {
			p := plain(w)
			if x := notOurs[p]; x != "" && !m[p] {
				o[w] = x
				return
			}
			for _, x := range beginless(w) {
				if m[x] {
					return
				}
			}
			o[w] = ""
		})
		return M{"out": o}, nil
	}
	acts["designs"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		l, _ := os.ReadDir(path("المصمم"))
		all := []design{}
		for _, e := range l {
			if !e.IsDir() {
				continue
			}
			m := M{"name": e.Name(), "thumb": "", "about": ""}
			fs, _ := os.ReadDir(path("المصمم", e.Name()))
			for _, f := range fs {
				if x := strings.ToLower(filepath.Ext(f.Name())); m["thumb"] == "" && (x == ".jpg" || x == ".png" || x == ".jpeg") {
					m["thumb"] = f.Name()
				}
			}
			if b, err := os.ReadFile(path("المصمم", e.Name(), "وصف.txt")); err == nil {
				m["about"] = string(b)
			}
			at := int64(0)
			if i, err := e.Info(); err == nil {
				at = i.ModTime().Unix()
			}
			m["at"] = at
			all = append(all, design{at, m})
		}
		sort.SliceStable(all, func(i, j int) bool { return all[i].at > all[j].at })
		o := []M{}
		for _, x := range all {
			o = append(o, x.v)
		}
		return M{"list": o}, nil
	}
	acts["design_open"] = func(q M, r *http.Request) (any, error) {
		d, err := designFolder(q)
		if err != nil {
			return nil, err
		}
		if os.Getenv("HOME_TOKEN") == "" {
			openFolder(d)
		}
		return nil, nil
	}
	acts["design_prompt"] = func(q M, r *http.Request) (any, error) {
		d, err := designFolder(q)
		if err != nil {
			return nil, err
		}
		a, _ := os.ReadFile(filepath.Join(d, "برومبت ChatGPT.txt"))
		b, _ := os.ReadFile(filepath.Join(d, "برومبت Gemini.txt"))
		return M{"gpt": string(a), "gemini": string(b)}, nil
	}
	acts["design_drop"] = func(q M, r *http.Request) (any, error) { // put aside, never erased
		mu.Lock()
		defer mu.Unlock()
		d, err := designFolder(q)
		if err != nil {
			return nil, err
		}
		os.MkdirAll(path("نسخ احتياطية", "تصاميم محذوفة"), 0o755)
		if os.Rename(d, path("نسخ احتياطية", "تصاميم محذوفة", fmt.Sprintf("%s (%s)", filepath.Base(d), time.Now().Format("0102-150405")))) != nil {
			return nil, say("ما انحذف. سكّر المجلد إذا مفتوح وجرّب.")
		}
		for _, w := range st.Wishes {
			if w.Folder == filepath.Base(d) {
				w.Folder = ""
			}
		}
		save()
		return nil, nil
	}
}
