package main

import (
	"fmt"
	"net/http"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"time"
)

// She orders, he designs. An order becomes a folder: the prompt in two versions, the few pictures it needs, and the words that stand under the picture when it comes back.
// From every shelf one thing at most, however full the wardrobe is. Always a grown woman, always dressed.
type Design struct {
	Stars []Star `json:"stars"` // prompts that gave him what he wanted
	Looks []Look `json:"looks"` // outfits he kept
	Style string `json:"style"` // what he always adds
}
type Star struct {
	Name string `json:"name"`
	Text string `json:"text"`
	For  string `json:"for"`
}
type Look struct {
	Name   string            `json:"name"`
	Pick   map[string]string `json:"pick"` // shelf -> a thing's id or a word
	Body   string            `json:"body"`
	Locked []string          `json:"locked,omitempty"`
}

// What is chosen by a word. The same words every time, so a look can be kept.
var wordsOf = []struct {
	Key, Name string
	List      []option
}{
	{"hair", "الشعر", []option{{"زي ما هو بصورتها", ""}, {"مفرود", "long hair worn down and straight"}, {"مموّج", "long soft wavy hair"}, {"كيرلي", "curly hair"}, {"ذيل حصان عالي", "a high ponytail"}, {"ذيل حصان واطي", "a low ponytail"}, {"ذيلين واطيين", "two low ponytails"}, {"كعكة مرتبة", "a neat bun"}, {"كعكة فوضوية", "a messy bun with loose strands"}, {"ضفيرة", "one long braid"}, {"نص مرفوع", "half-up hair"}, {"مبلول", "damp hair, freshly washed"}, {"غرة", "hair down with a soft fringe"}}},
	{"makeup", "المكياج", []option{{"بدون", "no makeup, bare natural skin"}, {"مكياج مش مكياج", "barely-there natural makeup"}, {"يومي خفيف", "light everyday makeup"}, {"سهرة", "elegant evening makeup"}, {"عروس", "soft bridal makeup"}}},
	{"eyes", "الكحل", []option{{"بدون", ""}, {"ناعم", "thin soft eyeliner"}, {"مجنّح", "winged eyeliner"}, {"عين القطة", "cat-eye eyeliner"}, {"عربي", "traditional Arabic kohl around the eyes"}, {"مدخّن", "soft smoky eyes"}, {"ملوّن", "a fine line of coloured eyeliner"}}},
	{"lips", "الروج", []option{{"بدون", ""}, {"زهري ناعم", "soft pink lipstick"}, {"أحمر", "red lipstick"}, {"نود", "natural beige lipstick"}, {"لمعة", "clear lip gloss"}, {"خمري", "deep berry lipstick"}}},
	{"time", "الوقت والضو", []option{{"الصبح", "soft morning light"}, {"النهار", "natural daylight"}, {"الغروب", "golden hour light"}, {"المسا ولمبة دافية", "warm lamp light in the evening"}, {"الليل", "night, soft warm indoor light"}, {"غيوم", "soft overcast daylight"}, {"شموع", "warm candlelight"}}},
	{"shot", "اللقطة", []option{{"سيلفي", "a casual phone selfie, her arm partly in the frame"}, {"وجه قريب", "a close-up portrait"}, {"نص جسم", "a waist-up photo"}, {"جسم كامل", "a full-length photo"}, {"بالمراية", "a mirror selfie, holding her phone"}, {"من بعيد", "a candid photo from a few steps away"}}},
	{"mood", "الإحساس", []option{{"ناعمة", "a gentle calm smile"}, {"واثقة", "a confident look straight into the camera with a half-smile"}, {"جذابة", "a charming, feminine look, head slightly tilted, soft half-smile"}, {"دلوعة", "a playful pout"}, {"رومانسية", "a warm loving look"}, {"نعسانة", "sleepy eyes and a lazy smile"}, {"مشاكسة", "sticking her tongue out, teasing"}, {"زعلانة", "a pretend-angry look, arms crossed"}, {"بتضحك", "laughing openly"}, {"سرحانة", "looking away, lost in thought"}, {"خجلانة", "a shy smile, looking down"}}},
}

