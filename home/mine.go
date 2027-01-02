package main

import (
	"fmt"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"time"
)

// His words instead of theirs, in every book at once; the talks he marked; and what must not leave the house with the training.
type Swap struct {
	From string `json:"from"`
	To   string `json:"to"`
	Hers bool   `json:"hers"` // only in what she says
}

// A whole word, also after و ل ب ف, never a part of another.
func wordRx(w string) *regexp.Regexp {
	return regexp.MustCompile(`(^|[^\p{L}\p{M}\p{N}])([ولبف]?)(` + regexp.QuoteMeta(w) + `)($|[^\p{L}\p{M}\p{N}])`)
}
func swapLine(l string, rx *regexp.Regexp, to string) (string, int) {
	n := 0
	for from := 0; from <= len(l); { // one after another: two of them may share the space between
		m := rx.FindStringSubmatchIndex(l[from:])
		if m == nil {
			break
		}
		a, b := from+m[6], from+m[7]
		l = l[:a] + to + l[b:]
		n++
		from = a + len(to)
	}
	return l, n
}
func isHers(l string) bool {
	m := speaker.FindStringSubmatch(l)
	return (m != nil && m[1] == "هي") || strings.HasPrefix(strings.TrimSpace(l), who.Name+":")
}
func (s Swap) in(text string, skip map[int]bool) (string, int, []int) {
	rx, n, at := wordRx(s.From), 0, []int{}
	ls := strings.Split(text, "\n")
	for i, l := range ls {
		t := strings.TrimSpace(l)
		if t == "" || skip[i+1] || (s.Hers && !isHers(l)) || (strings.HasPrefix(t, "#") && !strings.Contains(t, "«")) {
			continue
		}
		x, k := swapLine(l, rx, s.To)
		if k > 0 {
			ls[i] = x
			n += k
			at = append(at, i+1)
		}
	}
	return strings.Join(ls, "\n"), n, at
}
func swapAll(text string) string {
	for _, s := range st.Swaps {
		text, _, _ = s.in(text, nil)
	}
	return text
}
func keepBooks(why string) (string, error) {
	d := path("نسخ احتياطية", "كتب "+why+" "+time.Now().Format("2006-01-02 15-04-05"))
	for _, b := range bookList() {
		t, err := os.ReadFile(b.file())
		if err != nil {
			continue
		}
		if err := writeSafe(filepath.Join(d, b.ID+".txt"), t); err != nil {
			return "", say("ما في مساحة لنسخة من الكتب، فما بدّلت إشي.")
		}
	}
	return d, nil
}

// What he does not want anybody to read: his name and the names he listed. His own name becomes a place that the training fills with invented ones.
func hisNames() []string {
	o := []string{}
	n := nerveForPhone().His.Name
	for _, x := range append([]string{n, st.Profile["his_name"]}, st.Names...) {
		if x = strings.TrimSpace(x); len([]rune(x)) > 1 {
			o = append(o, x)
		}
	}
	sort.Slice(o, func(i, j int) bool { return len(o[i]) > len(o[j]) })
	return o
}

const nameHere = "{اسمه}"

var numbers = regexp.MustCompile(`(?:\+?\d[\d\- ]{7,}\d)`)
var mails = regexp.MustCompile(`[\w.\-]+@[\w\-]+\.\w+`)
var places = regexp.MustCompile(`(شارع|حارة|عمارة|بناية|دوار|رقم البيت)\s+\S+`)

func outside(text string) []M { // lines worth a look before they travel
	o := []M{}
	add := func(i int, l, why string) {
		if len(o) < 40 {
			o = append(o, M{"line": i, "text": strings.TrimSpace(l), "why": why})
		}
	}
	for i, l := range strings.Split(text, "\n") {
		switch {
		case numbers.MatchString(l):
			add(i+1, l, "رقم طويل")
		case mails.MatchString(l):
			add(i+1, l, "إيميل")
		case places.MatchString(l):
			add(i+1, l, "عنوان")
		default:
			for _, n := range st.Hide {
				if n = strings.TrimSpace(n); len([]rune(n)) > 1 && wordRx(n).MatchString(l) {
					add(i+1, l, "«"+n+"»")
					break
				}
			}
		}
	}
	return o
}

func talkKey(c []line) string {
	k := ""
	for _, l := range c {
		if l.who != "#" {
			k += l.who + plain(l.text) + "|"
		}
	}
	if r := []rune(k); len(r) > 300 {
		k = string(r[:300])
	}
	return k
}

