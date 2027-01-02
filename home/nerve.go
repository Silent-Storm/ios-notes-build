package main

import (
	"encoding/json"
	"encoding/xml"
	"io"
	"net/http"
	"net/url"
	"regexp"
	"strings"
	"time"
)

// Her nerves: who she is, who he is, what is between them, her week, and the sites she reads. He writes them here; they stay on his own things.
// They never enter the training and never go to Kaggle.
type Half struct {
	Name  string   `json:"name,omitempty"`
	Birth string   `json:"birth,omitempty"`
	City  string   `json:"city,omitempty"`
	Lines []string `json:"lines"`
	Cards []Fact   `json:"cards,omitempty"` // named by his own hand; they win over what is cut from the lines
}
type Hour struct {
	Days []int  `json:"days"`
	From int    `json:"from"`
	To   int    `json:"to"`
	What string `json:"what"`
}
type Site struct {
	Name   string `json:"name"`
	URL    string `json:"url"`
	Kind   string `json:"kind"`
	Search bool   `json:"search"`
}
type Nerve struct {
	Hers  Half   `json:"hers"`
	His   Half   `json:"his"`
	Bond  Half   `json:"bond"`
	Day   []Hour `json:"day"`
	Sites []Site `json:"news_sites"`
	Ctl   M      `json:"control,omitempty"` // what stands before her, and how freely she picks
}

func cleanLines(l []string) []string {
	o := []string{}
	for _, x := range l {
		if x = strings.TrimSpace(strings.ReplaceAll(x, "\n", " ")); x != "" && len(o) < 40 {
			o = append(o, x)
		}
	}
	return o
}

// The first time: what he had already written in her profile, so nothing is typed twice.
func nerveFirst() {
	if st.Nerve != nil {
		return
	}
	n := &Nerve{Day: []Hour{}, Sites: []Site{}}
	p := st.Profile
	n.Hers.Birth = p["birthday"]
	for _, k := range [][2]string{{"city", "ساكنة "}, {"from", ""}, {"family", "أهلها: "}, {"work", "بتشتغل ب"}, {"study", "درست "}, {"likes", "بتحب "}, {"food", "أكلتها المفضلة "}, {"music", "بتسمع "}} {
		if v := strings.TrimSpace(p[k[0]]); v != "" {
			n.Hers.Lines = append(n.Hers.Lines, k[1]+v)
		}
	}
	n.Hers.Lines, n.His.Lines, n.Bond.Lines = cleanLines(n.Hers.Lines), []string{}, []string{}
	st.Nerve = n
}

func nerveForPhone() *Nerve { nerveFirst(); return st.Nerve }

func keepNerve(n *Nerve) {
	nerveFirst()
	a, _ := json.Marshal(st.Nerve)
	b, _ := json.Marshal(n)
	if string(a) == string(b) {
		return
	}
	st.NerveBefore, st.Nerve = st.Nerve, n
	save()
}

func nerveFromPhone(h M) {
	b, _ := json.Marshal(h)
	n := *nerveForPhone()
	var x Half
	if json.Unmarshal(b, &x) != nil {
		return
	}
	n.His.Lines = cleanLines(x.Lines)
	if x.Name != "" {
		n.His.Name = x.Name
	}
	if x.Birth != "" {
		n.His.Birth = x.Birth
	}
	if x.City != "" {
		n.His.City = x.City
	}
	keepNerve(&n)
}

// Two sides of the same thing that cannot both be true are shown to him while he writes.
func nerveDoubts(n *Nerve) []string {
	o := []string{}
	num := regexp.MustCompile(`عمره?ا?\s*(\d+)`)
	for _, h := range []struct {
		n string
		h Half
	}{{"هي", n.Hers}, {"هو", n.His}} {
		for _, l := range h.h.Lines {
			if num.MatchString(l) && h.h.Birth != "" {
				o = append(o, "«"+l+"» مكتوب عند «"+h.n+"»، والعمر بيتحسب لحاله من تاريخ الميلاد. الأحسن تشيله، عشان يكبر معها.")
			}
			if h.h.City != "" && says(l, "ساكن*", "عايش*") > 0 && !strings.Contains(plain(l), plain(h.h.City)) {
				o = append(o, "«"+l+"» بيعاكس المدينة المكتوبة: "+h.h.City+".")
			}
			if len([]rune(l)) > 90 {
				o = append(o, "سطر طويل، قسّمه: «"+string([]rune(l)[:40])+"…»")
			}
		}
		if len(h.h.Lines) > 14 {
			o = append(o, "عند «"+h.n+"» أكثر من 14 سطر. العقل الصغير بيتلخبط بالكثير: خلي الأهم أول.")
		}
	}
	return o
}

// A site as he writes it, or the address of its news file when that is what it has.
type feed struct {
	Items []struct {
		Title []string `xml:"title"`
	} `xml:"channel>item"`
	Entries []struct {
		Title string `xml:"title"`
		Link  struct {
			Href string `xml:"href,attr"`
		} `xml:"link"`
	} `xml:"entry"`
}

