package main

import (
	"crypto/sha256"
	"encoding/hex"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"time"
)

// What she wrote in the chat that she sends, and had no picture for.
type Wish struct {
	ID      string `json:"id"`
	Text    string `json:"text"`
	At      int64  `json:"at"`
	State   string `json:"state"` // new, painting, look (he looks first), ready, sent, no
	Pic     string `json:"pic"`
	Card    *Card  `json:"card"`
	Why     string `json:"why"`
	By      string `json:"by,omitempty"`      // she, he, or he asked her in the chat
	Said    string `json:"said,omitempty"`    // her line beside it
	Promise bool   `json:"promise,omitempty"` // she told him it is coming
	Later   bool   `json:"later,omitempty"`
	Was     string `json:"was,omitempty"`
	Gone    bool   `json:"gone,omitempty"` // the phone was told it does not exist
	About   string `json:"about,omitempty"`
	Folder  string `json:"folder,omitempty"`
}

func wish(id string) *Wish {
	for _, w := range st.Wishes {
		if id != "" && w.ID == id {
			return w
		}
	}
	return nil
}
func pic(id string) *Pic {
	for _, p := range st.Pics {
		if p.ID == id {
			return p
		}
	}
	return nil
}

// Nothing of hers is thrown away: it only moves.
func putAside(file string) {
	os.MkdirAll(path("نسخ احتياطية", "صور محذوفة"), 0o755)
	os.Rename(path("الصور", file), path("نسخ احتياطية", "صور محذوفة", file))
}

// Her words become a scene: the place, clothes and light he gave her when they are named, the rest as she wrote it.
func cardOf(text string) *Card {
	c := &Card{Name: "طلبها", About: text, More: text}
	pick := func(kind string, sections ...string) string {
		best, top := "", 0
		try := func(id, name string, more int) {
			n := 0
			for _, w := range strings.Fields(plain(name)) {
				w = strings.TrimPrefix(w, "ال")
				if len([]rune(w)) > 2 && says(text, w, "ال"+w, "بال"+w, "ب"+w, "عال"+w, "لل"+w) > 0 {
					n += 2
				}
			}
			if n > 0 && n+more > top {
				best, top = id, n+more
			}
		}
		for _, t := range st.World {
			for _, s := range sections {
				if t.Section == s {
					try(t.ID, t.Name, 1)
				}
			}
		}
		for _, o := range options[kind] {
			try(o.Ar, o.Ar, 0)
		}
		return best
	}
	places := []string{}
	for _, s := range st.Sections {
		if s != "هي" && s != "خزانتها" {
			places = append(places, s)
		}
	}
	c.Place, c.Wear, c.Light, c.Pose, c.Mood = pick("place", places...), pick("wear", "خزانتها"), pick("light"), pick("pose"), pick("mood")
	if c.Place == "" {
		c.Place = "الصالون"
	}
	if c.Wear == "" {
		c.Wear = "كنزة بيج"
	}
	if c.Light == "" {
		c.Light = "ضو النهار"
	}
	return c
}

func painterReady() bool {
	return program("sd-cli") != "" && toolReady("draw") && toolReady("read") && toolReady("vae")
}

// Called with the state locked.
func paintWish(w *Wish) {
	if w.Card == nil {
		w.Card = cardOf(w.Text)
	}
	if notAllowed(w.Text) || notAllowed(w.Card.More) {
		w.State, w.Why = "no", "الرسام بيرسمها بلبسها دايمًا، فهاي ما بتنرسم."
		return
	}
	w.Why = ""
	if !painterReady() {
		w.State, w.Why = "new", "بتستنى ملفات الرسام، أو حط إلها صورة من عندك."
		return
	}
	w.State = "painting"
	c, id := *w.Card, w.ID
	go func() {
		brushMu.Lock()
		queue = append([]order{{card: c, wish: id}}, queue...)
		brushMu.Unlock()
	}()
}

// What the phone tells, and what is ready for it.
func wishesFrom(list []Wish, took, given []string) M {
	for _, x := range list {
		if len(x.ID) < 8 || wish(x.ID) != nil {
			continue
		}
		w := &Wish{ID: x.ID, Text: strings.TrimSpace(x.Text), At: time.Now().Unix(), State: "new", By: x.By, Said: x.Said}
		if x.At > 0 {
			w.At = x.At
		}
		w.Promise = says(x.Said, "ببعتلك", "ببعتها", "ببعثلك", "رح ابعتلك", "بوعدك", "وعد", "بصورلك", "رح اصور*", "بعدين ببعت*") > 0
		if w.Text == "" {
			w.Text = "صورة عادية"
		}
		st.Wishes = append(st.Wishes, w)
		if st.Auto { // only when he let the painter work by itself
			paintWish(w)
		}
	}
	for _, id := range took {
		if w := wish(id); w != nil {
			w.State = "sent"
			if p := pic(w.Pic); p != nil {
				p.State, p.Given = "given", true
			}
		}
	}
	for _, id := range given {
		if p := pic(strings.TrimSuffix(strings.TrimPrefix(id, "home-"), ".jpg")); p != nil {
			p.Given = true
		}
	}
	ready, gone := []M{}, []string{}
	for _, x := range list {
		w := wish(x.ID)
		if w == nil {
			continue
		}
		if st.Auto && w.State == "new" && !w.Later && painterReady() && (w.Why == "" || strings.HasPrefix(w.Why, "بتستنى")) {
			paintWish(w)
		}
		if w.State == "no" {
			gone = append(gone, w.ID)
			w.Gone = true
		}
		if p := pic(w.Pic); w.State == "ready" && p != nil {
			if b := jpegOf(path("الصور", p.File), 1280); b != nil {
				h := sha256.Sum256(b)
				ready = append(ready, M{"id": w.ID, "about": p.About, "size": len(b), "sha": hex.EncodeToString(h[:])})
			}
		}
	}
	return M{"ready": ready, "gone": gone}
}
func wishFile(id string) []byte {
	if w := wish(id); w != nil && w.State == "ready" {
		if p := pic(w.Pic); p != nil {
			return jpegOf(path("الصور", p.File), 1280)
		}
	}
	return nil
}

