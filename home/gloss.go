package main

import (
	"regexp"
	"strings"
)

// The reader is small and trips over Palestinian words, colours above all. So the known ones are given to it with their meaning beside them,
// and afterwards every part it wrote is held against his own words: what he did not say goes out, and a wrong colour is put right.

var tints = map[string]string{"احمر": "red", "حمرا": "red", "حمراء": "red", "ازرق": "blue", "زرقا": "blue", "زرقاء": "blue", "اخضر": "green", "خضرا": "green", "خضراء": "green", "اصفر": "yellow", "صفرا": "yellow", "صفراء": "yellow", "ابيض": "white", "بيضا": "white", "بيضاء": "white", "اسود": "black", "سودا": "black", "سوداء": "black", "بني": "brown", "بنيه": "brown", "برتقالي": "orange", "برتقاليه": "orange", "زهري": "pink", "زهريه": "pink", "وردي": "pink", "ورديه": "pink", "موف": "purple", "بنفسجي": "purple", "بنفسجيه": "purple", "ليلكي": "lilac", "سكني": "grey", "رمادي": "grey", "رماديه": "grey", "بيج": "beige", "كحلي": "navy blue", "كحليه": "navy blue", "سماوي": "sky blue", "تركواز": "turquoise", "فيروزي": "turquoise", "نبيتي": "burgundy", "خمري": "burgundy", "ذهبي": "golden", "فضي": "silver", "زيتي": "olive green"}
var things = map[string]string{"كنزه": "sweater", "بلوزه": "blouse", "تنوره": "skirt", "بنطلون": "trousers", "جينز": "jeans", "قميص": "shirt", "تيشيرت": "t-shirt", "فستان": "dress", "ثوب": "embroidered Palestinian dress", "عبايه": "abaya", "كندره": "shoes", "كنادر": "shoes", "بوط": "boots", "صندل": "sandals", "لفحه": "scarf", "شال": "shawl", "طاقيه": "beanie hat", "جاكيت": "jacket", "معطف": "coat", "بيجاما": "pajamas", "هودي": "hoodie", "طقم": "outfit", "مريول": "apron", "شنطه": "bag", "حلق": "earrings", "سنسال": "necklace", "نظارات": "glasses", "نظاره": "glasses", "ساعه": "watch",
	"تخت": "bed", "كنبايه": "sofa", "كنبه": "sofa", "برداي": "curtain", "بردايه": "curtain", "برادي": "curtains", "سجاده": "rug", "خزانه": "wardrobe", "مرايه": "mirror", "شباك": "window", "بلكونه": "balcony", "بلكون": "balcony", "سطح": "rooftop", "مطبخ": "kitchen", "صالون": "living room", "غرفه": "room", "حمام": "bathroom", "درج": "stairs", "طاوله": "table", "كرسي": "chair", "سياره": "car", "حاره": "neighborhood street", "شارع": "street", "سوق": "market", "بحر": "sea", "شط": "beach", "جبل": "mountain", "حديقه": "garden", "جنينه": "garden", "مقهى": "cafe", "كافيه": "cafe", "مكتبه": "bookshop", "شغل": "work",
	"كاسه": "glass", "شاي": "tea", "فنجان": "small cup", "قهوه": "coffee", "كتاب": "book", "ورد": "flowers", "ورده": "a rose", "بسه": "cat", "قطه": "cat", "كلب": "dog", "شمسيه": "umbrella", "تلفون": "phone",
	"شتا": "rain", "مطر": "rain", "غيم": "clouds", "تلج": "snow", "ثلج": "snow", "مغرب": "sunset", "غروب": "sunset", "عصر": "late afternoon", "صبح": "morning", "ظهر": "noon", "ليل": "night", "عتمه": "dark", "ضو": "light", "شمس": "sun", "شموع": "candles",
	"بتضحك": "laughing", "مبتسمه": "smiling", "مبسوطه": "happy", "زعلانه": "sad", "سرحانه": "lost in thought", "نعسانه": "sleepy", "مستحيه": "shy", "خجلانه": "shy", "قاعده": "sitting", "واقفه": "standing", "متكيه": "leaning", "ماشيه": "walking", "نايمه": "lying down asleep", "ماسكه": "holding", "لابسه": "wearing", "بتقرا": "reading", "بتطبخ": "cooking", "بتشرب": "drinking", "بتكتب": "writing", "بتطلع": "looking", "صاحيه": "awake", "شعرها": "her hair", "مربوط": "tied up", "مفتوح": "let down", "مفرود": "let down", "جديله": "braid", "سيلفي": "selfie", "من قريب": "close-up", "من بعيد": "from a distance", "كاسه شاي": "glass of tea", "كاسه مي": "glass of water", "فنجان قهوه": "cup of coffee", "غرفه نوم": "bedroom", "غرفه النوم": "bedroom", "وقت المغرب": "sunset", "وقت الغروب": "sunset", "وقت العصر": "late afternoon", "ضو الصبح": "morning light", "ضو الشمس": "sunlight", "ورق شجر": "leaves",
	"طويل": "long", "طويله": "long", "قصير": "short", "قصيره": "short", "صغير": "small", "صغيره": "small", "كبير": "big", "كبيره": "big", "واسع": "loose", "واسعه": "loose", "مخطط": "striped", "مخططه": "striped", "مورد": "floral", "مورده": "floral", "صوف": "wool", "خشب": "wood", "جلد": "leather"}

