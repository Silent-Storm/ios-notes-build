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

// Letter for letter as the app reads (plain, in_ours, says in core/room_mind.cpp). A warning here means it is stopped there, and none means it passes.
func plain(s string) string {
	o := []rune{}
	for _, c := range s {
		switch {
		case c >= 0x64B && c <= 0x652 || c == 0x640 || c == 0x670:
			continue
		case c == 0x623 || c == 0x625 || c == 0x622 || c == 0x671:
			c = 0x627
		case c == 0x649:
			c = 0x64A
		case c == 0x629:
			c = 0x647
		case c >= 0x660 && c <= 0x669:
			c = '0' + c - 0x660
		case c >= 'A' && c <= 'Z':
			c += 32
		}
		if c >= 0x621 && c <= 0x64A || c >= 'a' && c <= 'z' || c >= '0' && c <= '9' || c >= 0x590 && c <= 0x5FF || c >= 0xC0 && c < 0x250 {
			o = append(o, c)
		} else if len(o) > 0 && o[len(o)-1] != ' ' {
			o = append(o, ' ')
		}
	}
	for len(o) > 0 && o[len(o)-1] == ' ' {
		o = o[:len(o)-1]
	}
	t := []rune{}
	for i := 0; i < len(o); {
		n := 1
		for i+n < len(o) && o[i+n] == o[i] {
			n++
		}
		c, begins, keep := o[i], len(t) == 0 || t[len(t)-1] == ' ', n
		switch {
		case c == ' ':
			keep = 1
		case c >= '0' && c <= '9':
		case n >= 3 && c == 0x647:
			keep = 3
		case n >= 3 && c == 0x645:
			keep = 2
		case n >= 3:
			keep = 1
		case n == 2 && c == 0x627 && !begins:
			keep = 1
		}
		for k := 0; k < keep; k++ {
			t = append(t, c)
		}
		i += n
	}
	return string(t)
}

var loans = func() map[string]string {
	m := map[string]string{}
	b, _ := inside.ReadFile("loans.txt")
	for _, l := range strings.Split(string(b), "\n") {
		if a, x, ok := strings.Cut(l, "\t"); ok {
			m[plain(a)] = plain(x)
		}
	}
	return m
}()

func inOurs(p string) string {
	w := strings.Fields(p)
	o, any := []string{}, false
	for i := 0; i < len(w); i++ {
		add, used := "", 1
		for _, pre := range []string{"", "ال", "بال", "عال", "لل", "وال", "ب", "ل", "ع", "و", "ה", "ב", "ל", "ו", "מה"} {
			rest, ok := strings.CutPrefix(w[i], pre)
			if !ok || len(rest) < 4 && pre != "" {
				continue
			}
			front := pre
			if r := []rune(pre); len(r) > 0 && r[0] >= 0x590 && r[0] < 0x600 {
				front = ""
			}
			if i+1 < len(w) {
				if x, ok := loans[rest+" "+w[i+1]]; ok {
					add, used = front+x, 2
					break
				}
			}
			if x, ok := loans[rest]; ok {
				add = front + x
				break
			}
		}
		if add == "" {
			add = w[i]
		} else {
			any = true
		}
		o = append(o, add)
		i += used - 1
	}
	if any {
		return strings.Join(o, " ")
	}
	return p
}
func says(t string, list ...string) int {
	x := " " + inOurs(plain(t)) + " "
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
	k := len(strings.Fields(inOurs(plain(t))))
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