func lookWeb(u string) ([]byte, error) {
	c := http.Client{Timeout: 15 * time.Second}
	r, _ := http.NewRequest("GET", u, nil)
	if r == nil {
		return nil, say("العنوان مش مزبوط.")
	}
	r.Header.Set("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64)")
	a, err := c.Do(r)
	if err != nil {
		return nil, say("الموقع ما رد. تأكد من العنوان ومن النت.")
	}
	defer a.Body.Close()
	if a.StatusCode != 200 {
		return nil, say("الموقع رفض. جرّب موقع ثاني.")
	}
	return io.ReadAll(io.LimitReader(a.Body, 6<<20))
}
func titles(b []byte) []string {
	var f feed
	d := xml.NewDecoder(strings.NewReader(strings.TrimLeft(string(b), "\ufeff \r\n\t")))
	d.Strict = false
	d.Entity = xml.HTMLEntity
	d.CharsetReader = func(_ string, r io.Reader) (io.Reader, error) { return r, nil }
	d.Decode(&f)
	o := []string{}
	for _, x := range f.Items {
		for _, w := range x.Title { // a picture in the same item may have a title of its own
			if t := strings.TrimSpace(w); t != "" {
				if len(o) < 5 {
					o = append(o, t)
				}
				break
			}
		}
	}
	for _, x := range f.Entries {
		if t := strings.TrimSpace(x.Title); len(o) < 5 && t != "" {
			o = append(o, t)
		}
	}
	return o
}

var feedLink = regexp.MustCompile(`(?i)<link[^>]+type=["']application/(?:rss|atom)\+xml["'][^>]*>`)
var hrefOf = regexp.MustCompile(`(?i)href=["']([^"']+)["']`)

func findFeed(u string) (string, []string, error) {
	u = strings.TrimSpace(u)
	if !strings.Contains(u, "://") {
		u = "https://" + u
	}
	u = strings.Replace(u, "http://", "https://", 1)
	base, err := url.Parse(u)
	if err != nil || base.Host == "" {
		return "", nil, say("العنوان مش مزبوط.")
	}
	b, err := lookWeb(u)
	if err != nil {
		return "", nil, err
	}
	if t := titles(b); len(t) > 0 {
		return u, t, nil
	}
	tries := []string{}
	for _, l := range feedLink.FindAllString(string(b), 6) {
		if m := hrefOf.FindStringSubmatch(l); m != nil {
			if x, e := base.Parse(strings.ReplaceAll(m[1], "&amp;", "&")); e == nil {
				tries = append(tries, x.String())
			}
		}
	}
	for _, x := range []string{"/feed/", "/rss", "/rss.xml", "/feed.xml"} {
		y, _ := base.Parse(x)
		tries = append(tries, y.String())
	}
	for _, x := range tries {
		if !strings.HasPrefix(x, "https://") {
			continue
		}
		if b, err := lookWeb(x); err == nil {
			if t := titles(b); len(t) > 0 {
				return x, t, nil
			}
		}
	}
	return "", nil, say("الموقع مفتوح، بس ما عنده صفحة أخبار بتنقرأ (RSS). جرّب موقع ثاني.")
}

func init() {
	acts["nerve"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if v, ok := q["nerve"]; ok {
			b, _ := json.Marshal(v)
			n := &Nerve{}
			if json.Unmarshal(b, n) != nil {
				return nil, say("ما انحفظ.")
			}
			n.Hers.Lines, n.His.Lines, n.Bond.Lines = cleanLines(n.Hers.Lines), cleanLines(n.His.Lines), cleanLines(n.Bond.Lines)
			for _, h := range []Half{n.Hers, n.His} {
				if h.Birth != "" {
					if _, err := time.Parse("2006-01-02", h.Birth); err != nil {
						return nil, say("تاريخ الميلاد مش كامل.")
					}
				}
			}
			if t, err := time.Parse("2006-01-02", n.Hers.Birth); err == nil && time.Since(t) < 20*366*24*time.Hour {
				return nil, say("هي بنت كبيرة. تاريخ ميلادها لازم يكون قبل أكثر من 20 سنة.")
			}
			if n.Day == nil {
				n.Day = []Hour{}
			}
			if n.Sites == nil {
				n.Sites = []Site{}
			}
			n.Hers.Cards, n.His.Cards = cleanFacts(n.Hers.Cards), cleanFacts(n.His.Cards)
			if yes(q, "look") { // only to see how it is understood
				return M{"hers": factsView(&n.Hers, true), "his": factsView(&n.His, false)}, nil
			}
			keepNerve(n)
		}
		if yes(q, "back") && st.NerveBefore != nil {
			st.Nerve, st.NerveBefore = st.NerveBefore, st.Nerve
			save()
		}
		n := nerveForPhone()
		return M{"nerve": n, "before": st.NerveBefore != nil, "doubts": nerveDoubts(n), "hers": factsView(&n.Hers, true), "his": factsView(&n.His, false)}, nil
	}
	acts["site_try"] = func(q M, r *http.Request) (any, error) {
		u, t, err := findFeed(str(q, "url"))
		if err != nil {
			return nil, err
		}
		return M{"url": u, "titles": t}, nil
	}
}