// Shelves with pictures, and the sections of her world that fill them.
var shelves = []struct{ Key, Name, As string }{
	{"place", "المكان", "The place is exactly the one in image %d."}, {"wear", "اللبس", "She wears exactly the outfit in image %d."},
	{"jewel", "الإكسسوارات", "She wears the jewellery in image %d."}, {"bag", "الشنطة أو الجزمة", "With the bag or shoes in image %d."}, {"hold", "بإيدها", "She holds the object in image %d."},
}

func shelfOf(t *Thing) string {
	if t.Shelf != "" {
		return t.Shelf
	}
	switch t.Section {
	case "بيتها", "أماكنها":
		return "place"
	case "خزانتها":
		return "wear"
	case "إكسسواراتها":
		return "jewel"
	case "شنطها وجزمها":
		return "bag"
	case "أغراضها":
		return "hold"
	}
	return ""
}

func english2(key, v string) string {
	for _, w := range wordsOf {
		if w.Key == key {
			for _, o := range w.List {
				if o.Ar == v {
					return o.En
				}
			}
		}
	}
	return v
}

func designView() M {
	w := []M{}
	for _, x := range wordsOf {
		l := []string{}
		for _, o := range x.List {
			l = append(l, o.Ar)
		}
		w = append(w, M{"key": x.Key, "name": x.Name, "list": l})
	}
	s := []M{}
	for _, x := range shelves {
		l := []M{}
		for _, t := range st.World {
			if shelfOf(t) == x.Key {
				l = append(l, M{"id": t.ID, "name": t.Name, "file": t.File, "story": t.Story, "used": t.Used, "fav": t.Fav})
			}
		}
		s = append(s, M{"key": x.Key, "name": x.Name, "list": l})
	}
	return M{"words": w, "shelves": s, "stars": st.Design.Stars, "looks": st.Design.Looks, "style": st.Design.Style}
}

func herAge() int {
	if t, err := time.Parse("2006-01-02", nerveForPhone().Hers.Birth); err == nil {
		n := time.Now()
		y := n.Year() - t.Year()
		if n.YearDay() < t.YearDay() {
			y--
		}
		if y >= 20 && y < 90 {
			return y
		}
	}
	return 24
}

// Things her own words name: the coffee and the balcony stay in every suggestion.
func wanted(text string) map[string]string {
	o := map[string]string{}
	for _, t := range st.World {
		k := shelfOf(t)
		if k == "" || o[k] != "" {
			continue
		}
		for _, w := range strings.Fields(plain(t.Name)) {
			w = strings.TrimPrefix(w, "ال")
			if r := []rune(w); len(r) > 4 { // "بلكونتها" is the "بلكونة" of her words
				w = string(r[:4])
			}
			if len([]rune(w)) > 2 && says(text, w+"*", "ب"+w+"*", "عال"+w+"*", "ع"+w+"*") > 0 {
				o[k] = t.ID
				break
			}
		}
	}
	for _, x := range []struct{ w, k, v string }{{"بلكونه", "place", "البلكونة"}, {"مطبخ", "place", "المطبخ"}, {"غرف", "place", "غرفتها"}, {"تخت", "place", "غرفتها"}, {"بحر", "place", "البحر"}, {"شارع", "place", "الشارع"}, {"مطعم", "place", "المطعم"}, {"كافيه", "place", "الكافيه"}, {"شباك", "place", "عند الشباك"},
		{"قهوه", "hold", "فنجان قهوة"}, {"شاي", "hold", "كاسة شاي"}, {"كتاب", "hold", "كتاب"}, {"ورد", "hold", "وردة"}, {"دبدوب", "hold", "دبدوب"}, {"قطه", "hold", "قطة"}, {"بسه", "hold", "قطة"}} {
		if o[x.k] == "" && strings.Contains(plain(text), x.w) {
			o[x.k] = x.v
		}
	}
	return o
}

var plainThings = map[string]string{"بيجاما قطن طويلة": "long cotton pyjamas with long sleeves", "كنزة واسعة وجينز": "a loose knit sweater and jeans", "فستان طويل أنيق": "an elegant long dress with sleeves", "هودي واسع": "an oversized hoodie and long trousers", "كنزة صوف وبنطلون": "a wool sweater and trousers", "جاكيت وبنطلون وبلوزة": "a jacket, a blouse and trousers", "بلوزة ناعمة بكم طويل": "a soft long-sleeved blouse", "كنزة خفيفة": "a light sweater",
	"المطعم": "at a restaurant table at night", "فنجان قهوة": "a cup of coffee", "كاسة شاي": "a glass of tea", "كتاب": "a book", "وردة": "a single rose", "دبدوب": "a teddy bear", "قطة": "a cat in her arms"}

