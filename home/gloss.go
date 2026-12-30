package main

import (
	"regexp"
	"strings"
)

// The reader is small and trips over Palestinian words, colours above all. So the known ones are given to it with their meaning beside them,
// and afterwards every part it wrote is held against his own words: what he did not say goes out, and a wrong colour is put right.

var colours = map[string]string{"احمر": "red", "حمرا": "red", "حمراء": "red", "ازرق": "blue", "زرقا": "blue", "زرقاء": "blue", "اخضر": "green", "خضرا": "green", "خضراء": "green", "اصفر": "yellow", "صفرا": "yellow", "صفراء": "yellow", "ابيض": "white", "بيضا": "white", "بيضاء": "white", "اسود": "black", "سودا": "black", "سوداء": "black", "بني": "brown", "بنيه": "brown", "برتقالي": "orange", "برتقاليه": "orange", "زهري": "pink", "زهريه": "pink", "وردي": "pink", "ورديه": "pink", "موف": "purple", "بنفسجي": "purple", "بنفسجيه": "purple", "ليلكي": "lilac", "سكني": "grey", "رمادي": "grey", "رماديه": "grey", "بيج": "beige", "كحلي": "navy blue", "كحليه": "navy blue", "سماوي": "sky blue", "تركواز": "turquoise", "فيروزي": "turquoise", "نبيتي": "burgundy", "خمري": "burgundy", "ذهبي": "golden", "فضي": "silver", "زيتي": "olive green"}
var things = map[string]string{"كنزه": "sweater", "بلوزه": "blouse", "تنوره": "skirt", "بنطلون": "trousers", "جينز": "jeans", "قميص": "shirt", "تيشيرت": "t-shirt", "فستان": "dress", "ثوب": "embroidered Palestinian dress", "عبايه": "abaya", "كندره": "shoes", "كنادر": "shoes", "بوط": "boots", "صندل": "sandals", "لفحه": "scarf", "شال": "shawl", "طاقيه": "beanie hat", "جاكيت": "jacket", "معطف": "coat", "بيجاما": "pajamas", "هودي": "hoodie", "طقم": "outfit", "مريول": "apron", "شنطه": "bag", "حلق": "earrings", "سنسال": "necklace", "نظارات": "glasses", "نظاره": "glasses", "ساعه": "watch",
	"تخت": "bed", "كنبايه": "sofa", "كنبه": "sofa", "برداي": "curtain", "بردايه": "curtain", "برادي": "curtains", "سجاده": "rug", "خزانه": "wardrobe", "مرايه": "mirror", "شباك": "window", "بلكونه": "balcony", "بلكون": "balcony", "سطح": "rooftop", "مطبخ": "kitchen", "صالون": "living room", "غرفه": "room", "حمام": "bathroom", "درج": "stairs", "طاوله": "table", "كرسي": "chair", "سياره": "car", "حاره": "neighborhood street", "شارع": "street", "سوق": "market", "بحر": "sea", "شط": "beach", "جبل": "mountain", "حديقه": "garden", "جنينه": "garden", "مقهى": "cafe", "كافيه": "cafe", "مكتبه": "bookshop", "شغل": "work",
	"كاسه": "glass", "شاي": "tea", "فنجان": "small cup", "قهوه": "coffee", "كتاب": "book", "ورد": "flowers", "ورده": "a rose", "بسه": "cat", "قطه": "cat", "كلب": "dog", "شمسيه": "umbrella", "تلفون": "phone",
	"شتا": "rain", "مطر": "rain", "غيم": "clouds", "تلج": "snow", "ثلج": "snow", "مغرب": "sunset", "غروب": "sunset", "عصر": "late afternoon", "صبح": "morning", "ظهر": "noon", "ليل": "night", "عتمه": "dark", "ضو": "light", "شمس": "sun", "شموع": "candles",
	"بتضحك": "laughing", "مبتسمه": "smiling", "مبسوطه": "happy", "زعلانه": "sad", "سرحانه": "lost in thought", "نعسانه": "sleepy", "مستحيه": "shy", "خجلانه": "shy", "قاعده": "sitting", "واقفه": "standing", "متكيه": "leaning on", "ماشيه": "walking", "نايمه": "lying down asleep", "ماسكه": "holding", "لابسه": "wearing", "بتقرا": "reading", "بتطبخ": "cooking", "بتشرب": "drinking", "بتكتب": "writing", "بتطلع": "looking", "صاحيه": "awake", "مربوط": "tied up", "مفتوح": "let down", "مفرود": "let down", "جديله": "braid", "سيلفي": "selfie", "قريب": "close-up", "بعيد": "from a distance",
	"طويل": "long", "طويله": "long", "قصير": "short", "قصيره": "short", "صغير": "small", "صغيره": "small", "كبير": "big", "كبيره": "big", "واسع": "loose", "واسعه": "loose", "مخطط": "striped", "مخططه": "striped", "مورد": "floral", "مورده": "floral", "صوف": "wool", "خشب": "wood", "جلد": "leather", "شوي": "a little"}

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
		if e := colours[x]; e != "" {
			return e, true
		}
		if e := things[x]; e != "" {
			return e, false
		}
	}
	return "", false
}

var arWord = regexp.MustCompile(`[\p{Arabic}\p{Mn}]+`)

func glossed(t string) string {
	return arWord.ReplaceAllStringFunc(strings.NewReplacer("،", " ، ", "؟", " ؟ ").Replace(t), func(w string) string {
		if e, _ := meaning(w); e != "" {
			return w + " (" + e + ")"
		}
		return w
	})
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
		if n == 0 || hit*3 < n*2 || fresh == 0 { // not his, or said already in another part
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
