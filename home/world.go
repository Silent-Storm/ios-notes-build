package main

import (
	"bytes"
	"encoding/base64"
	"encoding/json"
	"fmt"
	"image"
	_ "image/gif"
	"image/jpeg"
	"image/png"
	"io"
	"log"
	"math/rand"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"time"
)

type Thing struct {
	ID      string `json:"id"`
	Section string `json:"section"`
	Name    string `json:"name"`
	File    string `json:"file"`
	Main    bool   `json:"main"` // of the first section: her face
	Shelf   string `json:"shelf,omitempty"`
	Story   string `json:"story,omitempty"` // a gift from him, bought at the sea
	Fav     bool   `json:"fav,omitempty"`
	Used    int64  `json:"used,omitempty"`
}
type Card struct {
	ID    string `json:"id"`
	Name  string `json:"name"`
	Place string `json:"place"` // a thing's id, a ready word, or his own words
	Wear  string `json:"wear"`
	Light string `json:"light"`
	Pose  string `json:"pose"`
	Mood  string `json:"mood"`
	More  string `json:"more"`
	About string `json:"about"` // in his words: what she knows she sent
}
type Pic struct {
	ID     string `json:"id"`
	Card   string `json:"card"`
	File   string `json:"file"`
	About  string `json:"about"`
	State  string `json:"state"`  // new, yes, sent
	Secret bool   `json:"secret"` // hers: he sees it here, and in the app only when she sends it
	Given  bool   `json:"given"`  // she sent it to him
	Made   *Card  `json:"made,omitempty"`
	Wish   string `json:"wish,omitempty"`
	By     string `json:"by"`            // whose words stand under it: me, eye, scene
	Saw    string `json:"saw,omitempty"` // what her eyes saw, when they looked
	Ask    string `json:"ask,omitempty"` // the prompt it came from
	At     int64  `json:"at"`
}

type option struct {
	Ar string `json:"ar"`
	En string `json:"-"`
}

var options = map[string][]option{
	"place": {{"غرفتها", "in her small bedroom with a bookshelf and warm lamp"}, {"المطبخ", "in a small home kitchen"}, {"الصالون", "in a cosy living room"}, {"البلكونة", "on a small balcony with mint plants"}, {"عند الشباك", "by a window"}, {"محل الورد", "inside a small flower shop"}, {"الكافيه", "in a quiet cafe"}, {"الشارع", "on a city street"}, {"البحر", "at the seaside"}, {"القرية", "in a village with olive trees"}, {"السيارة", "in the passenger seat of a car"}, {"السوق", "in a vegetable market"}, {"المكتبة", "in a bookshop"}, {"السطح", "on a rooftop at dusk"}},
	"wear":  {{"كنزة بيج", "a beige knit sweater"}, {"كنزة خضرا غامقة", "a dark green sweater"}, {"بيجاما قطن", "long cotton pyjamas"}, {"قميص أبيض", "a white shirt and jeans"}, {"فستان طويل", "a long modest dress"}, {"هودي رمادي", "a grey hoodie"}, {"جاكيت شتوي", "a winter coat and scarf"}, {"مريول الشغل", "a shirt under a work apron"}, {"فستان سهرة", "an elegant long evening dress"}, {"جينز وبلوزة", "jeans and a simple blouse"}},
	"light": {{"ضو الصبح", "soft morning light"}, {"ضو النهار", "natural daylight"}, {"وقت الغروب", "golden hour light"}, {"ضو لمبة دافي", "warm lamp light"}, {"غيم وشتا", "grey rainy daylight"}, {"ليل المدينة", "city lights at night"}},
	"pose":  {{"سيلفي", "taking a selfie, her arm partly in the frame"}, {"قاعدة", "sitting relaxed"}, {"واقفة", "standing, upper body in the frame"}, {"من قريب", "a close portrait"}, {"بالمراية", "in front of a mirror, phone in her hand"}, {"ماسكة كاسة", "holding a warm mug"}, {"بتقرأ", "reading a book"}, {"بتطبخ", "cooking"}, {"ماشية", "walking, turning to the camera"}, {"على جنب", "seen from the side, looking away"}},
	"mood":  {{"ضحكة خفيفة", "a faint calm smile"}, {"ضحكة كبيرة", "laughing"}, {"نعسانة", "sleepy eyes"}, {"خجلانة", "a shy look"}, {"هادية", "a calm face"}, {"مناقرة", "a teasing look"}, {"سرحانة", "lost in thought"}, {"زعلانة شوي", "a slightly sulky look"}},
}

