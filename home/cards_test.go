package main

import (
	"encoding/json"
	"os"
	"testing"
)

func TestCards(t *testing.T) {
	b, _ := os.ReadFile("../tests/cards.json")
	var all []struct {
		Line, Rest string
		Cards      map[string]string
	}
	json.Unmarshal(b, &all)
	if len(all) < 10 {
		t.Fatal("no cases")
	}
	for _, x := range all {
		c, r := splitLine(x.Line)
		g := map[string]string{}
		for _, k := range c {
			g[k.Key] = k.Value
		}
		a, _ := json.Marshal(g)
		w, _ := json.Marshal(x.Cards)
		if string(a) != string(w) || r != x.Rest {
			t.Errorf("%s\n  %s\n  %q", x.Line, a, r)
		}
	}
}
