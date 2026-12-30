package main

import "testing"

func TestGloss(t *testing.T) {
	t.Log(glossed("لابسة كنزة حمرا وقاعدة عالبلكونة، بتضحك، وقت المغرب"))
	t.Log(glossed("تنورة سودا طويلة مع بلوزة موف وكندرة بيضا"))
	a := Prompt{Text: "لابسة كنزة حمرا ومتكية عالشباك وكندرة بيضا", Got: []Got{{"place", "window", "شباك"}, {"clothes", "pink sweater and oval shoes", "كنزة حمرا وكندرة بيضا"}, {"light", "light", "ضو"}, {"extra", "hair down", "شعرها مفتوح"}}}
	a.settle()
	if len(a.Got) != 2 || a.Got[1].En != "red sweater and white shoes" || placed(a.Got[0].En) != "by the window" {
		t.Fatal(a.Got)
	}
}