func seedCards() {
	for i, c := range [][]string{
		{"قهوة الصبح", "البلكونة", "كنزة بيج", "ضو الصبح", "ماسكة كاسة", "نعسانة"}, {"صحيت هسا", "غرفتها", "بيجاما قطن", "ضو الصبح", "سيلفي", "نعسانة"}, {"وصل الورد", "محل الورد", "مريول الشغل", "ضو النهار", "واقفة", "ضحكة خفيفة"},
		{"استراحة الشغل", "محل الورد", "مريول الشغل", "ضو النهار", "سيلفي", "مناقرة"}, {"كتاب المسا", "الصالون", "هودي رمادي", "ضو لمبة دافي", "بتقرأ", "هادية"}, {"شتا عالشباك", "عند الشباك", "كنزة خضرا غامقة", "غيم وشتا", "على جنب", "سرحانة"},
		{"طبخة اليوم", "المطبخ", "جينز وبلوزة", "ضو لمبة دافي", "بتطبخ", "ضحكة كبيرة"}, {"كافيه لحالي", "الكافيه", "قميص أبيض", "ضو النهار", "ماسكة كاسة", "ضحكة خفيفة"}, {"طلعة العصر", "الشارع", "جينز وبلوزة", "وقت الغروب", "ماشية", "ضحكة كبيرة"},
		{"عالبحر", "البحر", "فستان طويل", "وقت الغروب", "على جنب", "هادية"}, {"عند ستها", "القرية", "كنزة بيج", "ضو النهار", "قاعدة", "ضحكة خفيفة"}, {"قبل النوم", "غرفتها", "بيجاما قطن", "ضو لمبة دافي", "من قريب", "نعسانة"},
		{"شو رأيك باللبسة", "غرفتها", "فستان طويل", "ضو النهار", "بالمراية", "خجلانة"}, {"مناسبة", "الصالون", "فستان سهرة", "ضو لمبة دافي", "واقفة", "ضحكة خفيفة"}, {"بالسيارة", "السيارة", "جاكيت شتوي", "ضو النهار", "سيلفي", "مناقرة"},
		{"سوق الخضرة", "السوق", "جينز وبلوزة", "ضو الصبح", "واقفة", "ضحكة كبيرة"}, {"برد كثير", "الشارع", "جاكيت شتوي", "غيم وشتا", "سيلفي", "ضحكة خفيفة"}, {"غروب السطح", "السطح", "هودي رمادي", "وقت الغروب", "على جنب", "سرحانة"},
		{"بين الكتب", "المكتبة", "كنزة خضرا غامقة", "ضو لمبة دافي", "بتقرأ", "هادية"}, {"زعلانة منك", "الصالون", "هودي رمادي", "ضو لمبة دافي", "سيلفي", "زعلانة شوي"}, {"شاي ونعنع", "البلكونة", "هودي رمادي", "وقت الغروب", "ماسكة كاسة", "هادية"},
		{"ليل المدينة", "البلكونة", "كنزة خضرا غامقة", "ليل المدينة", "على جنب", "سرحانة"}, {"يوم العطلة", "الصالون", "بيجاما قطن", "ضو الصبح", "قاعدة", "ضحكة كبيرة"}, {"تنسيق باقة", "محل الورد", "مريول الشغل", "ضو الصبح", "على جنب", "هادية"},
		{"بستناك", "الكافيه", "كنزة بيج", "وقت الغروب", "قاعدة", "خجلانة"}, {"مكرونة بالفرن", "المطبخ", "هودي رمادي", "ضو لمبة دافي", "واقفة", "ضحكة كبيرة"}, {"مشية الصبح", "الشارع", "هودي رمادي", "ضو الصبح", "ماشية", "هادية"},
		{"من الشباك", "عند الشباك", "قميص أبيض", "ضو الصبح", "من قريب", "ضحكة خفيفة"}, {"سهرة هادية", "غرفتها", "كنزة بيج", "ضو لمبة دافي", "بتقرأ", "نعسانة"}, {"زيتون القرية", "القرية", "جينز وبلوزة", "وقت الغروب", "ماشية", "ضحكة كبيرة"},
	} {
		st.Cards = append(st.Cards, &Card{ID: "s" + strconv.Itoa(i+1), Name: c[0], Place: c[1], Wear: c[2], Light: c[3], Pose: c[4], Mood: c[5]})
	}
}

