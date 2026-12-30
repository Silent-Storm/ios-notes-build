package main

import (
	"encoding/base64"
	"log"
	"os"
	"strings"
	"sync/atomic"
	"time"
)

// Her own brain looks at the pictures he adds, with the same page of examples the phone uses. It only reads; nothing in it changes.
// What it writes stands until he writes something himself.

type sight struct{ en, col, ar string }

var sights = []sight{{"a boy in a yellow shirt playing football in the street", "yellow, grey", "ولد لابس بلوزة صفرا بيلعب طابة بالحارة"}, {"red tomatoes and green cucumbers in a wooden box at the market", "red, green, brown", "بندورة حمرا وخيار أخضر بصندوق خشب بالسوق"}, {"a mountain with snow under a clear sky", "white, blue", "جبل عليه ثلج أبيض والسما زرقا"}, {"a bunch of keys on a black table", "silver, black", "مفاتيح فضية على طاولة سودا"}, {"an old man in a brown jacket sitting on a bench", "brown, green", "ختيار لابس جاكيت بني وقاعد على بنك"},
	{"two purple flowers in a glass of water", "purple, green", "وردتين بنفسجي بكاسة مي"}, {"a girl with an orange umbrella walking in the rain", "orange, grey", "بنت معها شمسية برتقالية وماشية بالمطر"}, {"a pair of white shoes next to a door", "white, brown", "حذا أبيض جنب الباب"}}
var colours = map[string]string{"red": "أحمر", "green": "أخضر", "blue": "أزرق", "yellow": "أصفر", "white": "أبيض", "black": "أسود", "brown": "بني", "grey": "رمادي", "gray": "رمادي", "orange": "برتقالي", "purple": "بنفسجي", "pink": "زهري", "beige": "بيج", "silver": "فضي", "gold": "ذهبي", "golden": "ذهبي"}

func sightPage(turn int) (string, []sight) {
	list := sights[:5]
	if turn > 0 {
		list = sights[4:]
	}
	o := "Photos from a phone. What each one shows, its colors, and the same in Palestinian Arabic.\n\n"
	for i, x := range list {
		o += "Photo " + string(rune('1'+i)) + "\nShows: " + x.en + "\nColors: " + x.col + "\nعربي: " + x.ar + "\n\n"
	}
	return o + "Photo " + string(rune('1'+len(list))) + "\n<__media__>\nShows:", list
}
func readSight(out string, list []sight) string {
	shows, col, ar := "", "", ""
	for _, l := range strings.Split(out, "\n") {
		l = strings.TrimSpace(l)
		if x, ok := strings.CutPrefix(l, "Colors:"); ok {
			col = strings.TrimSpace(x)
		} else if x, ok := strings.CutPrefix(l, "عربي:"); ok {
			ar = strings.TrimRight(strings.TrimSpace(x), ".")
		} else if shows == "" {
			shows = l
		}
	}
	if plain(ar) == "" {
		return ""
	}
	for _, x := range list { // an example said again is not seeing
		same := 0
		w := strings.Fields(plain(x.ar))
		for _, y := range w {
			if strings.Contains(" "+plain(ar)+" ", " "+y+" ") {
				same++
			}
		}
		if shows == x.en || same*10 >= len(w)*8 {
			return ""
		}
	}
	c, had := []string{}, map[string]bool{}
	for _, w := range strings.FieldsFunc(strings.ToLower(col), func(r rune) bool { return r < 'a' || r > 'z' }) {
		if a := colours[w]; a != "" && !had[a] && len(c) < 3 {
			had[a] = true
			c = append(c, a)
		}
	}
	if len(c) > 0 {
		ar += "، ألوانها " + strings.Join(c, " و")
	}
	return ar
}

var colourForms = [][]string{{"احمر", "حمرا", "حمراء", "حمر"}, {"اخضر", "خضرا", "خضراء", "خضر"}, {"ازرق", "زرقا", "زرقاء", "زرق"}, {"اصفر", "صفرا", "صفراء", "صفر"}, {"ابيض", "بيضا", "بيضاء", "بيض"}, {"اسود", "سودا", "سوداء", "سود"}, {"بني", "بنيه", "بيج"}, {"رمادي", "رماديه", "فضي", "فضيه"}, {"برتقالي", "برتقاليه"}, {"بنفسجي", "بنفسجيه"}, {"زهري", "زهريه"}}

