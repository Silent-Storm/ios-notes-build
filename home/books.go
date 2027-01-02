package main

import (
	"archive/zip"
	"bytes"
	"fmt"
	"html"
	"io"
	"net/http"
	"os"
	"regexp"
	"sort"
	"strconv"
	"strings"
	"time"
)

type Book struct {
	ID    string `json:"id"`
	Num   int    `json:"num"`
	Name  string `json:"name"`
	Ready bool   `json:"ready"`
	At    int64  `json:"at"`
	Talks int    `json:"talks"`
	Lines int    `json:"lines"`
	Kinds M      `json:"kinds"`
	Moved bool   `json:"moved,omitempty"` // its talks went into the one book; the file itself stays
	Made  string `json:"made,omitempty"`  // by the maker: how long it was when it came
}

func (b *Book) file() string {
	n := fmt.Sprintf("كتاب %d - %s.txt", b.Num, b.Name)
	if b.Ready {
		return path("كتب "+who.Name, n)
	}
	return path("كتب "+who.Name, "مش جاهز", n)
}
func bookList() []*Book {
	o := []*Book{}
	for _, b := range st.Books {
		o = append(o, b)
	}
	return newest(o, func(a, b *Book) bool { return a.Num < b.Num })
}

type line struct {
	who  string // "he", "she", "#", "" when nobody is named
	text string
	at   int
}

var speaker = regexp.MustCompile(`^\s*(هو|هي|أنا|انا)\s*[:：]\s*(.*)$`)

func parse(text string) [][]line {
	var all [][]line
	var cur []line
	for i, l := range strings.Split(strings.ReplaceAll(text, "\r", ""), "\n") {
		l = strings.TrimSpace(strings.Trim(l, "\ufeff\u200e\u200f\u202a\u202b\u202c"))
		if l == "" {
			if len(cur) > 0 {
				all = append(all, cur)
				cur = nil
			}
			continue
		}
		x := line{text: l, at: i + 1}
		if m := speaker.FindStringSubmatch(l); m != nil {
			x.who, x.text = "she", strings.TrimSpace(m[2])
			if m[1] != "هي" {
				x.who = "he"
			}
		} else if strings.HasPrefix(l, who.Name+":") {
			x.who, x.text = "she", strings.TrimSpace(strings.TrimPrefix(l, who.Name+":"))
		} else if l[0] == '#' {
			x.who, x.text = "#", strings.TrimSpace(strings.TrimLeft(l, "# "))
		}
		if x.text != "" || x.who == "#" {
			cur = append(cur, x)
		}
	}
	if len(cur) > 0 {
		all = append(all, cur)
	}
	return all
}

var kinds = []string{"دلع", "شوق", "مزح", "غيرة", "حنان", "زعل", "جرأة", "عادي"}

func (b *Book) count(text string) {
	b.Talks, b.Lines, b.Kinds = 0, 0, M{}
	for _, c := range parse(text) {
		n := 0
		for _, l := range c {
			if l.who == "she" {
				n++
			}
			if l.who == "#" {
				for _, k := range kinds {
					if strings.Contains(l.text, "["+k+"]") {
						v, _ := b.Kinds[k].(int)
						b.Kinds[k] = v + 1
					}
				}
			}
		}
		if n > 0 {
			b.Talks++
			b.Lines += n
		}
	}
}