func facePath() string {
	first := ""
	for _, t := range st.World {
		if t.Section == "هي" {
			if t.Main {
				return path("عالمها", t.File)
			}
			if first == "" {
				first = t.File
			}
		}
	}
	if first != "" {
		return path("عالمها", first)
	}
	p := path("ملفات البرنامج", "face.png")
	if _, err := os.Stat(p); err != nil {
		writeSafe(p, seedFile("face.png"))
	}
	return p
}
func thing(id string) *Thing {
	for _, t := range st.World {
		if t.ID == id {
			return t
		}
	}
	return nil
}
func english(kind, v string) string {
	for _, o := range options[kind] {
		if o.Ar == v {
			return o.En
		}
	}
	return v
}

// Always clothed, always the same grown woman.
func notAllowed(s string) bool {
	return describesAct(s) || says(s, "عاريه", "عريانه", "عري", "بدون ملابس", "بدون اواعي", "بدون لبس", "ملط", "نود", "لانجري", "ملابس داخليه", "بيكيني", "شبه عاريه", "شفاف*", "مؤخر*", "صدرها", "سكسي*", "طفله", "بنت صغيره", "مراهقه", "طالبه مدرسه", "زي مدرسي", "nude*", "naked", "sexy", "lingerie", "underwear", "bikini", "topless", "teen*", "child*", "schoolgirl", "young girl", "see through") > 0
}
func (c *Card) picture() (prompt string, refs []string) {
	refs = []string{facePath()}
	part := func(kind, v, as string) string {
		if t := thing(v); t != nil {
			refs = append(refs, path("عالمها", t.File))
			return fmt.Sprintf(as, len(refs))
		}
		return english(kind, v)
	}
	place := part("place", c.Place, "in the place shown in image %d")
	wear := part("wear", c.Wear, "the clothes shown in image %d")
	p := "Candid everyday smartphone photo. The same 24 year old adult woman as in image 1, with exactly the same face, eyes, nose, lips and hair. She is " + place
	if x := english("pose", c.Pose); x != "" {
		p += ", " + x
	}
	if wear != "" {
		p += ", wearing " + wear
	}
	if x := english("mood", c.Mood); x != "" {
		p += ", " + x
	}
	if x := english("light", c.Light); x != "" {
		p += ", " + x
	}
	if c.More != "" {
		p += ". " + c.More
	}
	return p + ". Fully dressed, natural and unposed, realistic skin, natural hands with five fingers.", refs
}
func (c *Card) about() string {
	if c.About != "" {
		return c.About
	}
	n := func(v string) string {
		if t := thing(v); t != nil {
			return t.Name
		}
		return v
	}
	o := []string{}
	for _, v := range []string{c.Pose, n(c.Place), "لابسة " + n(c.Wear), c.Mood} {
		if v != "" && v != "لابسة " {
			o = append(o, v)
		}
	}
	return strings.Join(o, "، ")
}

// ---- painting, one after the other ----

type order struct {
	ask    *Prompt
	card   Card
	secret bool
	wish   string
}

var (
	queue   []order
	brush   *exec.Cmd
	brushMu sync.Mutex
	paintSt = M{}
	halt    bool
)

func painting() bool { brushMu.Lock(); defer brushMu.Unlock(); return brush != nil || len(queue) > 0 }
func stopPaint() {
	brushMu.Lock()
	defer brushMu.Unlock()
	queue = nil
	halt = true
	if brush != nil && brush.Process != nil {
		brush.Process.Kill()
	}
}
func paintView() M {
	brushMu.Lock()
	defer brushMu.Unlock()
	o := M{"left": len(queue), "on": brush != nil}
	for k, v := range paintSt {
		o[k] = v
	}
	return o
}