func bare(w string) []string { // the word, and the word without what is glued to its beginning
	o := []string{w}
	for _, p := range []string{"وال", "بال", "عال", "هال", "وعال", "وبال", "لل", "ال", "و", "ب", "ع"} {
		if r, ok := strings.CutPrefix(w, p); ok && len([]rune(r)) > 1 {
			o = append(o, r)
		}
	}
	return o
}
func meaning(w string) (string, bool) { // what it means, and whether it is a colour
	for _, x := range bare(plain(w)) {
		if e := tints[x]; e != "" {
			return e, true
		}
		if e := things[x]; e != "" {
			return e, false
		}
	}
	return "", false
}

var arWord = regexp.MustCompile(`[\p{Arabic}\p{Mn}]+`)

type word struct{ ar, en, kind string } // kind: color, how, do, thing; empty when it is not known

func kindOf(en string, color bool) string {
	switch {
	case color:
		return "color"
	case regexp.MustCompile(`^(long|short|small|big|loose|striped|floral|wool|wood|leather|tied up|let down)$`).MatchString(en):
		return "how"
	case strings.HasSuffix(strings.Fields(en)[0], "ing") || en == "lost in thought" || en == "happy" || en == "sad" || en == "sleepy" || en == "shy" || en == "awake":
		if en != "living room" {
			return "do"
		}
	}
	return "thing"
}
func words_(t string) []word { // his text in order, two words together where they mean one thing
	o, l := []word{}, arWordOrMark.FindAllString(t, -1)
	for i := 0; i < len(l); i++ {
		if i+1 < len(l) {
			for _, x := range bare(plain(l[i])) {
				if e := things[x+" "+plain(l[i+1])]; e != "" {
					o = append(o, word{l[i] + " " + l[i+1], e, "thing"})
					i++
					goto next
				}
			}
		}
		if e, c := meaning(l[i]); e != "" {
			o = append(o, word{l[i], e, kindOf(e, c)})
		} else {
			o = append(o, word{l[i], "", ""})
		}
	next:
	}
	return o
}

var arWordOrMark = regexp.MustCompile(`[\p{Arabic}\p{Mn}]*[\p{L}\p{Mn}]+|[0-9a-zA-Z-]+|[،,.؟!]`)

func glossed(t string) string {
	o := []string{}
	for _, w := range words_(t) {
		if w.en != "" {
			w.ar += " (" + w.en + ")"
		}
		o = append(o, w.ar)
	}
	return strings.Join(o, " ")
}

type bit struct{ ar, en, head, kind string }