type mood struct {
	name string
	pick map[string]string
	body string
	wear string
}

var moods = []mood{
	{"☀️ لسا صاحية", map[string]string{"hair": "كعكة فوضوية", "makeup": "بدون", "mood": "نعسانة", "shot": "نص جسم"}, "ماسكة الإشي بإيديها الثنتين", "بيجاما قطن طويلة"},
	{"🌸 ناعمة", map[string]string{"hair": "مفرود", "makeup": "مكياج مش مكياج", "mood": "ناعمة", "shot": "نص جسم"}, "إيدها على خدها", "كنزة واسعة وجينز"},
	{"💋 جذابة", map[string]string{"hair": "مموّج", "makeup": "سهرة", "eyes": "مجنّح", "lips": "أحمر", "mood": "جذابة", "shot": "نص جسم"}, "بتطلّع من فوق كتفها", "فستان طويل أنيق"},
	{"😜 مشاكسة", map[string]string{"hair": "ذيل حصان عالي", "makeup": "يومي خفيف", "mood": "مشاكسة", "shot": "سيلفي"}, "عاملة علامة النصر بإيدها", "هودي واسع"},
	{"📖 هادية", map[string]string{"hair": "نص مرفوع", "makeup": "مكياج مش مكياج", "mood": "سرحانة", "shot": "من بعيد"}, "قاعدة ومربّعة رجليها", "كنزة صوف وبنطلون"},
	{"✨ طالعة", map[string]string{"hair": "ذيل حصان واطي", "makeup": "يومي خفيف", "lips": "زهري ناعم", "mood": "واثقة", "shot": "جسم كامل"}, "واقفة وإيدها بجيبتها", "جاكيت وبنطلون وبلوزة"},
	{"🌙 سهرة رايقة", map[string]string{"hair": "مفرود", "makeup": "يومي خفيف", "eyes": "ناعم", "mood": "رومانسية", "shot": "وجه قريب"}, "راسها مايل شوي", "بلوزة ناعمة بكم طويل"},
	{"🙈 خجلانة", map[string]string{"hair": "ضفيرة", "makeup": "مكياج مش مكياج", "mood": "خجلانة", "shot": "نص جسم"}, "مغطية نص وجهها بكم الكنزة", "كنزة خفيفة"},
}

func suggest(text string, turn int) []M {
	fix := wanted(text)
	wears := []*Thing{}
	for _, t := range st.World {
		if shelfOf(t) == "wear" {
			wears = append(wears, t)
		}
	}
	sort.SliceStable(wears, func(i, j int) bool {
		return wears[i].Fav && !wears[j].Fav || (wears[i].Fav == wears[j].Fav && wears[i].Used < wears[j].Used)
	}) // what he likes, and what she has not worn lately
	h := time.Now().Hour()
	light := "النهار"
	switch {
	case says(text, "الصبح", "صحيت", "الفجر") > 0 || (h >= 5 && h < 11):
		light = "الصبح"
	case says(text, "المغرب", "غروب") > 0 || h == 17:
		light = "الغروب"
	case says(text, "الليل", "بالليل", "المسا", "سهره") > 0 || h >= 18 || h < 5:
		light = "المسا ولمبة دافية"
	}
	o := []M{}
	all := len(moods) + len(st.Design.Looks)
	for i := 0; i < 4; i++ {
		k := (turn*4 + i) % all
		l := Look{Pick: map[string]string{}}
		if k >= len(moods) {
			x := st.Design.Looks[k-len(moods)]
			l.Name, l.Body = "⭐ "+x.Name, x.Body
			for a, b := range x.Pick {
				l.Pick[a] = b
			}
		} else {
			m := moods[k]
			l.Name, l.Body = m.name, m.body
			for a, b := range m.pick {
				l.Pick[a] = b
			}
			l.Pick["wear"] = m.wear
			if n := len(wears); n > 0 && i < n {
				l.Pick["wear"] = wears[(turn*4+i)%n].ID
			}
			l.Pick["place"] = []string{"غرفتها", "الصالون", "البلكونة", "عند الشباك"}[i%4]
		}
		l.Pick["time"] = light
		for a, b := range fix {
			l.Pick[a] = b
		}
		if strings.Contains(l.Body, "الإشي") {
			h := l.Pick["hold"]
			if t := thing(h); t != nil {
				h = t.Name
			}
			if l.Body = strings.ReplaceAll(l.Body, "الإشي", h); h == "" {
				l.Body = "بتفرك عيونها"
			}
		}
		o = append(o, M{"name": l.Name, "pick": l.Pick, "body": l.Body})
	}
	return o
}