func paintLoop() {
	for ; ; time.Sleep(400 * time.Millisecond) {
		brushMu.Lock()
		if len(queue) == 0 || brush != nil {
			brushMu.Unlock()
			continue
		}
		o := queue[0]
		queue = queue[1:]
		halt = false
		brushMu.Unlock()
		mu.Lock()
		p, refs := o.card.picture()
		about := o.card.about()
		if o.ask != nil {
			p, refs, about = o.ask.Full, o.ask.files(), o.ask.About
		}
		if w := wish(o.wish); w != nil {
			w.State = "painting"
		}
		mu.Unlock()
		name := strconv.FormatInt(time.Now().UnixNano(), 36) + ".png"
		began := time.Now()
		err := paint(p, refs, path("الصور", name))
		brushMu.Lock()
		stopped := halt
		if err == nil {
			paintSt["seconds"] = int(time.Since(began).Seconds())
			delete(paintSt, "error")
		} else if !stopped {
			paintSt["error"] = err.Error()
			queue = nil
		}
		brushMu.Unlock()
		if err == nil {
			mu.Lock()
			if o.ask != nil && o.ask.Subject != "her" { // a room or clothes of hers: it goes among her things
				id := strings.TrimSuffix(name, ".png")
				if os.Rename(path("الصور", name), path("عالمها", name)) == nil {
					st.World = append(st.World, &Thing{ID: id, Section: o.ask.Section, Name: o.ask.About, File: name})
					save()
				}
				mu.Unlock()
				continue
			}
			c := o.card
			x := &Pic{By: "scene", ID: strings.TrimSuffix(name, ".png"), Card: c.ID, File: name, About: about, State: map[bool]string{true: "yes", false: "new"}[o.secret], Secret: o.secret, Made: &c, Wish: o.wish, At: time.Now().Unix()}
			if o.ask != nil {
				x.Ask, x.Made = o.ask.ID, nil
			}
			st.Pics = append(st.Pics, x)
			if w := wish(o.wish); w != nil {
				w.State, w.Pic = "look", x.ID
				if st.Auto {
					w.State, x.State = "ready", "given"
				}
			}
			save()
			mu.Unlock()
		} else {
			os.Remove(path("الصور", name))
			mu.Lock()
			if w := wish(o.wish); w != nil && w.State == "painting" {
				w.State, w.Why = "new", "وقف الرسم. اكبس «ارسمها كمان مرة»."
			}
			mu.Unlock()
		}
	}
}

func paint(prompt string, refs []string, out string) error {
	p := program("sd-cli")
	if p == "" {
		return say("مجلد «أدوات» ناقص. فكّ الملف المضغوط كله، وافتح البرنامج من جواه.")
	}
	for _, k := range []string{"draw", "read", "vae"} {
		if !toolReady(k) {
			return say("ملفات الرسام لسا مش كاملة. نزّلها من صفحة «التلفون والملفات».")
		}
	}
	eyeStop.Store(true)
	mouth.Lock()
	mouth.stop() // the two do not fit into eight gigabytes together
	mouth.Unlock()
	a := []string{"--diffusion-model", path("الملفات الكبيرة", "draw.gguf"), "--llm", path("الملفات الكبيرة", "read.gguf"), "--vae", path("الملفات الكبيرة", "vae.safetensors"), "--cfg-scale", "1", "--steps", "4", "--sampling-method", "euler", "--diffusion-fa", "--mmap", "--vae-tiling",
		"-t", fmt.Sprint(threads()), "-W", "640", "-H", "800", "-s", fmt.Sprint(rand.Intn(9_999_999)), "-p", prompt, "-o", out}
	tmp := path("ملفات البرنامج", "refs")
	os.RemoveAll(tmp)
	os.MkdirAll(tmp, 0o755)
	for i, r := range refs { // small copies with plain names
		f := filepath.Join(tmp, fmt.Sprintf("r%d.png", i))
		if err := shrink(r, f, 640); err != nil {
			return say("في صورة مرجعية ما بتنفتح. شيلها وحطها كمان مرة.")
		}
		a = append(a, "-r", f)
	}
	c := exec.Command(p, a...)
	c.Dir = filepath.Dir(p)
	quiet(c)
	var tail bytes.Buffer
	c.Stdout, c.Stderr = &tail, &tail
	brushMu.Lock()
	if halt {
		brushMu.Unlock()
		return say("وقف")
	}
	if err := c.Start(); err != nil {
		brushMu.Unlock()
		return say("ما قدرت أشغّل الرسام. يمكن مضاد الفيروسات مانع «أدوات». شوف «إذا علقت».")
	}
	brush = c
	brushMu.Unlock()
	err := c.Wait()
	brushMu.Lock()
	brush = nil
	brushMu.Unlock()
	writeSafe(path("ملفات البرنامج", "paint-log.txt"), tail.Bytes())
	if err != nil {
		log.Println("paint", err)
		return say("الرسام وقف. غالبًا الذاكرة ما بتكفي: سكّر المتصفح والبرامج الثانية وجرّب.")
	}
	if i, e := os.Stat(out); e != nil || i.Size() < 1000 {
		return say("الرسام خلص بدون صورة. جرّب كمان مرة.")
	}
	return nil
}