// The plain things in his text, each with its own colour: «white bed», «holding glass of tea».
func bits(t string) []bit {
	o, l := []bit{}, words_(t)
	for i := 0; i < len(l); i++ {
		w := l[i]
		if w.kind != "thing" && w.kind != "do" || w.en == "wearing" {
			continue
		}
		b := bit{w.ar, w.en, w.en, w.kind}
		if w.kind == "do" {
			if i+1 < len(l) && l[i+1].kind == "thing" && !strings.HasPrefix(l[i+1].ar, "بال") && !strings.HasPrefix(l[i+1].ar, "عال") && regexp.MustCompile("^(holding|reading|drinking|cooking|writing)$").MatchString(w.en) {
				b.ar, b.en = b.ar+" "+l[i+1].ar, b.en+" "+l[i+1].en
				i++
			}
			o = append(o, b)
			continue
		}
		before, after := "", ""
		for i+1 < len(l) && (l[i+1].kind == "color" || l[i+1].kind == "how") {
			i++
			b.ar += " " + l[i].ar
			if l[i].en == "tied up" || l[i].en == "let down" {
				after += " " + l[i].en
			} else {
				before = before + l[i].en + " "
			}
		}
		b.en = before + b.en + after
		o = append(o, b)
	}
	return o
}

var wearable = regexp.MustCompile(`(sweater|blouse|skirt|trousers|jeans|shirt|dress|abaya|shoes|boots|sandals|scarf|shawl|hat|jacket|coat|pajamas|hoodie|outfit|apron|earrings|necklace|glasses|watch)$`)
var rooms = regexp.MustCompile(`(window|balcony|rooftop|kitchen|room|bathroom|stairs|car|street|market|sea|beach|mountain|garden|cafe|bookshop|work)$`)
var lit = regexp.MustCompile(`(rain|clouds|snow|sunset|afternoon|morning|noon|night|dark|light|sun|candles)$`)
var sight_ = regexp.MustCompile(`(selfie|close-up|distance)$`)

func (a *Prompt) has(role string) bool {
	for _, r := range a.Refs {
		if r.Role == role {
			return true
		}
	}
	return false
}
func (a *Prompt) add(key string, b bit) {
	for i := range a.Got {
		if a.Got[i].Key == key {
			a.Got[i].En += ", " + b.en
			a.Got[i].Ar += "، " + b.ar
			return
		}
	}
	a.Got = append(a.Got, Got{key, b.en, b.ar})
}

// What it left out or mixed up is put back from the plain words.
func (a *Prompt) complete() {
	all := func() string {
		o := ""
		for _, g := range a.Got {
			o += " | " + strings.ToLower(g.En)
		}
		return o
	}
	for _, b := range bits(a.Text) {
		has, stem := all(), b.head
		if b.kind == "do" {
			stem = b.head[:min(len(b.head), 5)]
		}
		if i := strings.LastIndex(b.head, " "); i > 0 && b.kind == "thing" && !strings.Contains(b.head, " of ") {
			stem = b.head[i+1:]
		}
		there := func(x string) bool { return regexp.MustCompile(`\b` + regexp.QuoteMeta(x)).MatchString(has) }
		if b.kind == "thing" {
			there = func(x string) bool { return regexp.MustCompile(`\b` + regexp.QuoteMeta(x) + `s?\b`).MatchString(has) }
		}
		if what, ok := strings.CutPrefix(b.en, b.head+" "); ok && b.kind == "do" { // «holding» means nothing without what she holds
			stem = what
		}
		if there(stem) {
			if c := enColour.FindString(b.en); c != "" && b.kind == "thing" && !strings.Contains(has, strings.ToLower(b.en)) { // it is there under another colour, or turned around
				turned := regexp.MustCompile(`(?i)((?:navy blue|sky blue|olive green|red|blue|green|yellow|white|black|brown|orange|pink|purple|lilac|grey|gray|beige|turquoise|burgundy|golden|silver|long|short|small|big) )*` + `\b` + regexp.QuoteMeta(b.head) + `s?\b( (?:navy blue|sky blue|olive green|red|blue|green|yellow|white|black|brown|orange|pink|purple|lilac|grey|gray|beige|turquoise|burgundy|golden|silver|long|short|small|big)\b)*`)
				for i := range a.Got {
					a.Got[i].En = turned.ReplaceAllString(a.Got[i].En, b.en)
				}
			}
			continue
		}
		if role := map[bool]string{true: "wear", false: "place"}[wearable.MatchString(b.head)]; b.kind == "thing" && a.has(role) && b.en == b.head && (role == "wear" || rooms.MatchString(b.head)) {
			continue // the picture shows it
		}
		key := "extra"
		switch {
		case a.Subject != "her":
			key = "details"
		case b.kind == "do" && (b.en == "happy" || b.en == "sad" || b.en == "sleepy" || b.en == "shy"):
			key = "mood"
		case b.kind == "do":
			key = "doing"
		case wearable.MatchString(b.head):
			key = "clothes"
		case rooms.MatchString(b.head) && a.got("place") == "":
			key = "place"
		case sight_.MatchString(b.en):
			key = "view"
		}
		if lit.MatchString(b.head) {
			key = "light"
		}
		a.add(key, b)
	}
}

