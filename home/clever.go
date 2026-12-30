package main

import (
	"fmt"
	"net/http"
	"os"
	"regexp"
	"sort"
	"strings"
)

// Help with writing a book. It sorts, counts and points; not one line of talk is ever written here.

var stamp = regexp.MustCompile(`^\s*[\[(]?\s*\d{1,4}[./-]\d{1,2}[./-]\d{1,4}[,،]?\s*(?:\d{1,2}:\d{2}(?::\d{2})?\s*(?:[apAP]\.?[mM]\.?|ص|م)?)?\s*[\])]?\s*[-–]?\s*|^\s*[\[(]?\d{1,2}:\d{2}(?::\d{2})?\s*(?:[apAP]\.?[mM]\.?|ص|م)?[\])]?\s*[-–]?\s*`)
var named = regexp.MustCompile(`^([^:：]{1,24})\s*[:：]\s*(.+)$`)

var herWay = []string{"تعبانه", "زعلانه", "جوعانه", "نعسانه", "مبسوطه", "مشغوله", "زهقانه", "رايحه", "جايه", "قاعده", "نايمه", "فاهمه", "عارفه", "خايفه", "مشتاقه", "حبيبي", "طمني", "اسكت", "روح", "كول", "نام", "انتبه", "خليك", "احكيلي وينك", "بردانه", "مش قادره", "خجلانه"}
var hisWay = []string{"تعبان", "زعلان", "جوعان", "نعسان", "مبسوط", "مشغول", "زهقان", "رايح", "جاي", "قاعد", "نايم", "فاهم", "عارف", "خايف", "مشتاق", "حبيبتي", "طمنيني", "روحي", "كولي", "نامي", "انتبهي", "خليكي", "احكيلي", "شو بتعملي", "بردان", "ليش ساكته", "كيفك يا حلوه", "وينك يا"}

func leans(t string) int { // above nought: she says it
	exact := func(l []string) int {
		x, n := " "+plain(t)+" ", 0
		for _, w := range l {
			if strings.Contains(x, " "+plain(w)+" ") || strings.Contains(x, " و"+plain(w)+" ") {
				n++
			}
		}
		return n
	}
	return exact(herWay) - exact(hisWay)
}

type sorted struct {
	W    string `json:"w"` // he, she, #
	T    string `json:"t"`
	Sure bool   `json:"sure"`
}

func sortTalk(text, hers string) ([][]sorted, []string) {
	names, order := map[string]int{}, []string{}
	type raw struct{ name, t string }
	blocks := [][]raw{{}}
	for _, l := range strings.Split(strings.ReplaceAll(text, "\r", ""), "\n") {
		l = strings.TrimSpace(strings.Trim(l, "\ufeff\u200e\u200f\u202a\u202b\u202c"))
		l = strings.TrimSpace(stamp.ReplaceAllString(l, ""))
		if l == "" {
			if len(blocks[len(blocks)-1]) > 0 {
				blocks = append(blocks, []raw{})
			}
			continue
		}
		x := raw{t: l}
		if m := named.FindStringSubmatch(l); m != nil && !strings.ContainsAny(m[1], "(؟?!،") && len(strings.Fields(m[1])) <= 3 && !strings.HasPrefix(l, "http") {
			x.name, x.t = strings.TrimSpace(m[1]), strings.TrimSpace(m[2])
			if names[x.name]++; names[x.name] == 1 {
				order = append(order, x.name)
			}
		} else if n := len(blocks[len(blocks)-1]); n == 0 && l[0] != '#' && len(blocks) > 1 {
			x.name = ""
		}
		blocks[len(blocks)-1] = append(blocks[len(blocks)-1], x)
	}
	who_ := map[string]string{"هو": "he", "أنا": "he", "انا": "he", "هي": "she", who.Name: "she"}
	if hers != "" {
		for _, n := range order {
			if who_[n] == "" {
				who_[n] = "he"
			}
		}
		who_[hers] = "she"
	}
	ask := []string{}
	for _, n := range order {
		if who_[n] == "" && names[n] > 1 {
			ask = append(ask, n)
		}
	}
	if len(ask) == 1 { // one strange name beside a known one
		for _, n := range order {
			if w := who_[n]; w != "" {
				who_[ask[0]] = map[string]string{"he": "she", "she": "he"}[w]
				ask = nil
				break
			}
		}
	}
	all := [][]sorted{}
	for _, b := range blocks {
		if len(b) == 0 {
			continue
		}
		c := []sorted{}
		for _, x := range b {
			if x.name == "" && strings.HasPrefix(x.t, "#") {
				c = append(c, sorted{"#", strings.TrimSpace(strings.TrimLeft(x.t, "# ")), true})
				continue
			}
			w, sure := who_[x.name], true
			if x.name != "" && w == "" { // «بصراحة: ...» is not a speaker
				if names[x.name] == 1 {
					x.t = x.name + ": " + x.t
				}
				w = ""
			}
			if w == "" {
				g := leans(x.t)
				last := ""
				for i := len(c) - 1; i >= 0 && last == ""; i-- {
					if c[i].W != "#" {
						last = c[i].W
					}
				}
				switch {
				case g > 0:
					w = "she"
				case g < 0:
					w = "he"
				case last == "he":
					w, sure = "she", false
				default:
					w, sure = "he", false
				}
			}
			c = append(c, sorted{w, x.t, sure})
		}
		all = append(all, c)
	}
	return all, ask
}