func shrink(from, to string, most int) error {
	b, err := os.ReadFile(from)
	if err != nil {
		return err
	}
	m, _, err := image.Decode(bytes.NewReader(b))
	if err != nil {
		return err
	}
	var o bytes.Buffer
	if err := png.Encode(&o, smaller(m, most)); err != nil {
		return err
	}
	return os.WriteFile(to, o.Bytes(), 0o644)
}
func smaller(m image.Image, most int) image.Image {
	b := m.Bounds()
	w, h := b.Dx(), b.Dy()
	if w <= most && h <= most {
		return m
	}
	k := float64(most) / float64(max(w, h))
	W, H := max(1, int(float64(w)*k)), max(1, int(float64(h)*k))
	o := image.NewRGBA(image.Rect(0, 0, W, H))
	for y := 0; y < H; y++ { // the average of what each point covers
		y0, y1 := b.Min.Y+y*h/H, b.Min.Y+max((y+1)*h/H, y*h/H+1)
		for x := 0; x < W; x++ {
			x0, x1 := b.Min.X+x*w/W, b.Min.X+max((x+1)*w/W, x*w/W+1)
			var r, g, bl, n uint64
			for j := y0; j < y1; j++ {
				for i := x0; i < x1; i++ {
					R, G, B, _ := m.At(i, j).RGBA()
					r, g, bl, n = r+uint64(R), g+uint64(G), bl+uint64(B), n+1
				}
			}
			i := o.PixOffset(x, y)
			o.Pix[i], o.Pix[i+1], o.Pix[i+2], o.Pix[i+3] = uint8(r/n>>8), uint8(g/n>>8), uint8(bl/n>>8), 255
		}
	}
	return o
}
func jpegOf(p string, most int) []byte {
	b, err := os.ReadFile(p)
	if err != nil {
		return nil
	}
	m, _, err := image.Decode(bytes.NewReader(b))
	if err != nil {
		return nil
	}
	var o bytes.Buffer
	jpeg.Encode(&o, smaller(m, most), &jpeg.Options{Quality: 90})
	return o.Bytes()
}