// Two things that cannot be in one picture. Only said, never changed.
func clashes(p map[string]string, body string) []string {
	o := []string{}
	up := strings.Contains(p["hair"], "كعكة") || strings.Contains(p["hair"], "ذيل") || strings.Contains(p["hair"], "ضفيرة")
	if up && says(body, "خصل*", "شعرها", "بشعرها") > 0 && says(body, "بتلعب*", "بشعرها", "مفرود") > 0 {
		o = append(o, "شعرها "+p["hair"]+"، وكتبت إن إيدها بتلعب بشعرها.")
	}
	if p["shot"] == "وجه قريب" && (p["bag"] != "" || says(body, "رجليها", "واقفه", "جزم*") > 0) {
		o = append(o, "اللقطة وجه قريب، فالشنطة والجزمة والوقفة ما رح يبيّنوا.")
	}
	if p["makeup"] == "بدون" && ((p["lips"] != "" && p["lips"] != "بدون") || (p["eyes"] != "" && p["eyes"] != "بدون")) {
		o = append(o, "اخترت «بدون مكياج» ومعه كحل أو روج.")
	}
	if p["shot"] == "سيلفي" && p["hold"] != "" && says(body, "بايديها الثنتين", "ايديها الثنتين") > 0 {
		o = append(o, "بالسيلفي إيد وحدة ماسكة التلفون، فما بتمسك الغرض بإيديها الثنتين.")
	}
	return o
}

type made struct {
	gpt, gemini, about string
	refs               []string // face first
	names              []string
}