func coloursIn(t string) map[int]bool {
	o := map[int]bool{}
	for i, f := range colourForms {
		if says(t, f...) > 0 {
			o[i] = true
		}
	}
	return o
}

// Under the picture stands one colour and her eyes saw others: he is told, and he decides, since she is wrong too sometimes.
func disagree(about, saw string) bool {
	a, b := coloursIn(about), coloursIn(saw)
	if len(a) == 0 || len(b) == 0 {
		return false
	}
	for i := range a {
		if b[i] {
			return false
		}
	}
	return true
}

var (
	eyeStop  atomic.Bool
	eyeOn    atomic.Bool
	eyeWhy   atomic.Value
	lastTalk time.Time
)

func eyeReady() bool {
	return (st.Talk != 0 || os.Getenv("HOME_BRAIN") != "") && toolReady("eyes") && program("llama-server") != ""
}
func eyeView() M {
	left, odd := 0, []string{}
	for _, p := range append(append([]*Pic{}, st.Pics...), st.Mine...) {
		if p.About == "" {
			left++
		}
		if p.By != "eye" && disagree(p.About, p.Saw) {
			odd = append(odd, p.ID)
		}
	}
	why, _ := eyeWhy.Load().(string)
	return M{"ready": eyeReady(), "on": eyeOn.Load(), "left": left, "odd": odd, "why": why}
}

func lookAt(file string) (string, error) {
	b := jpegOf(file, 896)
	if b == nil {
		return "", say("الصورة ما بتنفتح.")
	}
	for turn := 0; turn < 2; turn++ {
		p, list := sightPage(turn)
		var o struct{ Content string }
		if err := quietPost(mouthAt+"/completion", M{"prompt": M{"prompt_string": p, "multimodal_data": []string{base64.StdEncoding.EncodeToString(b)}}, "n_predict": 90, "temperature": 0, "top_k": 1, "cache_prompt": false, "stop": []string{"\n\n", "\nPhoto"}}, &o); err != nil {
			return "", err
		}
		if a := readSight(o.Content, list); a != "" {
			return a, nil
		}
	}
	return "", nil
}

func eyeLoop() {
	bad := map[string]int{}
	next := func() (*Pic, string) {
		mu.Lock()
		defer mu.Unlock()
		if !eyeReady() {
			return nil, ""
		}
		for _, empty := range []bool{true, false} { // the ones without a word first; what was painted is only compared
			for _, x := range []struct {
				l []*Pic
				d string
			}{{st.Mine, "صوري"}, {st.Pics, "الصور"}} {
				for _, p := range x.l {
					if bad[p.ID+p.File] < 2 && p.Saw == "" && (p.About == "") == empty && (empty || p.By == "scene") {
						return p, path(x.d, p.File)
					}
				}
			}
		}
		return nil, ""
	}
	for ; ; time.Sleep(2 * time.Second) {
		p, file := next()
		if p == nil || painting() || !mouth.TryLock() {
			continue
		}
		if mouth.cmd != nil && !mouth.eye && time.Since(lastTalk) < 3*time.Minute { // he is using it now
			mouth.Unlock()
			continue
		}
		eyeStop.Store(false)
		eyeOn.Store(true)
		mu.Lock()
		num := st.Talk
		mu.Unlock()
		err := mouth.ready(num, true)
		if err != nil {
			eyeWhy.Store(err.Error())
			log.Println("eye", err)
			bad[p.ID+p.File]++
		} else {
			eyeWhy.Store("")
		}
		for err == nil && p != nil && !eyeStop.Load() {
			name := p.File
			a, e := lookAt(file)
			if e != nil || a == "" {
				bad[p.ID+p.File]++
				if e != nil {
					log.Println("look", e)
				}
			}
			mu.Lock()
			if a != "" && p.File == name {
				p.Saw = a
				if p.About == "" { // he may have written something meanwhile
					p.About, p.By = a, "eye"
				}
				save()
			}
			mu.Unlock()
			p, file = next()
		}
		mouth.stop() // the memory is given back
		mouth.Unlock()
		eyeOn.Store(false)
		if err != nil {
			time.Sleep(20 * time.Second)
		}
	}
}