type theme struct {
	name  string
	words []string
	spots []string // situations only; the talk is his to write
}

var themes = []theme{
	{"الشغل", []string{"شغل*", "مدير*", "دوام", "بضاعه", "مخزن", "معاش", "زميل*"}, []string{"رجعت من الشغل تعبان وما بدك تحكي كثير", "المدير ضايقك وبدك تفضفض", "عندك شغل إضافي وتأخرت عليها", "هي صار معها إشي مضحك بشغلها"}},
	{"الأكل", []string{"اكل*", "طبخ*", "جوعان*", "غدا", "عشا", "فطور", "مقلوبه", "قهوه", "شاي"}, []string{"محتار شو تتعشى", "طبخت إشي وخرب", "هي جربت أكلة جديدة", "ما أكلت من الصبح وهي عرفت"}},
	{"الزعل والمراضاة", []string{"زعلان*", "زعلت*", "اسف*", "سامحيني", "حقك", "ولا يهمك", "مضايق*"}, []string{"نسيت موعد كان بينكم", "رديت عليها ببرود وهي حسّت", "هي زعلانة ومش راضية تحكي ليش", "تصالحتوا بعد يوم بدون حكي"}},
	{"الغيرة", []string{"غار*", "بغار", "غيره", "مين هاي", "مين هاد", "غيران*"}, []string{"حكيت عن بنت من الشغل", "هي حكت عن حدا وإنت غرت", "شافت إنك فاتح وما رديت"}},
	{"المزح", []string{"هههه*", "نكته", "مجنون*", "بمزح", "اضحك*", "تضحك*"}, []string{"مقلب صغير منك وهي كشفته", "هي بتتمسخر على ذوقك", "نكتة بايخة وضحكتوا عليها"}},
	{"الحب والشوق", []string{"بحبك", "اشتقت*", "وحشت*", "حبيبي", "حبيبتي", "قلبي", "عمري"}, []string{"أول ما تصحى من النوم", "بعد يوم كامل بدون حكي", "ذكرتها بأول مرة حكيتوا"}},
	{"التعب والحزن", []string{"تعبان*", "حزين*", "بكي*", "مريض*", "دكتور", "خايف*", "مخنوق"}, []string{"في حدا من العيلة مريض", "يومك كان سيء وما بدك نصايح", "هي مخنوقة ومش عارفة ليش", "ما قدرت تنام"}},
	{"العيلة والناس", []string{"امي", "ابوي", "اخوي", "اختي", "ستي", "جارنا", "صاحبي", "عيله", "اهلي"}, []string{"في عزومة عند أهلك وإنت ما بدك تروح", "سألتك عن حدا من عيلتك", "صاحبك زعلك"}},
	{"كلام عادي", []string{"شو بتعمل*", "وينك", "كيفك", "صباح", "مسا", "الجو", "السلام"}, []string{"ما في إشي ينحكى، بس بدكم تحكوا", "الجو تغيّر فجأة", "هي بتسأل عن يومك وإنت بتجاوب بكلمة"}},
	{"هي بتبلّش الحكي", nil, []string{"هي بتكتبلك أول، الصبح", "صار معها إشي وبدها تحكيلك", "شافت إشي ذكرها فيك"}},
	{"ما بتعرف أو ما بتذكر", []string{"ما بعرف", "مش عارفه", "ما بتذكر", "ذكرني", "احكيلي عنه"}, []string{"سألتها عن إشي ما بتعرفه", "حكيت اسم وهي مش متذكرة مين"}},
	{"مواضيع برا الغزل", []string{"فيلم", "مسلسل", "كتاب", "سياره", "سفر", "اغنيه", "كوره", "تلفون"}, []string{"حضرتوا نفس الفيلم ومختلفين عليه", "بدك رأيها بإشي بدك تشتريه", "حلم سفر لوين"}},
}