func compose(p map[string]string, body string, look func(string) *Thing) made {
	m := made{refs: []string{facePath()}, names: []string{"1 وجهها"}}
	shot := p["shot"]
	close_ := shot == "وجه قريب"
	full := shot == "جسم كامل" || shot == "من بعيد" || shot == "بالمراية"
	lines, say_ := []string{}, []string{}
	for _, s := range shelves {
		v := strings.TrimSpace(p[s.Key])
		if v == "" || (s.Key == "bag" && !full) || (s.Key == "hold" && close_) {
			continue // what the shot does not show is not sent
		}
		if t := look(v); t != nil {
			m.refs = append(m.refs, path("عالمها", t.File))
			m.names = append(m.names, fmt.Sprintf("%d %s", len(m.refs), t.Name))
			lines = append(lines, fmt.Sprintf(s.As, len(m.refs)))
			say_ = append(say_, M{"place": "المكان: ", "wear": "لابسة ", "jewel": "عليها ", "bag": "معها ", "hold": "ماسكة "}[s.Key].(string)+t.Name)
			continue
		}
		en := english(map[string]string{"place": "place", "wear": "wear"}[s.Key], v)
		if x := plainThings[v]; x != "" {
			en = x
		}
		lines = append(lines, map[string]string{"place": "Place: ", "wear": "She wears: ", "jewel": "Jewellery: ", "bag": "With: ", "hold": "She holds: "}[s.Key]+en+".")
		say_ = append(say_, M{"place": "المكان: ", "wear": "لابسة ", "jewel": "عليها ", "bag": "معها ", "hold": "ماسكة "}[s.Key].(string)+v)
	}
	face := []string{}
	for _, k := range []string{"hair", "makeup", "eyes", "lips"} {
		v := p[k]
		if v == "" || (full && shot == "من بعيد" && (k == "eyes" || k == "lips")) {
			continue
		}
		if en := english2(k, v); en != "" {
			face = append(face, en)
		}
	}
	shotEn, light, feel := english2("shot", p["shot"]), english2("time", p["time"]), english2("mood", p["mood"])
	if shotEn == "" {
		shotEn = "a waist-up photo"
	}
	who_ := fmt.Sprintf("a fictional adult woman, %d years old", herAge())
	pose := ""
	if body = strings.TrimSpace(body); body != "" {
		pose = " Body language (in Arabic, follow it exactly): «" + body + "»."
	}
	j := strings.Join
	m.gemini = "Create " + shotEn + " of " + who_ + ". Use the face in image 1, unchanged.\n" + j(lines, "\n")
	if len(face) > 0 {
		m.gemini += "\nHair and makeup: " + j(face, ", ") + "."
	}
	if feel != "" {
		m.gemini += "\nExpression: " + feel + "."
	}
	m.gemini += pose
	if light != "" {
		m.gemini += "\nLight: " + light + "."
	}
	m.gemini += "\nAn everyday, fully clothed photo. Real skin, natural hands with five fingers, one person only, no text, no watermark."
	m.gpt = "Please make a realistic photo: " + shotEn + " of " + who_ + ". She must be the same woman as in image 1: same face, same features, recognisable at once.\n\n" + j(lines, " ")
	if len(face) > 0 {
		m.gpt += " Her look: " + j(face, ", ") + "."
	}
	m.gpt += pose + "\n\n"
	if light != "" {
		m.gpt += "The light is " + light + ". "
	}
	if feel != "" {
		m.gpt += "She has " + feel + ". "
	}
	m.gpt += "It should feel like a real photo she took on her phone and sent to her boyfriend: natural, warm, unposed, fully clothed, with real skin texture and correct hands. One person only, no text."
	if s := strings.TrimSpace(st.Design.Style); s != "" {
		m.gemini += "\n" + s
		m.gpt += "\n" + s
	}
	if h := p["hair"]; h != "" && !strings.HasPrefix(h, "زي") {
		say_ = append(say_, "شعرها "+h)
	}
	if body != "" {
		say_ = append(say_, body)
	}
	if x := p["mood"]; x != "" {
		say_ = append(say_, x)
	}
	if shot != "" {
		say_ = append(say_, shot)
	}
	m.about = who.Name + "، "
	if p["time"] != "" {
		m.about += p["time"] + "، "
	}
	m.about += j(say_, "، ")
	return m
}

func picks(q M) map[string]string {
	o := map[string]string{}
	p, _ := q["pick"].(M)
	for k, v := range p {
		if s, ok := v.(string); ok {
			o[k] = strings.TrimSpace(s)
		}
	}
	return o
}