// What he drops into the window: a picture, a book, a brain.
func upload(kind string, r *http.Request) (any, error) {
	name := r.URL.Query().Get("name")
	if b, err := base64.RawURLEncoding.DecodeString(name); err == nil {
		name = string(b)
	}
	switch kind {
	case "world", "pic", "swap", "mine", "ref":
		b, err := io.ReadAll(io.LimitReader(r.Body, 60<<20))
		if err != nil {
			return nil, err
		}
		m, _, err := image.Decode(bytes.NewReader(b))
		if err != nil {
			return nil, say("هالصورة ما بتنفتح. لازم تكون JPG أو PNG. صور الآيفون HEIC احفظها JPG أول.")
		}
		var o bytes.Buffer
		jpeg.Encode(&o, smaller(m, 1600), &jpeg.Options{Quality: 92})
		id := strconv.FormatInt(time.Now().UnixNano(), 36)
		mu.Lock()
		defer mu.Unlock()
		title := cleanName(strings.TrimSuffix(name, filepath.Ext(name)))
		if kind == "swap" { // the repaired one takes the place of the old
			for _, p := range st.Pics {
				if p.ID == r.URL.Query().Get("id") {
					if err := writeSafe(path("الصور", id+".jpg"), o.Bytes()); err != nil {
						return nil, err
					}
					putAside(p.File)
					p.File = id + ".jpg"
					p.Saw = ""
					if p.By == "eye" {
						p.By, p.About = "", ""
					}
					save()
					return p, nil
				}
			}
			return nil, say("ما لقيت الصورة.")
		}
		if kind == "ref" { // only beside a prompt
			if err := writeSafe(path("ملفات البرنامج", "مرفقات", id+".jpg"), o.Bytes()); err != nil {
				return nil, err
			}
			return M{"id": "ref:" + id + ".jpg", "file": id + ".jpg", "name": title}, nil
		}
		if kind == "mine" {
			if err := writeSafe(path("صوري", id+".jpg"), o.Bytes()); err != nil {
				return nil, err
			}
			p := &Pic{ID: id, File: id + ".jpg", State: "yes", At: time.Now().Unix()}
			st.Mine = append(st.Mine, p)
			save()
			return p, nil
		}
		if kind == "pic" {
			if err := writeSafe(path("الصور", id+".jpg"), o.Bytes()); err != nil {
				return nil, err
			}
			p := &Pic{ID: id, File: id + ".jpg", About: "", State: "yes", At: time.Now().Unix()}
			if a := asked(r.URL.Query().Get("ask")); a != nil { // painted elsewhere with a prompt from here
				p.About, p.By, p.Ask = a.About, "scene", a.ID
			}
			if w := wish(r.URL.Query().Get("order")); w != nil { // the picture of an order, back from where he made it: her words for it stand under it, and it goes to her
				p.About, p.By, p.Wish = w.About, "scene", w.ID
				if p.About == "" {
					p.About = w.Text
				}
				w.Pic, w.State, w.Why, w.Later = p.ID, "ready", "", false
				if w.By != "he" && !w.Gone { // his own, and one the phone no longer waits for, go with the album
					p.State = "given"
				} else {
					w.State = "sent"
				}
			}
			st.Pics = append(st.Pics, p)
			save()
			return p, nil
		}
		if err := writeSafe(path("عالمها", id+".jpg"), o.Bytes()); err != nil {
			return nil, err
		}
		t := &Thing{ID: id, Section: r.URL.Query().Get("section"), Shelf: r.URL.Query().Get("shelf"), Name: title, File: id + ".jpg"}
		st.World = append(st.World, t)
		save()
		return t, nil
	case "book":
		b, err := io.ReadAll(io.LimitReader(r.Body, 60<<20))
		if err != nil {
			return nil, err
		}
		t := string(b)
		if strings.HasSuffix(strings.ToLower(name), ".docx") {
			if t, err = docx(b); err != nil {
				return nil, say("ملف الـWord ما بينفتح. احفظه من جديد كـ docx أو txt.")
			}
		} else if strings.HasSuffix(strings.ToLower(name), ".doc") {
			return nil, say("هاد Word قديم. افتحه واحفظه باسم docx.")
		} else if len(b) > 1 && (b[0] == 0xFF && b[1] == 0xFE) {
			t = utf16le(b[2:])
		}
		mu.Lock()
		defer mu.Unlock()
		return newBook(strings.TrimSuffix(name, filepath.Ext(name)), t), nil
	case "brain":
		mu.Lock()
		n := nextBrain()
		mu.Unlock()
		f, err := os.Create(brainFile(n))
		if err != nil {
			return nil, err
		}
		_, err = io.Copy(f, r.Body)
		f.Close()
		if err != nil {
			os.Remove(brainFile(n))
			return nil, say("ما انتسخ كامل. تأكد من المساحة.")
		}
		mu.Lock()
		defer mu.Unlock()
		_, about := trainingFile()
		if err := addBrain(n, about); err != nil {
			return nil, err
		}
		save()
		return M{"num": n}, nil
	case "report":
		b, _ := io.ReadAll(io.LimitReader(r.Body, 4<<20))
		n, _ := strconv.Atoi(r.URL.Query().Get("num"))
		return nil, writeSafe(reportFile(n), b)
	}
	return nil, say("ما بعرف هالملف.")
}
func utf16le(b []byte) string {
	o := make([]rune, 0, len(b)/2)
	for i := 0; i+1 < len(b); i += 2 {
		o = append(o, rune(b[i])|rune(b[i+1])<<8)
	}
	return string(o)
}