// Only remarks. Nothing is changed and nothing is refused.
func remarks(text string) []M {
	o := []M{}
	add := func(at int, s string) {
		if len(o) < 60 {
			o = append(o, M{"line": at, "text": s})
		}
	}
	seen := map[string]int{}
	for _, c := range parse(text) {
		she := false
		key := ""
		for _, l := range c {
			key += l.who + l.text
			switch l.who {
			case "":
				add(l.at, "مش مبيّن مين بيحكي. حط «هو:» أو «هي:» بأول السطر.")
			case "she":
				she = true
				if says(l.text, "انا تعبان", "انا زعلان", "انا جوعان", "انا نعسان", "انا مبسوط", "انا رايح", "انا جاي", "انا مشغول", "كنت نايم", "انا قاعد") > 0 {
					add(l.at, "هي بتحكي عن حالها بالمذكر.")
				}
				if says(l.text, "سوف", "لماذا", "هل", "ماذا", "الان", "ايضا", "لكن", "ليس", "اريد", "سأكون", "سأذهب", "سأفعل", "كيف حالك", "الذي", "التي", "حسنا") > 0 {
					add(l.at, "في كلمة فصحى بحكيها. إذا قصدك، اتركها.")
				}
				if why := barred(l.text); why != "" {
					add(l.at, "ما رح تطلع بالتطبيق: "+why+". السطر بيضل بكتابك زي ما هو.")
					if len(o) > 0 {
						o[len(o)-1]["stop"] = l.text
					}
				}
			}
		}
		if !she {
			add(c[0].at, "هالمحادثة ما فيها ولا رد منها، فما رح تتعلم منها.")
		}
		if n := seen[key]; n > 0 {
			add(c[0].at, "نفس المحادثة موجودة بسطر "+strconv.Itoa(n)+".")
		}
		seen[key] = c[0].at
	}
	had := map[int]bool{}
	for _, x := range o {
		had[x["line"].(int)] = true
	}
	for _, x := range append(append(swapped(text), against(text)...), strangeCodes(text)...) {
		if len(o) < 60 && !had[x["line"].(int)] {
			o = append(o, x)
		}
	}
	sort.SliceStable(o, func(i, j int) bool { return o[i]["line"].(int) < o[j]["line"].(int) })
	return o
}

// His books as the brain reads them: her name instead of «هي», and nothing else touched.
func trainingFile() (string, M) {
	var o strings.Builder
	talks, lines, n := 0, 0, 0
	named, stars := 0, 0
	rx := []*regexp.Regexp{}
	for _, x := range hisNames() {
		rx = append(rx, wordRx(x))
	}
	kind := map[string]int{}
	seen := map[string]bool{}
	for _, b := range bookList() {
		if !b.Ready {
			continue
		}
		n++
		t, err := os.ReadFile(b.file())
		if err != nil {
			continue
		}
		for _, c := range parse(string(t)) {
			var p strings.Builder
			she := 0
			for i, l := range c {
				switch l.who {
				case "he":
					p.WriteString("هو: " + l.text + "\n")
				case "she":
					p.WriteString(who.Name + ": " + l.text + "\n")
					she++
				case "#":
					x := l.text
					for _, k := range kinds {
						if strings.Contains(x, "["+k+"]") {
							kind[k]++
							x = strings.TrimSpace(strings.ReplaceAll(x, "["+k+"]", ""))
						}
					}
					if x != "" || i == 0 {
						p.WriteString(strings.TrimSpace("# "+x) + "\n")
					}
				}
			}
			if she == 0 || seen[p.String()] {
				continue
			}
			seen[p.String()] = true
			talks++
			lines += she
			t := p.String() // his name stays at home: only in this copy, a place stands for it
			for _, x := range rx {
				var k int
				t, k = swapLine(t, x, nameHere)
				named += k
			}
			o.WriteString(t + "\n")
			if st.Stars[talkKey(c)] > 0 { // marked: it comes once more, and the training dresses it differently
				o.WriteString(t + "\n")
				stars++
			}
		}
	}
	return o.String(), M{"books": n, "talks": talks, "lines": lines, "kinds": kind, "names": named, "stars": stars}
}

func docx(b []byte) (string, error) {
	z, err := zip.NewReader(bytes.NewReader(b), int64(len(b)))
	if err != nil {
		return "", err
	}
	f, err := z.Open("word/document.xml")
	if err != nil {
		return "", err
	}
	x, err := io.ReadAll(io.LimitReader(f, 64<<20))
	if err != nil {
		return "", err
	}
	s := string(x)
	s = regexp.MustCompile(`<w:(br|cr)\b[^>]*/>`).ReplaceAllString(s, "\n")
	s = regexp.MustCompile(`<w:tab\b[^>]*/>`).ReplaceAllString(s, " ")
	s = strings.ReplaceAll(s, "</w:p>", "\n")
	s = regexp.MustCompile(`<w:p\b[^>]*/>`).ReplaceAllString(s, "\n")
	s = regexp.MustCompile(`<[^>]+>`).ReplaceAllString(s, "")
	return html.UnescapeString(s), nil
}

