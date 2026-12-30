package main

import (
	"strings"
	"testing"
)

func TestGloss(t *testing.T) {
	t.Log(glossed("لابسة كنزة حمرا وقاعدة عالبلكونة، بتضحك، وقت المغرب"))
	for _, x := range []struct {
		sub, text string
		got       []Got
		want, no  string
	}{
		{"her", "لابسة كنزة حمرا ومتكية عالشباك وكندرة بيضا", []Got{{"place", "window", "شباك"}, {"clothes", "pink sweater and oval shoes", "كنزة حمرا وكندرة بيضا"}, {"light", "light", "ضو"}, {"extra", "hair down", "شعرها مفتوح"}}, "red sweater;white shoes;leaning;window", "pink;oval;hair;light"},
		{"her", "لابسة كنزة حمرا وقاعدة عالبلكونة، بتضحك، وقت المغرب", []Got{{"place", "on balcony", "عالبلكونة"}, {"clothes", "red sweater", "كنزة حمرا"}, {"doing", "laughing", "بتضحك"}, {"light", "sunset", "وقت المغرب"}}, "sitting;laughing;red sweater;sunset", ""},
		{"her", "زعلانة شوي ومتكية عالشباك وماسكة كاسة شاي", []Got{{"place", "by the window", "عالشباك"}, {"clothes", "holding", "ماسكة"}, {"doing", "leaning", "متكية"}, {"mood", "sad", "زعلانة"}, {"light", "a little", "شوي"}}, "glass of tea;leaning;sad;window", ""},
		{"place", "غرفة نوم صغيرة، تخت أبيض وبرداية خضرا وسجادة، ضو الصبح داخل من الشباك", []Got{{"what", "small bedroom", "غرفة نوم صغيرة"}, {"details", "green bed and rug", "تخت خضراء وسجادة"}}, "small bedroom;white bed;green curtain;rug;morning light;window", "green bed"},
		{"wear", "تنورة سودا طويلة مع بلوزة موف وكندرة بيضا", []Got{{"what", "skirt black long with blouse purple and shoes white", "تنورة سودا طويلة مع بلوزة موف وكندرة بيضا"}}, "long skirt;purple blouse;white shoes", "blouse purple;shoes white"},
		{"her", "بتطبخ بالمطبخ ولابسة مريول، والضو أصفر", nil, "cooking;kitchen;apron;yellow light", ""},
	} {
		a := Prompt{Subject: x.sub, Text: x.text, Got: x.got}
		a.settle()
		o := ""
		for _, g := range a.Got {
			o += g.Key + ": " + g.En + " | "
		}
		t.Log(o)
		for _, w := range strings.Split(x.want, ";") {
			ok := true
			for _, y := range strings.Fields(w) {
				ok = ok && strings.Contains(o, y)
			}
			if !ok {
				t.Error("missing", w)
			}
		}
		for _, w := range strings.Split(x.no, ";") {
			if w != "" && strings.Contains(strings.NewReplacer("light: ", "").Replace(o), w) {
				t.Error("still", w)
			}
		}
	}
}