func init() {
	acts["swap"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if i, ok := q["drop"].(float64); ok {
			if k := int(i); k >= 0 && k < len(st.Swaps) {
				st.Swaps = append(st.Swaps[:k], st.Swaps[k+1:]...)
				save()
			}
			return M{"swaps": st.Swaps}, nil
		}
		s := Swap{From: strings.TrimSpace(str(q, "from")), To: strings.TrimSpace(str(q, "to")), Hers: yes(q, "hers")}
		if s.From == "" || (s.To == "" && !yes(q, "look")) || s.From == s.To {
			return nil, say("اكتب الكلمة واللي بدالها.")
		}
		skip := map[string]map[int]bool{}
		for _, x := range list(q, "skip") {
			id, n, _ := strings.Cut(x, ":")
			k, _ := strconv.Atoi(n)
			if skip[id] == nil {
				skip[id] = map[int]bool{}
			}
			skip[id][k] = true
		}
		hits, total, in := []M{}, 0, 0
		type change struct {
			b *Book
			t string
		}
		todo := []change{}
		for _, b := range bookList() {
			t, err := os.ReadFile(b.file())
			if err != nil {
				continue
			}
			x, n, at := s.in(string(t), skip[b.ID])
			if n == 0 {
				continue
			}
			total += n
			in++
			todo = append(todo, change{b, x})
			ls := strings.Split(string(t), "\n")
			for _, i := range at {
				if len(hits) < 300 {
					hits = append(hits, M{"id": b.ID, "book": b.Name, "line": i, "text": strings.TrimSpace(ls[i-1])})
				}
			}
		}
		if yes(q, "look") {
			return M{"hits": hits, "count": total, "books": in}, nil
		}
		if total > 0 {
			d, err := keepBooks("قبل التبديل")
			if err != nil {
				return nil, err
			}
			st.SwapBack = d
			for _, c := range todo {
				if err := writeSafe(c.b.file(), []byte(c.t)); err != nil {
					return nil, say("كتاب «" + c.b.Name + "» ما انحفظ. سكّره إذا مفتوح بـWord، وكمّل.")
				}
				c.b.count(c.t)
			}
		}
		if yes(q, "always") {
			n := []Swap{}
			for _, x := range st.Swaps {
				if x.From != s.From {
					n = append(n, x)
				}
			}
			st.Swaps = append(n, s)
		}
		save()
		return M{"count": total, "books": in, "swaps": st.Swaps}, nil
	}
	acts["swap_back"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if st.SwapBack == "" {
			return nil, say("ما في تبديل يرجع.")
		}
		n := 0
		for _, b := range bookList() {
			if t, err := os.ReadFile(filepath.Join(st.SwapBack, b.ID+".txt")); err == nil {
				if writeSafe(b.file(), t) == nil {
					b.count(string(t))
					n++
				}
			}
		}
		st.SwapBack = ""
		save()
		return M{"books": n}, nil
	}
	acts["star"] = func(q M, r *http.Request) (any, error) { // a talk he wants her to hold on to: it is read twice
		mu.Lock()
		defer mu.Unlock()
		p := parse(str(q, "talk"))
		if len(p) == 0 {
			return nil, say("المحادثة فاضية.")
		}
		k := talkKey(p[0])
		if st.Stars == nil {
			st.Stars = map[string]int{}
		}
		if st.Stars[k] > 0 {
			delete(st.Stars, k)
		} else {
			st.Stars[k] = 2
		}
		save()
		return M{"on": st.Stars[k] > 0}, nil
	}
	acts["starred"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		o := []bool{}
		for _, c := range parse(str(q, "text")) {
			o = append(o, st.Stars[talkKey(c)] > 0)
		}
		return M{"on": o}, nil
	}
	acts["names"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if _, ok := q["names"]; ok {
			st.Names, st.Hide = list(q, "names"), list(q, "hide")
			save()
		}
		return M{"names": st.Names, "hide": st.Hide, "his": hisNames()}, nil
	}
	acts["made"] = func(q M, r *http.Request) (any, error) { // what the maker finished: one of his books, kept under the same number
		mu.Lock()
		defer mu.Unlock()
		id, t := "m"+regexp.MustCompile(`[^\w]`).ReplaceAllString(str(q, "maker"), ""), swapAll(str(q, "text"))
		if yes(q, "add") { // into the one book, only the talks that are not in it
			b, n, err := intoOne(t)
			if err != nil {
				return nil, err
			}
			return M{"book": b, "added": n}, nil
		}
		b := st.Books[id]
		if b == nil || b.Moved {
			return M{}, nil
		} else {
			if b.Ready {
				return nil, say("هالكتاب صادر. رجّعه «مش جاهز» إذا بدك تزيد عليه.")
			}
			if b.Made != "" {
				if now, err := os.ReadFile(b.file()); err == nil && fmt.Sprint(len(now)) != b.Made {
					return M{"book": b, "kept": true}, nil // he changed it here by hand since: his hand wins
				}
			}
			old := b.file()
			if n := cleanName(str(q, "title")); n != "" {
				b.Name = n
			}
			if b.file() != old {
				os.Rename(old, b.file())
			}
			if err := writeSafe(b.file(), []byte(t)); err != nil {
				return nil, say("ما انحفظ الكتاب.")
			}
			b.count(t)
		}
		b.Made = fmt.Sprint(len(t))
		save()
		return M{"book": b}, nil
	}
}

func list(q M, k string) []string {
	o := []string{}
	l, _ := q[k].([]any)
	for _, x := range l {
		if s, ok := x.(string); ok && strings.TrimSpace(s) != "" {
			o = append(o, strings.TrimSpace(s))
		}
	}
	return o
}