func newBook(name, text string) *Book {
	name = cleanName(name)
	if name == "" {
		name = "بدون اسم"
	}
	b := &Book{ID: strconv.FormatInt(time.Now().UnixNano(), 36), Num: st.Next, Name: name, At: time.Now().Unix()}
	st.Next++
	b.count(text)
	st.Books[b.ID] = b
	writeSafe(b.file(), []byte(text))
	save()
	return b
}

func init() {
	get := func(q M) (*Book, error) {
		if b := st.Books[str(q, "id")]; b != nil {
			return b, nil
		}
		return nil, say("ما لقيت هالكتاب.")
	}
	acts["book_new"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		return newBook(str(q, "name"), str(q, "text")), nil
	}
	acts["book"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		b, err := get(q)
		if err != nil {
			return nil, err
		}
		t, err := os.ReadFile(b.file())
		if err != nil {
			return nil, say("ملف الكتاب مش بمكانه. يمكن انتقل أو تغيّر اسمه بالمجلد.")
		}
		return M{"book": b, "text": string(t), "remarks": remarks(string(t))}, nil
	}
	acts["book_save"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		b, err := get(q)
		if err != nil {
			return nil, err
		}
		old := b.file()
		if n := cleanName(str(q, "name")); n != "" {
			b.Name = n
		}
		t := str(q, "text")
		if b.file() != old {
			os.Rename(old, b.file())
		}
		if err := writeSafe(b.file(), []byte(t)); err != nil {
			return nil, say("ما انحفظ. تأكد إن في مساحة وإن الملف مش مفتوح بـWord.")
		}
		b.At = time.Now().Unix()
		b.count(t)
		save()
		return M{"book": b, "remarks": remarks(t)}, nil
	}
	acts["book_ready"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		b, err := get(q)
		if err != nil {
			return nil, err
		}
		if yes(q, "ready") && b.Talks == 0 {
			return nil, say("الكتاب لسا ما فيه ولا محادثة فيها رد منها.")
		}
		old := b.file()
		b.Ready = yes(q, "ready")
		if err := os.Rename(old, b.file()); err != nil {
			b.Ready = !b.Ready
			return nil, say("ما قدرت أنقل الملف. سكّره إذا مفتوح بـWord وجرّب.")
		}
		save()
		return b, nil
	}
	acts["book_drop"] = func(q M, r *http.Request) (any, error) { // put aside, never erased
		mu.Lock()
		defer mu.Unlock()
		b, err := get(q)
		if err != nil {
			return nil, err
		}
		os.MkdirAll(path("نسخ احتياطية", "كتب محذوفة"), 0o755)
		os.Rename(b.file(), path("نسخ احتياطية", "كتب محذوفة", fmt.Sprintf("كتاب %d - %s (%s).txt", b.Num, b.Name, time.Now().Format("0102-1504"))))
		delete(st.Books, b.ID)
		save()
		return nil, nil
	}
	acts["book_find"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		p := plain(str(q, "text"))
		o := []M{}
		if p == "" {
			return M{"hits": o}, nil
		}
		for _, b := range bookList() {
			t, _ := os.ReadFile(b.file())
			for i, l := range strings.Split(string(t), "\n") {
				if len(o) < 80 && strings.Contains(plain(l), p) {
					o = append(o, M{"id": b.ID, "book": b.Name, "line": i + 1, "text": strings.TrimSpace(l)})
				}
			}
		}
		return M{"hits": o}, nil
	}
	acts["training_file"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		t, n := trainingFile()
		return M{"text": t, "about": n}, nil
	}
}

func year() int { return time.Now().Year() }