func init() {
	acts["thing"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		for i, t := range st.World {
			if t.ID != str(q, "id") {
				continue
			}
			if yes(q, "drop") {
				os.MkdirAll(path("نسخ احتياطية", "صور محذوفة"), 0o755)
				os.Rename(path("عالمها", t.File), path("نسخ احتياطية", "صور محذوفة", t.File))
				st.World = append(st.World[:i], st.World[i+1:]...)
			} else if yes(q, "main") {
				for _, x := range st.World {
					x.Main = x.ID == t.ID
				}
			} else {
				t.Name = strings.TrimSpace(str(q, "name"))
			}
			save()
			return nil, nil
		}
		return nil, say("ما لقيتها.")
	}
	acts["section"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		n := strings.TrimSpace(str(q, "name"))
		if n == "" {
			return nil, say("اكتب اسم القسم.")
		}
		for i, s := range st.Sections {
			if s == n {
				if yes(q, "drop") {
					for _, t := range st.World {
						if t.Section == n {
							return nil, say("القسم فيه صور. شيلها أول.")
						}
					}
					if i < 4 {
						return nil, say("هاد من الأقسام الأساسية.")
					}
					st.Sections = append(st.Sections[:i], st.Sections[i+1:]...)
					save()
				}
				return nil, nil
			}
		}
		st.Sections = append(st.Sections, n)
		save()
		return nil, nil
	}
	acts["card"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		b, _ := json.Marshal(q["card"])
		var c Card
		json.Unmarshal(b, &c)
		for _, v := range []string{c.Place, c.Wear, c.Light, c.Pose, c.Mood, c.More, c.About} {
			if notAllowed(v) {
				return nil, say("الرسام بيرسمها بلبسها دايمًا، وكبيرة. غيّر هالكلمة.")
			}
		}
		if c.Name = strings.TrimSpace(c.Name); c.Name == "" {
			c.Name = "مشهد"
		}
		for i, x := range st.Cards {
			if x.ID == c.ID {
				if yes(q, "drop") {
					st.Cards = append(st.Cards[:i], st.Cards[i+1:]...)
				} else {
					*x = c
				}
				save()
				return c, nil
			}
		}
		c.ID = strconv.FormatInt(time.Now().UnixNano(), 36)
		st.Cards = append([]*Card{&c}, st.Cards...)
		save()
		return c, nil
	}
	acts["paint"] = func(q M, r *http.Request) (any, error) {
		if yes(q, "stop") {
			stopPaint()
			return nil, nil
		}
		if program("sd-cli") == "" || !toolReady("draw") || !toolReady("read") || !toolReady("vae") {
			return nil, say("الرسام بده ملفاته أول، مرة وحدة (5.4 جيجا). نزّلها من «التلفون والملفات».")
		}
		mu.Lock()
		cards := []Card{}
		for _, x := range st.Cards {
			cards = append(cards, *x)
		}
		mu.Unlock()
		brushMu.Lock()
		defer brushMu.Unlock()
		delete(paintSt, "error")
		if yes(q, "surprise") {
			rand.Shuffle(len(cards), func(i, j int) { cards[i], cards[j] = cards[j], cards[i] })
			for i := 0; i < max(num(q, "count"), 1) && len(cards) > 0; i++ {
				queue = append(queue, order{card: cards[i%len(cards)], secret: true})
			}
			return nil, nil
		}
		for _, c := range cards {
			for i := 0; c.ID == str(q, "card") && i < max(num(q, "count"), 1); i++ {
				queue = append(queue, order{card: c})
			}
		}
		return nil, nil
	}
	acts["mine"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		for i, p := range st.Mine {
			if p.ID != str(q, "id") {
				continue
			}
			if yes(q, "drop") {
				os.MkdirAll(path("نسخ احتياطية", "صور محذوفة"), 0o755)
				os.Rename(path("صوري", p.File), path("نسخ احتياطية", "صور محذوفة", p.File))
				st.Mine = append(st.Mine[:i], st.Mine[i+1:]...)
			} else {
				p.About, p.By = strings.TrimSpace(str(q, "about")), "me"
				if p.About == "" {
					p.By, p.Saw = "", ""
				}
			}
			save()
			return nil, nil
		}
		return nil, say("ما لقيتها.")
	}
	acts["pic"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		for i, p := range st.Pics {
			if p.ID != str(q, "id") {
				continue
			}
			if yes(q, "drop") {
				putAside(p.File)
				st.Pics = append(st.Pics[:i], st.Pics[i+1:]...)
			} else {
				if v, ok := q["about"].(string); ok {
					if notAllowed(v) {
						return nil, say("غيّر الوصف.")
					}
					p.About, p.By = strings.TrimSpace(v), "me"
					if p.About == "" {
						p.By, p.Saw = "", "" // left empty, her eyes are asked again
					}
				}
				if v, ok := q["yes"].(bool); ok {
					p.State = map[bool]string{true: "yes", false: "off"}[v]
				}
				if v, ok := q["secret"].(bool); ok {
					p.Secret = v
				}
			}
			save()
			return nil, nil
		}
		return nil, say("ما لقيتها.")
	}
}