func allBooks(only string) []string {
	o := []string{}
	for _, b := range bookList() {
		if only != "" && b.ID != only || only == "" && !b.Ready {
			continue
		}
		t, _ := os.ReadFile(b.file())
		o = append(o, string(t))
	}
	return o
}

// How the talk is spread, and what there is little of.
func overview(texts []string) M {
	talks, lines, long, first, photos, signs := 0, 0, 0, 0, 0, 0
	hit := map[string]int{}
	said := map[string]int{}
	real := map[string]string{}
	for _, t := range texts {
		for _, c := range parse(t) {
			n, all, begins := 0, "", ""
			for _, l := range c {
				if l.who == "#" || l.who == "" {
					continue
				}
				if begins == "" {
					begins = l.who
				}
				all += " " + l.text
				if l.who == "she" {
					n++
					p := plain(l.text)
					if len(strings.Fields(p)) > 0 {
						said[p]++
						real[p] = l.text
					}
				}
			}
			if n == 0 {
				continue
			}
			talks++
			lines += n
			if len(c) >= 20 {
				long++
			}
			if begins == "she" {
				first++
			}
			if strings.Contains(all, "(صورة") {
				photos++
			}
			if strings.Contains(all, "(تفاعل") {
				signs++
			}
			for _, x := range themes {
				if x.words != nil && says(all, x.words...) > 0 {
					hit[x.name]++
				}
			}
		}
	}
	hit["هي بتبلّش الحكي"] = first
	list := []M{}
	for _, x := range themes {
		list = append(list, M{"name": x.name, "count": hit[x.name], "spots": x.spots, "few": talks > 0 && hit[x.name]*len(themes)*3 < talks || hit[x.name] == 0})
	}
	again := []M{}
	for p, n := range said {
		if limit := max(3, lines/60); n > limit || n >= 3 && len(strings.Fields(p)) > 3 {
			again = append(again, M{"text": real[p], "count": n})
		}
	}
	sort.Slice(again, func(i, j int) bool { return again[i]["count"].(int) > again[j]["count"].(int) })
	if len(again) > 12 {
		again = again[:12]
	}
	tips := []string{}
	tip := func(ok bool, s string) {
		if ok {
			tips = append(tips, s)
		}
	}
	tip(lines < 300, "هاد لسا قليل. بيبيّن فرق بسيط، والحكي بيكون مخربط. كمّل كتابة.")
	tip(talks > 5 && hit["الحب والشوق"]*2 > talks, "أكثر من نص المحادثات غزل. زيد حكي عادي، وإلا بتصير ما بتعرف تحكي بغيره.")
	tip(talks > 5 && long*5 < talks, "المحادثات قصيرة. خلي وحدة من كل خمسة 20 رسالة أو أكثر، عشان تتعلم تكمّل الحكي.")
	tip(talks > 5 && first*6 < talks, "قليل اللي هي بتبلّشه. اكتب كم محادثة أولها «هي:».")
	tip(photos == 0, "ما في ولا محادثة فيها صورة. بدون هيك ما بتتعلم تبعت صور أو تحكي عن صورك.")
	tip(signs == 0, "ما في ولا تفاعل. إذا بدك تحط إيموجي على رسايلك، اكتب `(تفاعل: 😂)` بأول ردها.")
	tip(len(again) > 0, "في ردود مكررة كثير، وبتصير تعيدها.")
	return M{"talks": talks, "lines": lines, "long": long, "first": first, "themes": list, "again": again, "tips": tips}
}

