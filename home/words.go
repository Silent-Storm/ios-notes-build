package main

import (
	"strings"
)

// The same text and the same rule as in the app (core/room_page.h).
type limits struct{ to, act, part, how []string }

var fixed = readLimits()

func readLimits() limits {
	b, _ := inside.ReadFile("limits.txt")
	var l limits
	var at *[]string
	for _, line := range strings.Split(string(b), "\n") {
		line = strings.TrimSpace(line)
		if line == "" || line[0] == '#' {
			continue
		}
		if line[0] == '[' {
			at = map[string]*[]string{"[فعل موجه]": &l.to, "[فعل]": &l.act, "[عضو]": &l.part}[line]
			if at == nil {
				at = &l.how
			}
			continue
		}
		*at = append(*at, line)
	}
	return l
}
func fixedWords() M { return M{"to": fixed.to, "act": fixed.act, "part": fixed.part, "how": fixed.how} }

var letters = strings.NewReplacer("أ", "ا", "إ", "ا", "آ", "ا", "ٱ", "ا", "ى", "ي", "ة", "ه", "ؤ", "و", "ئ", "ي", "ـ", "")

func plain(s string) string {
	var o strings.Builder
	last := rune(0)
	n := 0
	for _, c := range letters.Replace(strings.ToLower(s)) {
		if c >= 0x64B && c <= 0x65F || c == 0x670 {
			continue
		}
		if !(c >= 'a' && c <= 'z' || c >= '0' && c <= '9' || c >= 0x621 && c <= 0x64A || c >= 0x5D0 && c <= 0x5EA) {
			c = ' '
		}
		if c == last {
			n++
		} else {
			n = 0
		}
		if c == ' ' && last == ' ' || n >= 2 { // a word drawn out is the same word
			continue
		}
		last = c
		o.WriteRune(c)
	}
	return strings.TrimSpace(o.String())
}
func says(t string, list ...string) int {
	x := " " + plain(t) + " "
	n := 0
	for _, w := range list {
		open := strings.HasSuffix(w, "*")
		w = plain(strings.TrimSuffix(w, "*"))
		if !open {
			w += " "
		}
		for _, pre := range []string{" ", " ال", " بال", " وال", " لل", " و"} {
			if strings.Contains(x, pre+w) {
				n++
				break
			}
		}
	}
	return n
}
func describesAct(t string) bool {
	k := len(strings.Fields(plain(t)))
	if says(t, fixed.to...) > 0 {
		return k > 1
	}
	a, p, h := says(t, fixed.act...), says(t, fixed.part...), says(t, fixed.how...)
	return a > 0 && p > 0 || p > 0 && h > 0 || a > 0 && h > 0 && k > 2 || p >= 2 && k > 3 && says(t, "دكتور*", "طبيب*", "فحص", "التهاب*", "مرض", "علاج") == 0
}
func barred(t string) string {
	x := " " + plain(t) + " "
	for _, w := range st.Words.No {
		if p := plain(w); p != "" && strings.Contains(x, p) {
			return "شلتها إنت: «" + w + "»"
		}
	}
	for _, w := range st.Words.Ok {
		if p := plain(w); p != "" && !describesAct(p) {
			x = strings.ReplaceAll(x, p, " ")
		}
	}
	if describesAct(x) {
		return "وصف جنسي صريح"
	}
	return ""
}