// ---- brains: the one now and the one before ----

func keepTwo() {
	for len(st.Brains) > 2 {
		old := st.Brains[0]
		for _, b := range st.Brains {
			if b.Num < old.Num {
				old = b
			}
		}
		if err := os.Remove(brainFile(old.Num)); err != nil && !os.IsNotExist(err) {
			return
		}
		for i, b := range st.Brains {
			if b == old {
				st.Brains = append(st.Brains[:i], st.Brains[i+1:]...)
				break
			}
		}
	}
	top := 0
	for _, b := range st.Brains {
		top = max(top, b.Num)
	}
	if brain(st.Talk) == nil {
		st.Talk = top
	}
	if st.Send != 0 && brain(st.Send) == nil { // the phone keeps what it has until he chooses again
		st.Send = 0
		packed = nil
	}
}

// From a flash drive the brain is read once, in order, with a count he can see. After that it opens from memory.
var readPart = struct{ now, all int64 }{}

func readAhead(file string) {
	f, err := os.Open(file)
	if err != nil {
		return
	}
	defer f.Close()
	i, _ := f.Stat()
	b := make([]byte, 4<<20)
	mu.Lock()
	readPart.now, readPart.all = 0, i.Size()
	mu.Unlock()
	for {
		n, err := f.Read(b)
		mu.Lock()
		readPart.now += int64(n)
		mu.Unlock()
		if err != nil || n == 0 {
			break
		}
	}
}

func diskView() M {
	free := freeSpace(root)
	m := M{"free": free, "note": ""}
	if free >= 0 && free < 4_500_000_000 {
		m["note"] = "المساحة قربت تخلص. العقل الجديد بده 3.5 جيجا فاضية."
	}
	return m
}

func flush() {
	for _, n := range []string{"state.json", "log.txt"} {
		if f, err := os.OpenFile(path("ملفات البرنامج", n), os.O_RDWR, 0); err == nil {
			f.Sync()
			f.Close()
		}
	}
	l, _ := filepath.Glob(path("كتب "+who.Name, "*.txt"))
	for _, n := range l {
		if f, err := os.OpenFile(n, os.O_RDWR, 0); err == nil {
			f.Sync()
			f.Close()
		}
	}
}

func init() {
	acts["wish"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if v, ok := q["auto"].(bool); ok {
			st.Auto = v
			save()
			return nil, nil
		}
		w := wish(str(q, "id"))
		if w == nil {
			return nil, say("ما لقيت الطلب.")
		}
		switch {
		case yes(q, "drop"):
			w.State, w.Why = "no", "شلتها إنت."
		case yes(q, "go"): // he looked, and it is good
			p := pic(w.Pic)
			if p == nil {
				return nil, say("لسا ما في صورة.")
			}
			w.State, p.State = "ready", "given"
		case str(q, "pic") != "": // one of his own instead
			p := pic(str(q, "pic"))
			if p == nil {
				return nil, say("ما لقيت الصورة.")
			}
			if p.About == "" {
				p.About, p.By = w.Text, "scene"
			}
			w.Pic, w.State, p.State, p.Wish = p.ID, "ready", "given", w.ID
		case yes(q, "again"):
			if v, ok := q["text"].(string); ok && strings.TrimSpace(v) != "" {
				w.Card = cardOf(v)
				w.Card.About = w.Text
			}
			if !painterReady() {
				return nil, say("الرسام بده ملفاته أول، مرة وحدة (5.4 جيجا). نزّلها من «التلفون والملفات».")
			}
			paintWish(w)
			if w.State == "no" {
				return nil, say(w.Why)
			}
		}
		save()
		return nil, nil
	}
	acts["again"] = func(q M, r *http.Request) (any, error) { // the same scene once more, beside the first
		mu.Lock()
		if p := pic(str(q, "id")); p != nil && asked(p.Ask) != nil && painterReady() {
			a := *asked(p.Ask)
			mu.Unlock()
			brushMu.Lock()
			queue = append(queue, order{ask: &a})
			brushMu.Unlock()
			return nil, nil
		}
		mu.Unlock()
		if !painterReady() {
			return nil, say("الرسام بده ملفاته أول، مرة وحدة (5.4 جيجا). نزّلها من «التلفون والملفات».")
		}
		mu.Lock()
		p := pic(str(q, "id"))
		var c Card
		if p != nil {
			if p.Made != nil {
				c = *p.Made
			} else if p.About != "" {
				c = *cardOf(p.About)
			}
		}
		mu.Unlock()
		if c.Place == "" && c.More == "" {
			return nil, say("هاي صورة من عندك وما إلها وصف. اكتب شو فيها، وبعدها بيرسم زيها.")
		}
		if notAllowed(c.More) {
			return nil, say("غيّر الوصف.")
		}
		brushMu.Lock()
		queue = append(queue, order{card: c})
		brushMu.Unlock()
		return nil, nil
	}
	acts["eject"] = func(q M, r *http.Request) (any, error) {
		stopTools()
		mu.Lock()
		save()
		flush()
		mu.Unlock()
		go func() { time.Sleep(700 * time.Millisecond); log_.Sync(); log_.Close(); os.Exit(0) }()
		return nil, nil
	}
	acts["opening"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		return M{"now": readPart.now, "all": readPart.all}, nil
	}
}