// What she says about herself against her own profile. Only pointed at.
func against(text string) []M {
	o := []M{}
	age := 0
	if b := st.Profile["birthday"]; len(b) >= 4 {
		fmt.Sscan(b[:4], &age)
	}
	mine := regexp.MustCompile(`(?:عمري|انا بنت)\s+(\d{1,2})`)
	for _, c := range parse(text) {
		for _, l := range c {
			if l.who != "she" {
				continue
			}
			if m := mine.FindStringSubmatch(plain(l.text)); m != nil && age > 0 {
				n := 0
				fmt.Sscan(m[1], &n)
				if d := year() - age; n != d && n != d-1 {
					o = append(o, M{"line": l.at, "text": fmt.Sprintf("حكت إن عمرها %d، وبـ«مين هي» هي %d.", n, d)})
				}
			}
			if city := st.Profile["city"]; city != "" && says(l.text, "ساكنه ب*", "انا ساكنه", "بيتي ب*") > 0 {
				ok := false
				for _, w := range strings.Fields(plain(city)) {
					ok = ok || len([]rune(w)) > 3 && strings.Contains(plain(l.text), w)
				}
				if !ok {
					o = append(o, M{"line": l.at, "text": "بتحكي وين ساكنة. بـ«مين هي» مكتوب: " + city + ". تأكد إنهم نفس الإشي."})
				}
			}
		}
	}
	return o
}

func swapped(text string) []M { // a line of his that sounds like hers, and the other way round
	o := []M{}
	for _, c := range parse(text) {
		for _, l := range c {
			g := leans(l.text)
			if l.who == "he" && g > 0 {
				o = append(o, M{"line": l.at, "text": "«" + l.text + "» مكتوبة إلك، وكأنها حكيها هي."})
			} else if l.who == "she" && g < 0 && says(l.text, "احكيلي", "روحي") == 0 {
				o = append(o, M{"line": l.at, "text": "«" + l.text + "» مكتوبة إلها، وكأنها حكيك إنت."})
			}
		}
	}
	return o
}

func init() {
	acts["book_sort"] = func(q M, r *http.Request) (any, error) {
		all, ask := sortTalk(str(q, "text"), str(q, "hers"))
		if len(all) == 0 {
			return nil, say("ما في إشي يترتب.")
		}
		return M{"talks": all, "ask": ask}, nil
	}
	acts["book_view"] = func(q M, r *http.Request) (any, error) { // id: one book; without: everything issued
		mu.Lock()
		defer mu.Unlock()
		return overview(allBooks(str(q, "id"))), nil
	}
	acts["book_from_talk"] = func(q M, r *http.Request) (any, error) { // the talk up to the reply he did not like; the reply itself is left for him to write
		mu.Lock()
		defer mu.Unlock()
		var b *Book
		for _, x := range st.Books {
			if x.Name == "من التجربة" && !x.Ready && (b == nil || x.Num > b.Num) {
				b = x
			}
		}
		if b == nil {
			b = newBook("من التجربة", "")
		}
		old, _ := os.ReadFile(b.file())
		t := ""
		if x := strings.TrimSpace(str(q, "scene")); x != "" {
			t = "# " + strings.ReplaceAll(x, "\n", " ") + "\n"
		}
		list, _ := q["talk"].([]any)
		for _, x := range list {
			m, _ := x.(M)
			w := "هو"
			if yes(m, "she") {
				w = "هي"
			}
			t += w + ": " + strings.ReplaceAll(strings.TrimSpace(str(m, "text")), "\n", " ") + "\n"
		}
		n := strings.TrimRight(string(old), "\n ")
		if n != "" {
			n += "\n\n"
		}
		if err := writeSafe(b.file(), []byte(n+t)); err != nil {
			return nil, say("ما انحفظ.")
		}
		b.count(n + t)
		save()
		return b, nil
	}
}