var enColour = regexp.MustCompile(`(?i)\b(navy blue|sky blue|olive green|red|blue|green|yellow|white|black|brown|orange|pink|purple|lilac|grey|gray|beige|turquoise|burgundy|golden|silver|oval)\b`)

func coloursOf(ar string) []string {
	o := []string{}
	for _, w := range arWord.FindAllString(ar, -1) {
		if e, c := meaning(w); c {
			o = append(o, e)
		}
	}
	return o
}

func (a *Prompt) settle() {
	said := map[string]bool{}
	for _, w := range strings.Fields(plain(a.Text)) {
		for _, x := range bare(w) {
			said[x] = true
		}
	}
	keep, used := []Got{}, map[string]bool{}
	for _, g := range a.Got {
		if g.Key == "clothes" && regexp.MustCompile(`^(is )?(holding|sitting|standing|leaning|reading|walking)`).MatchString(g.En) {
			g.Key = "doing"
			for _, x := range a.Got {
				if x.Key == "doing" {
					g.Key = "extra"
				}
			}
		}
		if (g.Key == "clothes" && a.has("wear") || g.Key == "place" && a.has("place")) && len(coloursOf(g.Ar)) == 0 && regexp.MustCompile(`(?i)^(wearing |in |at )?(the )?(that|this|these|those|same)\b`).MatchString(g.En) {
			continue // the picture shows it
		}
		n, hit, fresh := 0, 0, 0
		for _, w := range strings.Fields(plain(g.Ar)) {
			n++
			in := false
			for _, x := range bare(w) {
				in = in || said[x]
			}
			if in {
				hit++
			}
		}
		for _, w := range strings.Fields(strings.ToLower(g.En)) {
			if w = strings.Trim(w, ".,"); !used[w] && len(w) > 2 && w != "the" && w != "with" && w != "and" && w != "from" {
				fresh++
			}
		}
		if n == 0 || hit*3 < n*2 || fresh == 0 || regexp.MustCompile(`^(a little|a bit|holding|light|the)$`).MatchString(strings.ToLower(g.En)) { // not his, or said already in another part
			continue
		}
		if c := coloursOf(g.Ar); len(c) > 0 {
			if have := enColour.FindAllString(g.En, -1); len(have) == len(c) {
				i := -1
				g.En = enColour.ReplaceAllStringFunc(g.En, func(x string) string {
					i++
					for _, y := range c { // the right ones may stand in another order
						if strings.EqualFold(x, y) {
							return x
						}
					}
					return c[i]
				})
			}
		}
		for _, w := range strings.Fields(strings.ToLower(g.En)) {
			used[strings.Trim(w, ".,")] = true
		}
		keep = append(keep, g)
	}
	a.Got = keep
	a.complete()
}

var stands = regexp.MustCompile(`(?i)^(in|on|at|by|near|beside|under|inside|outside|behind|next|over|sitting|standing|leaning)\b`)

func placed(s string) string { // «balcony» alone does not say that she is on it
	if s == "" || stands.MatchString(s) {
		return s
	}
	s = strings.TrimPrefix(strings.TrimPrefix(strings.TrimPrefix(s, "the "), "a "), "an ")
	switch {
	case strings.Contains(s, "window") || strings.Contains(s, "mirror") || strings.Contains(s, "table"):
		return "by the " + s
	case strings.Contains(s, "balcony") || strings.Contains(s, "roof") || strings.Contains(s, "street") || strings.Contains(s, "stairs") || strings.Contains(s, "beach") || strings.Contains(s, "sofa") || strings.Contains(s, "bed") && !strings.Contains(s, "room"):
		return "on the " + s
	case strings.Contains(s, "work") || strings.Contains(s, "sea"):
		return "at the " + s
	}
	return "in the " + s
}