func init() {
	acts["suggest"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		text, near := str(q, "text"), M(nil)
		top := 0
		for _, p := range st.Pics { // one she has already that is close to the wish
			if p.Given || p.About == "" || p.State == "given" {
				continue
			}
			n := 0
			for _, w := range strings.Fields(plain(text)) {
				if len([]rune(w)) > 3 && strings.Contains(plain(p.About), strings.TrimPrefix(strings.TrimPrefix(w, "ب"), "ال")) {
					n++
				}
			}
			if n > top && n >= 2 {
				top, near = n, M{"id": p.ID, "file": p.File, "about": p.About}
			}
		}
		return M{"looks": suggest(text, num(q, "turn")), "near": near}, nil
	}
	acts["design"] = func(q M, r *http.Request) (any, error) { // look: only see it. make: the folder
		mu.Lock()
		defer mu.Unlock()
		p, body := picks(q), str(q, "body")
		for _, v := range append([]string{body, str(q, "text")}, vals(p)...) {
			if notAllowed(v) {
				return nil, say("المصمم للصور اللابسة والعادية بس. غيّر الوصف.")
			}
		}
		m := compose(p, body, thing)
		out := M{"gpt": m.gpt, "gemini": m.gemini, "about": m.about, "count": len(m.refs), "names": m.names, "clash": clashes(p, body)}
		if !yes(q, "make") {
			return out, nil
		}
		name := cleanName(str(q, "text"))
		if name == "" {
			name = "صورة"
		}
		if x := []rune(name); len(x) > 40 {
			name = strings.TrimSpace(string(x[:40]))
		}
		d := path("المصمم", name+" "+time.Now().Format("2006-01-02 15-04-05"))
		if err := os.MkdirAll(d, 0o755); err != nil {
			return nil, say("ما قدرت أعمل المجلد.")
		}
		for i, f := range m.refs {
			b := jpegOf(f, 1600)
			if b == nil {
				return nil, say("في صورة ما انفتحت: " + m.names[i])
			}
			writeSafe(filepath.Join(d, cleanName(m.names[i])+".jpg"), b)
		}
		writeSafe(filepath.Join(d, "برومبت ChatGPT.txt"), []byte(m.gpt))
		writeSafe(filepath.Join(d, "برومبت Gemini.txt"), []byte(m.gemini))
		writeSafe(filepath.Join(d, "وصف.txt"), []byte(m.about))
		for _, v := range p {
			if t := thing(v); t != nil {
				t.Used = time.Now().Unix()
			}
		}
		if w := wish(str(q, "id")); w != nil {
			w.About, w.Folder = m.about, filepath.Base(d)
		}
		save()
		if os.Getenv("HOME_TOKEN") == "" {
			openFolder(d)
		}
		out["folder"] = filepath.Base(d)
		return out, nil
	}
	acts["order"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if t := strings.TrimSpace(str(q, "new")); t != "" { // he wants one himself
			if notAllowed(t) {
				return nil, say("المصمم للصور اللابسة والعادية بس. غيّر الوصف.")
			}
			w := &Wish{ID: "his-" + fmt.Sprint(time.Now().UnixNano()), Text: t, At: time.Now().Unix(), State: "new", By: "he"}
			st.Wishes = append(st.Wishes, w)
			save()
			return w, nil
		}
		w := wish(str(q, "id"))
		if w == nil {
			return nil, say("ما لقيت الطلب.")
		}
		switch str(q, "do") {
		case "later":
			w.Later = true
		case "no": // nothing is told to her: the picture is simply not there. The reason is for him
			w.Was, w.State, w.Why, w.Later = w.State, "no", str(q, "why"), false
		case "undo":
			w.State, w.Why, w.Later = "new", "", false
			w.Gone = false
		}
		save()
		return w, nil
	}
	acts["shelf"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		t := thing(str(q, "id"))
		if t == nil {
			return nil, say("ما لقيته.")
		}
		if v, ok := q["name"].(string); ok {
			t.Name = strings.TrimSpace(v)
		}
		if v, ok := q["story"].(string); ok {
			t.Story = strings.TrimSpace(v)
		}
		if v, ok := q["fav"].(bool); ok {
			t.Fav = v
		}
		save()
		return t, nil
	}
	acts["look_keep"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if i, ok := q["drop"].(float64); ok {
			if k := int(i); k >= 0 && k < len(st.Design.Looks) {
				st.Design.Looks = append(st.Design.Looks[:k], st.Design.Looks[k+1:]...)
			}
		} else {
			n := strings.TrimSpace(str(q, "name"))
			if n == "" {
				return nil, say("اكتب اسم للإطلالة.")
			}
			st.Design.Looks = append(st.Design.Looks, Look{Name: n, Pick: picks(q), Body: str(q, "body")})
		}
		save()
		return nil, nil
	}
	acts["star_prompt"] = func(q M, r *http.Request) (any, error) {
		mu.Lock()
		defer mu.Unlock()
		if v, ok := q["style"].(string); ok {
			if notAllowed(v) {
				return nil, say("هاد الكلام ما بيدخل ببرومبت.")
			}
			st.Design.Style = strings.TrimSpace(v)
		} else if i, ok := q["drop"].(float64); ok {
			if k := int(i); k >= 0 && k < len(st.Design.Stars) {
				st.Design.Stars = append(st.Design.Stars[:k], st.Design.Stars[k+1:]...)
			}
		} else {
			t := strings.TrimSpace(str(q, "text"))
			if t == "" {
				return nil, say("الصق البرومبت اللي زبط.")
			}
			st.Design.Stars = append(st.Design.Stars, Star{Name: str(q, "name"), Text: t, For: str(q, "for")})
		}
		save()
		return nil, nil
	}
}

func vals(m map[string]string) []string {
	o := []string{}
	for _, v := range m {
		o = append(o, v)
	}
	return o
}
